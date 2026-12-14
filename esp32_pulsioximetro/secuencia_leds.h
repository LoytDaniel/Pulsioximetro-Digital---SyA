/*
  secuencia_leds.h : prende los LEDs y abre y cierra los interruptores en orden
  -----------------------------------------------------------------------------
  Una vuelta tiene 8 pasos y se repite 400 veces por segundo. Cada luz usa dos
  pasos: en el primero se ESPERA a que el OPT101 se estabilice y en el segundo
  se MIDE.

     paso   LED rojo   LED IR   S/H       demux      qué pasa
      1        -         -      retiene   abierto    la luz anterior se apaga: esperar
      2        -         -      MUESTRA   abierto    guarda la luz ambiente
      3        SÍ        -      retiene   abierto    sube la luz roja: esperar
      4        SÍ        -      retiene   ROJO       (rojo - ambiente) va a su filtro
      5        -         -      retiene   abierto    se apaga el rojo: esperar
      6        -         -      MUESTRA   abierto    guarda otra vez la luz ambiente
      7        -         SÍ     retiene   abierto    sube la luz IR: esperar
      8        -         SÍ     retiene   IR         (IR - ambiente) va a su filtro

  A 400 vueltas por segundo cada paso dura 1 / (8 x 400) s = 312.5 us. El OPT101
  necesita unos 160 us para estabilizarse, así que alcanza.

  Un temporizador de la ESP32 llama a pasarAlSiguientePaso() cada 312.5 us,
  aunque el loop() esté ocupado leyendo el ADC o dibujando la pantalla.
*/
#pragma once
#include <Arduino.h>
#include "soc/gpio_reg.h"   // viene con el paquete "esp32" de Arduino, no se descarga aparte

// Los 5 pines que salen hacia el circuito. Tienen que ser menores que 32.
struct PinesSecuencia {
  int ledRojo;       // 1 = LED rojo prendido
  int ledIr;         // 1 = LED infrarrojo prendido
  int muestrear;     // control del 74HC4066 (S/H): 1 = muestra, 0 = retiene
  int demuxCanal;    // entrada A del 74HC4052: 0 = canal rojo, 1 = canal IR
  int demuxAbrir;    // entrada INH (o E) del 74HC4052: 1 = todo abierto, 0 = conectado
};

const int PASOS = 8;

// La misma tabla de arriba, para el programa.
struct Paso { bool ledRojo, ledIr, muestrear, canalIr, demuxConectado; };
static const Paso TABLA[PASOS] = {
  // rojo   IR     S/H    canal  demux
  { false, false, false, false, false },   // 1  esperar
  { false, false, true,  false, false },   // 2  guardar ambiente
  { true,  false, false, false, false },   // 3  esperar
  { true,  false, false, false, true  },   // 4  medir rojo
  { false, false, false, true,  false },   // 5  esperar
  { false, false, true,  true,  false },   // 6  guardar ambiente
  { false, true,  false, true,  false },   // 7  esperar
  { false, true,  false, true,  true  },   // 8  medir IR
};

// El temporizador cuenta a 4 MHz (0.25 us) porque 312.5 us no es un número entero de us.
const uint32_t RELOJ_HZ = 4000000;

// Estos valores los llena iniciarSecuencia(). Cada máscara tiene un 1 en la posición de su pin.
static uint32_t pinesLeds = 0, pinMuestrear = 0, pinCanal = 0, pinAbrir = 0;
static uint32_t pinesEnAlto[PASOS];        // qué pines van en 1 en cada paso
static volatile uint8_t pasoActual = 0;    // 0 a 7 (el paso 1 de la tabla es el 0)
static hw_timer_t *relojSecuencia = nullptr;

// Poner pines en 0 o en 1 escribiendo directo en los registros de la ESP32.
// Un 1 en la máscara = ese pin. Los demás pines no se tocan.
static inline void apagarPines(uint32_t mascara) { REG_WRITE(GPIO_OUT_W1TC_REG, mascara); }
static inline void prenderPines(uint32_t mascara) { REG_WRITE(GPIO_OUT_W1TS_REG, mascara); }

// La llama el temporizador cada 312.5 us. El orden importa:
void ARDUINO_ISR_ATTR pasarAlSiguientePaso() {
  pasoActual = (pasoActual + 1) % PASOS;           // después del 7 viene el 0
  uint32_t alto = pinesEnAlto[pasoActual];         // los que van en 1
  uint32_t bajo = ~alto;                           // los que van en 0

  // 1. Primero se abren los interruptores, para que lo medido no cambie...
  prenderPines(pinAbrir & alto);
  apagarPines(pinMuestrear & bajo);
  // 2. ...después se cambian los LEDs y el canal...
  apagarPines((pinesLeds | pinCanal) & bajo);
  prenderPines((pinesLeds | pinCanal) & alto);
  // 3. ...y al final se cierra el interruptor que toque en este paso.
  prenderPines(pinMuestrear & alto);
  apagarPines(pinAbrir & bajo);
}

// true: corren los 8 pasos desde el primero. false: LEDs apagados y demux abierto.
void controlarSecuencia(bool encendido) {
  if (encendido) {
    pasoActual = 0;
    timerStart(relojSecuencia);
  } else {
    timerStop(relojSecuencia);
    prenderPines(pinAbrir);
    apagarPines(pinesLeds | pinMuestrear | pinCanal);
  }
}

void iniciarSecuencia(const PinesSecuencia &p, int vueltasPorSegundo) {
  uint32_t rojo = 1UL << p.ledRojo;                // de número de pin a máscara
  uint32_t ir   = 1UL << p.ledIr;
  pinesLeds    = rojo | ir;
  pinMuestrear = 1UL << p.muestrear;
  pinCanal     = 1UL << p.demuxCanal;
  pinAbrir     = 1UL << p.demuxAbrir;

  for (int i = 0; i < PASOS; i++) {                // de la tabla a máscaras
    uint32_t m = 0;
    if (TABLA[i].ledRojo)         m |= rojo;
    if (TABLA[i].ledIr)           m |= ir;
    if (TABLA[i].muestrear)       m |= pinMuestrear;
    if (TABLA[i].canalIr)         m |= pinCanal;
    if (!TABLA[i].demuxConectado) m |= pinAbrir;   // este pin va al revés: 1 = abierto
    pinesEnAlto[i] = m;
  }

  // Arranca en el paso 1: todo apagado y el demux abierto.
  prenderPines(pinAbrir);
  apagarPines(pinesLeds | pinMuestrear | pinCanal);
  const int pines[] = { p.ledRojo, p.ledIr, p.muestrear, p.demuxCanal, p.demuxAbrir };
  for (int pin : pines) pinMode(pin, OUTPUT);
  pasoActual = 0;

  relojSecuencia = timerBegin(RELOJ_HZ);
  timerAttachInterrupt(relojSecuencia, &pasarAlSiguientePaso);
  timerAlarm(relojSecuencia, RELOJ_HZ / (PASOS * vueltasPorSegundo), true, 0);   // repetir siempre
  controlarSecuencia(false);                       // queda quieta hasta que se prenda
}
