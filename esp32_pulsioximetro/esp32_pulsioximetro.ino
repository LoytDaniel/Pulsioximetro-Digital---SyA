/*
  PULSIOXÍMETRO CON ESP32 MINI - programa principal
  -------------------------------------------------
  Cada parte está en su archivo:
     secuencia_leds.h   prende rojo / IR en orden, 400 veces por segundo
     ADS1115.h          lee el ADC externo por I2C
     procesamiento.h    de los voltajes a pulso y SpO2
     simulador.h        un dedo inventado, para probar sin circuito

  Aquí solo se juntan: cada 10 ms se leen los 4 voltajes del ADC, se le pasan
  al procesamiento y se muestra el resultado.

  Con SIMULAR = true no hay que conectar nada. Cuando esté el circuito, false.

  QUÉ ABRIR: Serial Plotter o Monitor Serie a 115200 baudios. Escribir:
     p = ver la señal filtrada     e = ver pulso y SpO2 en texto
     d = poner o quitar el dedo (solo simulando)
  En la ESP32-C3 Super Mini hay que activar Herramientas > USB CDC On Boot.
*/
#include "secuencia_leds.h"
#include "ADS1115.h"
#include "procesamiento.h"
#include "simulador.h"

// ===================== LO QUE SE CAMBIA =====================
const bool SIMULAR = true;               // true: dedo inventado. false: el ADC de verdad
const int  CICLOS_POR_SEGUNDO = 400;     // secuencia completa de los LEDs
const int  LECTURAS_POR_SEGUNDO = 100;   // veces por segundo que se lee el ADC

#if CONFIG_IDF_TARGET_ESP32C3            // ESP32-C3 Super Mini
const int PIN_BIT_IZQUIERDO = 5;
const int PIN_BIT_DERECHO   = 4;
const int PIN_SDA = 6;
const int PIN_SCL = 7;
#else                                    // ESP32 clásica: ahí 6 y 7 son de la memoria
const int PIN_BIT_IZQUIERDO = 26;
const int PIN_BIT_DERECHO   = 25;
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

const uint32_t CICLOS_POR_LECTURA = CICLOS_POR_SEGUNDO / LECTURAS_POR_SEGUNDO;   // 4 ciclos = 10 ms

ADS1115 ads(ADS_GANANCIA, 0x48);
Procesador procesador;
SimuladorDedo simulador;
char modo = 'p';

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

  if (!SIMULAR) {
    Wire.begin(PIN_SDA, PIN_SCL);
    Wire.setClock(400000);
    Wire.beginTransmission(0x48);                 // ¿hay alguien en 0x48?
    if (Wire.endTransmission() != 0) Serial.println("No encuentro el ADS1115 en 0x48");
  }

  procesador.iniciar(LECTURAS_POR_SEGUNDO);
  simulador.iniciar(LECTURAS_POR_SEGUNDO);

  iniciarSecuencia(PIN_BIT_IZQUIERDO, PIN_BIT_DERECHO, CICLOS_POR_SEGUNDO);   // desde aquí parpadean los LEDs
}

void loop() {
  static uint32_t ultimaLectura = 0;
  static bool antesValido = false;
  uint32_t ahora = ciclosCompletos();

  // Cada 4 ciclos de la secuencia (10 ms) se hace una lectura.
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
