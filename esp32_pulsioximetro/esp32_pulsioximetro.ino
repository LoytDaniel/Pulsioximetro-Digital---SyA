/*
  PULSIOXÍMETRO CON ESP32 MINI
  ----------------------------
  1. Secuencia de 2 bits para los LEDs y el demux, por interrupción:

        bit izquierdo  bit derecho   LED       el demux manda la señal a
             0             0         apagado   luz ambiente
             0             1         rojo      rojo
             1             0         apagado   luz ambiente
             1             1         IR        IR

  2. Lee el ADC externo (ADS1115.h) varias veces por segundo.
  3. Calcula pulso y SpO2 (procesamiento.h).

  Con SIMULAR = true no hay que conectar nada: usa un dedo inventado
  (simulador.h). Cuando esté el circuito, se pone en false.

  QUÉ ABRIR: Serial Plotter o Monitor Serie a 115200 baudios. Escribir:
     p = ver la señal filtrada     e = ver pulso y SpO2 en texto
     d = poner o quitar el dedo (solo simulando)
  En la ESP32-C3 Super Mini hay que activar Herramientas > USB CDC On Boot.
*/
#include "soc/gpio_reg.h"
#include "ADS1115.h"
#include "procesamiento.h"
#include "simulador.h"

// ===================== LO QUE SE CAMBIA =====================
const bool SIMULAR = true;               // true: dedo inventado. false: el ADC de verdad
const int  CICLOS_POR_SEGUNDO = 400;     // secuencia completa: 400 Hz = 0.625 ms por estado
const int  LECTURAS_POR_SEGUNDO = 100;   // veces por segundo que se lee el ADC

#if CONFIG_IDF_TARGET_ESP32C3            // ESP32-C3 Super Mini
const int PIN_BIT_DERECHO   = 4;
const int PIN_BIT_IZQUIERDO = 5;
const int PIN_SDA = 6;
const int PIN_SCL = 7;
#else                                    // ESP32 clásica: ahí 6 y 7 son de la memoria
const int PIN_BIT_DERECHO   = 25;
const int PIN_BIT_IZQUIERDO = 26;
const int PIN_SDA = 21;
const int PIN_SCL = 22;
#endif

// Qué señal va en cada entrada del ADS1115 (confirmar con el circuito).
const Mux CANAL_AC_ROJO = Mux::SINGLE_0;
const Mux CANAL_AC_IR   = Mux::SINGLE_1;
const Mux CANAL_DC_ROJO = Mux::SINGLE_2;
const Mux CANAL_DC_IR   = Mux::SINGLE_3;
const int ADS_GANANCIA  = 1;             // posición en la tabla PGA: 1 = de -4.096 a +4.096 V
const int ADS_VELOCIDAD = 7;             // posición en la tabla DR: 7 = 860 conversiones/s
// ============================================================

static_assert(CICLOS_POR_SEGUNDO % LECTURAS_POR_SEGUNDO == 0,
              "CICLOS_POR_SEGUNDO tiene que ser múltiplo de LECTURAS_POR_SEGUNDO");
static_assert(1000000 % (4 * CICLOS_POR_SEGUNDO) == 0,
              "Cada estado tiene que durar un número entero de microsegundos");
static_assert(LECTURAS_POR_SEGUNDO <= 150,
              "A 860/s el ADS1115 tarda ~1.3 ms por entrada: 4 entradas no dan para más de ~150 veces/s");
const uint32_t CICLOS_POR_LECTURA = CICLOS_POR_SEGUNDO / LECTURAS_POR_SEGUNDO;
const uint32_t BIT_DERECHO = 1UL << PIN_BIT_DERECHO;
const uint32_t BIT_IZQUIERDO = 1UL << PIN_BIT_IZQUIERDO;

hw_timer_t *reloj;
volatile uint8_t estado = 0;             // 0, 1, 2, 3, 0, ...
volatile uint32_t ciclos = 0;            // ciclos completos desde que arrancó

ADS1115 ads(ADS_GANANCIA, 0x48);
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

float leerVoltios(Mux canal) {
  return ads.rawToVoltage(ads.read(ADS_VELOCIDAD, canal));
}

// Llena "l" con los cuatro voltajes.
bool leerADC(Lectura &l) {
  if (SIMULAR) {
    l = simulador.siguiente();
    return true;
  }
  l.acRojo = leerVoltios(CANAL_AC_ROJO);
  l.acIr   = leerVoltios(CANAL_AC_IR);
  l.dcRojo = leerVoltios(CANAL_DC_ROJO);
  l.dcIr   = leerVoltios(CANAL_DC_IR);
  return true;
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
    Wire.beginTransmission(0x48);                               // ¿hay alguien en 0x48?
    if (Wire.endTransmission() != 0) Serial.println("No encuentro el ADS1115 en 0x48");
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
