/*
  PULSIOXÍMETRO CON ESP32 MINI
  ----------------------------
  1. Secuencia de 2 bits para los LEDs y el demux, por interrupción:

        bit izquierdo  bit derecho   LED       el demux manda la señal a
             0             0         apagado   luz ambiente
             0             1         rojo      rojo
             1             0         apagado   luz ambiente
             1             1         IR        IR

  2. Lee el ADC externo (ADS1115, por I2C) varias veces por segundo: AC y DC
     de cada LED, uno en cada entrada AIN0 a AIN3.
  3. Calcula pulso y SpO2 (procesamiento.h).

  Con SIMULAR = true no hay que conectar nada: usa un dedo inventado
  (simulador.h). Cuando esté el circuito, se pone en false.

  QUÉ ABRIR: Serial Plotter o Monitor Serie a 115200 baudios. Escribir:
     p = ver la señal filtrada     e = ver pulso y SpO2 en texto
     d = poner o quitar el dedo (solo simulando)
  En la ESP32-C3 Super Mini hay que activar Herramientas > USB CDC On Boot.
*/
#include <Wire.h>
#include "soc/gpio_reg.h"
#include "procesamiento.h"
#include "simulador.h"

// ===================== LO QUE SE CAMBIA =====================
const bool SIMULAR = true;               // true: dedo inventado. false: el ADC de verdad
const int  CICLOS_POR_SEGUNDO = 400;     // secuencia completa: 400 Hz = 0.625 ms por estado
const int  LECTURAS_POR_SEGUNDO = 100;   // veces por segundo que se lee el ADC

#if CONFIG_IDF_TARGET_ESP32C3            // ESP32-C3 Super Mini
const int PIN_BIT_DERECHO   = 4;
const int PIN_BIT_IZQUIERDO = 5;
const int PIN_SDA = 6;                   // los mismos del código de prueba del ADC
const int PIN_SCL = 7;
#else                                    // ESP32 clásica (D1 mini, DevKit): ahí 6 y 7
const int PIN_BIT_DERECHO   = 25;        // son de la memoria y no se pueden usar
const int PIN_BIT_IZQUIERDO = 26;
const int PIN_SDA = 21;
const int PIN_SCL = 22;
#endif

// ADS1115: qué señal va en cada entrada (confirmar con el circuito).
const int CANAL_AC_ROJO = 0;             // AIN0
const int CANAL_AC_IR   = 1;             // AIN1
const int CANAL_DC_ROJO = 2;             // AIN2
const int CANAL_DC_IR   = 3;             // AIN3
const uint8_t ADS_DIRECCION = 0x48;      // ADDR a tierra
constexpr float ADS_RANGO_V = 4.096f;      // mide de -4.096 a +4.096 V. Si todas las señales
                                         // quedan por debajo de 2 V, 2.048 da el doble de detalle.
// ============================================================

static_assert(CICLOS_POR_SEGUNDO % LECTURAS_POR_SEGUNDO == 0,
              "CICLOS_POR_SEGUNDO tiene que ser múltiplo de LECTURAS_POR_SEGUNDO");
static_assert(1000000 % (4 * CICLOS_POR_SEGUNDO) == 0,
              "Cada estado tiene que durar un número entero de microsegundos");
static_assert(LECTURAS_POR_SEGUNDO <= 150,
              "El ADS1115 tarda ~1.3 ms por entrada: 4 entradas no alcanzan más de ~150 veces/s");

// Bits de rango del ADS1115 (PGA) según ADS_RANGO_V.
constexpr uint16_t ADS_PGA = ADS_RANGO_V > 5 ? 0x0000 : ADS_RANGO_V > 3 ? 0x0200
                           : ADS_RANGO_V > 1.5f ? 0x0400 : ADS_RANGO_V > 0.75f ? 0x0600
                           : ADS_RANGO_V > 0.4f ? 0x0800 : 0x0A00;
const uint32_t CICLOS_POR_LECTURA = CICLOS_POR_SEGUNDO / LECTURAS_POR_SEGUNDO;
const uint32_t BIT_DERECHO = 1UL << PIN_BIT_DERECHO;
const uint32_t BIT_IZQUIERDO = 1UL << PIN_BIT_IZQUIERDO;

hw_timer_t *reloj;
volatile uint8_t estado = 0;             // 0, 1, 2, 3, 0, ...
volatile uint32_t ciclos = 0;            // ciclos completos desde que arrancó

Procesador procesador;
SimuladorDedo simulador;
char modo = 'p';

// Suena cada cuarto de ciclo y pasa al estado siguiente.
void ARDUINO_ISR_ATTR alSonarElReloj() {
  uint8_t e = (estado + 1) & 3;
  estado = e;
  uint32_t prender = ((e & 1) ? BIT_DERECHO : 0) | ((e & 2) ? BIT_IZQUIERDO : 0);
  // Primero se apaga lo que sobra y luego se prende lo que falta. Así, si por un
  // instante quedan en un estado intermedio, ese estado es 00 (todo apagado) y
  // nunca 11 (IR).
  REG_WRITE(GPIO_OUT_W1TC_REG, (BIT_DERECHO | BIT_IZQUIERDO) & ~prender);
  REG_WRITE(GPIO_OUT_W1TS_REG, prender);
  if (e == 0) ciclos = ciclos + 1;
}

