/*
  PULSIOXÍMETRO CON ESP32-C3 SUPER MINI - programa principal
  ----------------------------------------------------------
  Cada parte está en su archivo:
     secuencia_leds.h   los 8 pasos: LEDs, S/H y demux, 400 vueltas por segundo
     ADS1115.h          lee el ADC externo por I2C
     procesamiento.h    de los voltajes a pulso y SpO2
     pantalla_pulso.h   dibuja la onda y los números en la OLED
     simulador.h        un dedo inventado, para probar sin circuito

  Aquí solo se juntan: cada 10 ms se leen los 2 voltajes del ADC, se le pasan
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
#include "pantalla_pulso.h"
#include "simulador.h"

// ===================== LO QUE SE CAMBIA =====================
const bool SIMULAR = true;               // true: dedo inventado. false: el ADC de verdad
const int  VUELTAS_POR_SEGUNDO = 400;    // vueltas completas a los 8 pasos
const int  LECTURAS_POR_SEGUNDO = 100;   // veces por segundo que se lee el ADC

// Pines (confirmar con el circuito):  LED rojo, LED IR, S/H, canal del demux, abrir demux
#if CONFIG_IDF_TARGET_ESP32C3            // ESP32-C3 Super Mini
const PinesSecuencia PINES = { 4, 2, 3, 1, 0 };
const int PIN_SDA = 6;
const int PIN_SCL = 7;
const int PIN_BOTON = 10;                // botón de prender y apagar: del pin a tierra
#else                                    // ESP32 clásica: ahí 6 y 7 son de la memoria
const PinesSecuencia PINES = { 25, 26, 27, 18, 19 };
const int PIN_SDA = 21;
const int PIN_SCL = 22;
const int PIN_BOTON = 32;
#endif

// Qué señal va en cada entrada del ADS1115 (confirmar con el circuito).
// Son las señales completas (DC + AC): separarlas se hace en procesamiento.h.
const Mux CANAL_ROJO = Mux::SINGLE_0;
const Mux CANAL_IR   = Mux::SINGLE_1;
const int MEDIDAS_POR_LECTURA = 2;       // se mide 2 veces cada entrada y se promedia
const int ADS_GANANCIA  = 1;             // posición en la tabla PGA: 1 = de -4.096 a +4.096 V
const int ADS_VELOCIDAD = 7;             // posición en la tabla DR: 7 = 860 conversiones/s
// ============================================================

static_assert(RELOJ_HZ % (PASOS * VUELTAS_POR_SEGUNDO) == 0,
              "Con esas VUELTAS_POR_SEGUNDO el paso no da exacto: usar por ejemplo 100, 200, 400 u 800");
static_assert(1000 % LECTURAS_POR_SEGUNDO == 0 && LECTURAS_POR_SEGUNDO <= 100,
              "Usar 50 o 100: las 4 medidas del ADS1115 tardan unos 5.5 ms");

const uint32_t MS_ENTRE_LECTURAS = 1000 / LECTURAS_POR_SEGUNDO;   // 10 ms

ADS1115 ads(ADS_GANANCIA, 0x48);
Procesador procesador;
SimuladorDedo simulador;
char modo = 'p';

// Los dos 400000 son la velocidad del I2C mientras usa la pantalla y después. Si no se
// ponen, la librería deja el I2C a 100000 y leer el ADC se vuelve más lento.
Adafruit_SSD1306 oled(PANT_ANCHO, PANT_ALTO, &Wire, -1, 400000, 400000);
PantallaPulso pantalla(oled);
bool hayPantalla = false;
bool encendido = false;                  // arranca apagado: se prende con el botón

// Mide una entrada. El promedio baja el ruido, porque el latido es muy pequeño.
float leerVoltios(Mux canal) {
  float suma = 0;
  for (int i = 0; i < MEDIDAS_POR_LECTURA; i++) {
    suma += ads.rawToVoltage(ads.read(ADS_VELOCIDAD, canal));
  }
  return suma / MEDIDAS_POR_LECTURA;
}

// Entrega los dos voltajes.
Lectura leerADC() {
  if (SIMULAR) return simulador.siguiente();
  Lectura l;
  l.rojo = leerVoltios(CANAL_ROJO);
  l.ir   = leerVoltios(CANAL_IR);
  return l;
}

// La onda y los números en la OLED.
void mostrarEnPantalla() {
  if (!hayPantalla) return;                       // sin pantalla el programa sigue igual
  const Resultado &r = procesador.resultado;
  pantalla.agregarMuestra(-r.filtradoIr);         // con el menos, la onda sube en cada latido
  pantalla.actualizar(lroundf(r.spo2), lroundf(r.bpm), r.valido, SIMULAR ? "SIM" : "");
}

// Lo que sale por el cable USB.
void mostrarEnComputador(bool latidoNuevo) {
  static bool antesValido = false;
  const Resultado &r = procesador.resultado;
  if (modo == 'p') {
    Serial.printf("rojo:%.4f,ir:%.4f\n", r.filtradoRojo, r.filtradoIr);
  } else if (latidoNuevo) {
    Serial.printf("Pulso %.0f lpm | SpO2 %.1f %% | R %.3f | latidos %lu\n",
                  r.bpm, r.spo2, r.r, (unsigned long)r.latidos);
  } else if (antesValido && !r.valido) {
    Serial.println("Sin pulso");
  }
  antesValido = r.valido;
}

// ¿Contesta alguien en esa dirección del I2C?
bool contesta(uint8_t direccion) {
  Wire.beginTransmission(direccion);
  return Wire.endTransmission() == 0;
}

// Lee el botón. Devuelve true si el sistema debe estar prendido: cada vez que se
// oprime, cambia. Solo cuenta si se queda quieto 30 ms, porque al oprimirlo rebota.
bool leerBoton() {
  static bool prendido = false, oprimido = false, anterior = false;
  static uint32_t desde = 0;
  bool ahora = digitalRead(PIN_BOTON) == LOW;     // oprimido = el pin queda a tierra
  if (ahora != anterior) {
    anterior = ahora;
    desde = millis();
  }
  if (ahora != oprimido && millis() - desde >= 30) {
    oprimido = ahora;
    if (oprimido) prendido = !prendido;           // al oprimir, no al soltar
  }
  return prendido;
}

// Prende (true) o apaga (false) los LEDs, la medida y la pantalla.
void cambiarEstado(bool prender) {
  encendido = prender;
  if (encendido) procesador.iniciar(LECTURAS_POR_SEGUNDO);   // empieza de cero
  controlarSecuencia(encendido);
  if (hayPantalla) oled.ssd1306_command(encendido ? SSD1306_DISPLAYON : SSD1306_DISPLAYOFF);
  Serial.println(encendido ? "ENCENDIDO" : "APAGADO");
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BOTON, INPUT_PULLUP);

  Wire.begin(PIN_SDA, PIN_SCL);                   // los dos cables del ADC y la pantalla
  Wire.setClock(400000);

  // Los dos false: no hay pin de reinicio y el I2C ya se inició arriba.
  hayPantalla = contesta(DIRECCION_PANTALLA) &&
                oled.begin(SSD1306_SWITCHCAPVCC, DIRECCION_PANTALLA, false, false);
  if (hayPantalla) oled.ssd1306_command(SSD1306_DISPLAYOFF);   // apagada hasta oprimir el botón
  else Serial.println("No encuentro la pantalla en 0x3C");
  if (!SIMULAR && !contesta(0x48)) Serial.println("No encuentro el ADS1115 en 0x48");

  procesador.iniciar(LECTURAS_POR_SEGUNDO);
  simulador.iniciar(LECTURAS_POR_SEGUNDO);

  iniciarSecuencia(PINES, VUELTAS_POR_SEGUNDO);   // los LEDs parpadean al oprimir el botón
}

void loop() {
  bool boton = leerBoton();                       // true = prendido, false = apagado
  if (boton != encendido) cambiarEstado(boton);

  static uint32_t ultimaLectura = millis();
  uint32_t atraso = millis() - ultimaLectura;

  if (encendido && atraso >= MS_ENTRE_LECTURAS) {   // prendido y ya pasaron 10 ms
    // Si el loop se atrasó mucho, no intenta ponerse al día leyendo de golpe:
    // sigue desde ahora.
    if (atraso > 10 * MS_ENTRE_LECTURAS) ultimaLectura = millis();
    else ultimaLectura += MS_ENTRE_LECTURAS;

    bool latidoNuevo = procesador.agregar(leerADC());       // medir y calcular
    mostrarEnComputador(latidoNuevo);                       // al USB
    mostrarEnPantalla();                                    // a la OLED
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
