/*
  secuencia_leds.h : prende los LEDs en orden, 400 veces por segundo
  ------------------------------------------------------------------
  Saca 2 bits por 2 pines. Esos 2 pines van al bloque "Control ON/OFF" (que
  prende el LED) y al demux (que manda la señal a su sitio):

     estado   bit izquierdo   bit derecho   LED        demux
       0            0              0        apagado    ambiente
       1            0              1        ROJO       rojo
       2            1              0        apagado    ambiente
       3            1              1        IR         IR

  Cada estado dura 1 / (4 x 400) s = 0.625 ms. Un temporizador de la ESP32
  llama a pasarAlSiguienteEstado() cada 0.625 ms, aunque el loop() esté
  ocupado (leyendo el ADC o dibujando la pantalla).

  Cómo se usa:
     iniciarSecuencia(PIN_IZQUIERDO, PIN_DERECHO, 400);   en setup()
     ciclosCompletos()   cuántas veces se ha recorrido la tabla completa
*/
#pragma once
#include <Arduino.h>
#include "soc/gpio_reg.h"

// Estos valores los llena iniciarSecuencia().
static uint32_t pinIzquierdo = 0;          // el pin del bit izquierdo, como máscara
static uint32_t pinDerecho = 0;            // el pin del bit derecho, como máscara
static hw_timer_t *relojSecuencia = nullptr;
static volatile uint8_t estadoActual = 0;  // 0, 1, 2, 3, 0, 1, ...
static volatile uint32_t ciclos = 0;       // vueltas completas a la tabla

// Apagar y prender pines escribiendo directo en los registros de la ESP32.
// Un 1 en la máscara = ese pin. Los demás pines no se tocan.
static inline void apagarPines(uint32_t mascara) { REG_WRITE(GPIO_OUT_W1TC_REG, mascara); }
static inline void prenderPines(uint32_t mascara) { REG_WRITE(GPIO_OUT_W1TS_REG, mascara); }

// La llama el temporizador cada 0.625 ms.
void ARDUINO_ISR_ATTR pasarAlSiguienteEstado() {
  uint8_t estado = (estadoActual + 1) % 4;   // después del 3 viene el 0
  estadoActual = estado;

  // El número del estado en binario ya es la tabla: 2 = 10, 3 = 11...
  bool bitIzquierdo = estado & 0b10;
  bool bitDerecho   = estado & 0b01;

  uint32_t prender = 0;
  if (bitIzquierdo) prender |= pinIzquierdo;
  if (bitDerecho)   prender |= pinDerecho;
  uint32_t apagar = (pinIzquierdo | pinDerecho) & ~prender;

  // Primero apagar y después prender. Entre las dos órdenes pasa un instante:
  // al ir de 01 a 10, si se prendiera primero quedaría 11 por un instante
  // (el IR). Apagando primero, lo único que puede quedar es 00 (todo apagado).
  apagarPines(apagar);
  prenderPines(prender);

  if (estado == 0) ciclos = ciclos + 1;
}

void iniciarSecuencia(int pinBitIzquierdo, int pinBitDerecho, int ciclosPorSegundo) {
  pinIzquierdo = 1UL << pinBitIzquierdo;   // de número de pin a máscara
  pinDerecho   = 1UL << pinBitDerecho;
  pinMode(pinBitIzquierdo, OUTPUT);
  pinMode(pinBitDerecho, OUTPUT);
  apagarPines(pinIzquierdo | pinDerecho);  // arranca en 00: todo apagado

  relojSecuencia = timerBegin(1000000);    // el temporizador cuenta microsegundos
  timerAttachInterrupt(relojSecuencia, &pasarAlSiguienteEstado);
  timerAlarm(relojSecuencia, 1000000 / (4 * ciclosPorSegundo), true, 0);   // cada 625 us, siempre
}

uint32_t ciclosCompletos() { return ciclos; }