// ---------------- ADS1115 ----------------
// Sus registros son de 16 bits y viajan con el byte ALTO primero, tanto al
// escribir como al leer.
bool adsEscribir(uint8_t registro, uint16_t valor) {
  Wire.beginTransmission(ADS_DIRECCION);
  Wire.write(registro);
  Wire.write((uint8_t)(valor >> 8));     // primero el byte alto
  Wire.write((uint8_t)(valor & 0xFF));   // después el bajo
  return Wire.endTransmission() == 0;
}

bool adsLeer(uint8_t registro, uint16_t &valor) {
  Wire.beginTransmission(ADS_DIRECCION);
  Wire.write(registro);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(ADS_DIRECCION, (uint8_t)2) != 2) return false;
  uint8_t alto = Wire.read();            // llega primero el byte alto
  uint8_t bajo = Wire.read();
  valor = (uint16_t)((alto << 8) | bajo);
  return true;
}

// Una conversión de una entrada (AIN0 a AIN3, contra tierra). Tarda ~1.3 ms.
bool leerCanal(int canal, float &voltios) {
  uint16_t config = 0x8000                          // empezar una conversión
                  | (uint16_t)((4 + canal) << 12)   // AINx contra tierra
                  | ADS_PGA                         // rango
                  | 0x0100                          // una sola conversión
                  | 0x00E0                          // 860 muestras por segundo
                  | 0x0003;                         // comparador apagado
  if (!adsEscribir(0x01, config)) return false;
  delayMicroseconds(1000);                          // a 860/s tarda unos 1.2 ms
  uint32_t inicio = micros();
  uint16_t estado = 0;
  do {                                              // el bit 15 vuelve a 1 al terminar
    if (!adsLeer(0x01, estado)) return false;
    if (micros() - inicio > 5000) return false;     // no terminó: algo anda mal
  } while (!(estado & 0x8000));
  uint16_t crudo;
  if (!adsLeer(0x00, crudo)) return false;
  voltios = (int16_t)crudo * ADS_RANGO_V / 32768.0f;   // tiene signo
  return true;
}

// Llena "l" con los cuatro voltajes y devuelve true si pudo leer.
bool leerADC(Lectura &l) {
  if (SIMULAR) {
    l = simulador.siguiente();
    return true;
  }
  return leerCanal(CANAL_AC_ROJO, l.acRojo) && leerCanal(CANAL_AC_IR, l.acIr) &&
         leerCanal(CANAL_DC_ROJO, l.dcRojo) && leerCanal(CANAL_DC_IR, l.dcIr);
}

void mostrar(bool latidoNuevo) {
  const Resultado &r = procesador.resultado;
  if (modo == 'p') {
    Serial.printf("rojo:%.4f,ir:%.4f\n", r.filtradoRojo, r.filtradoIr);
  } else if (modo == 'e' && latidoNuevo) {
    Serial.printf("Pulso %.0f lpm | SpO2 %.1f %% | R %.3f | latidos %lu\n",
                  r.bpm, r.spo2, r.r, (unsigned long)r.latidos);
  }
  // Para la pantalla: r.valido, r.bpm y r.spo2. Si r.valido es false, no hay pulso.
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BIT_DERECHO, OUTPUT);
  pinMode(PIN_BIT_IZQUIERDO, OUTPUT);
  REG_WRITE(GPIO_OUT_W1TC_REG, BIT_DERECHO | BIT_IZQUIERDO);   // empieza en 00

  if (!SIMULAR) {
    Wire.begin(PIN_SDA, PIN_SCL, 400000);
    uint16_t x;
    if (!adsLeer(0x01, x)) Serial.println("No encuentro el ADS1115: revisa SDA, SCL, VDD y la direccion 0x48");
  }

  procesador.iniciar(LECTURAS_POR_SEGUNDO);
  simulador.iniciar(LECTURAS_POR_SEGUNDO);

  reloj = timerBegin(1000000);                                  // cuenta microsegundos
  timerAttachInterrupt(reloj, &alSonarElReloj);
  timerAlarm(reloj, 1000000 / (4 * CICLOS_POR_SEGUNDO), true, 0);
}

void loop() {
  static uint32_t ultimaLectura = 0;
  static bool antesValido = false;
  uint32_t ahora = ciclos;

  if (ahora - ultimaLectura >= CICLOS_POR_LECTURA) {
    // Si el loop se atrasó mucho (por ejemplo, por la pantalla), no intenta
    // ponerse al día leyendo de golpe: sigue desde ahora.
    if (ahora - ultimaLectura > 10 * CICLOS_POR_LECTURA) ultimaLectura = ahora;
    else ultimaLectura += CICLOS_POR_LECTURA;

    Lectura l;
    if (leerADC(l)) {
      bool nuevo = procesador.agregar(l);
      mostrar(nuevo);
      bool valido = procesador.resultado.valido;
      if (modo == 'e' && antesValido && !valido) Serial.println("Sin pulso");
      antesValido = valido;
    } else {
      static uint32_t ultimoAviso = 0;
      if (millis() - ultimoAviso > 1000) {
        Serial.println("Error leyendo el ADS1115");
        ultimoAviso = millis();
      }
    }
  }

  if (Serial.available()) {
    char letra = Serial.read();
    if (letra == 'p' || letra == 'e') modo = letra;
    if (letra == 'd' && SIMULAR) {
      simulador.dedo = !simulador.dedo;
      Serial.println(simulador.dedo ? "dedo puesto" : "dedo retirado");
    }
  }
}
