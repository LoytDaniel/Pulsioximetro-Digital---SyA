/*
  simulador.h : un dedo inventado, para probar sin circuito
  ----------------------------------------------------------
  Entrega lo mismo que entregaría el ADC: AC rojo, AC IR, DC rojo y DC IR.
  Se le puede cambiar el pulso (bpm) y la razón R. Con R = 0.5 el SpO2
  esperado es 110 - 25 x 0.5 = 97.5 %.
  Trae una deriva lenta (0.2 Hz) y ruido, como una señal de verdad.
*/
#pragma once
#include <math.h>
#include <stdint.h>
#include "procesamiento.h"

struct SimuladorDedo {
  float bpm = 75;
  float R = 0.5f;
  bool  dedo = true;
  float ruido = 0.005f;      // V, en el canal AC
  float deriva = 0.05f;      // V, en el canal AC
  float dcRojo = 1.2f, dcIr = 1.5f;
  float ganancia = 30;       // la del canal AC del circuito, igual en rojo e IR
  float latidoIr = 0.02f;    // el latido cambia la luz IR un 2 %

  void iniciar(float muestrasPorSegundo) {
    fs = muestrasPorSegundo;
    // Forma de un pulso: subida rápida y una muesca más pequeña después.
    float suma = 0;
    for (int i = 0; i < N; i++) {
      float f = (float)i / N, v = 0;
      for (int k = -1; k <= 1; k++) {
        float a = (f + k - 0.15f) / 0.06f, b = (f + k - 0.42f) / 0.07f;
        v += expf(-a * a) + 0.35f * expf(-b * b);
      }
      forma[i] = v;
      suma += v;
    }
    for (int i = 0; i < N; i++) forma[i] -= suma / N;
    fase = 0;
    cosDeriva = cosf(6.2831853f * 0.2f / fs);
    senDeriva = sinf(6.2831853f * 0.2f / fs);
    cx = 1;
    cy = 0;
  }

  Lectura siguiente() {
    fase += bpm / 60.0f / fs;
    if (fase >= 1) fase -= 1;
    float p = fase * N;
    int i = (int)p;
    float v = forma[i] + (forma[(i + 1) % N] - forma[i]) * (p - i);

    float x = cx * cosDeriva - cy * senDeriva;   // gira un punto para hacer la deriva
    cy = cx * senDeriva + cy * cosDeriva;
    cx = x;

    Lectura l;
    if (dedo) {
      // Más sangre = menos luz: por eso el signo menos.
      l.acIr   = -ganancia * latidoIr * dcIr * v + deriva * cy + azar();
      l.acRojo = -ganancia * latidoIr * R * dcRojo * v + deriva * cy + azar();
      l.dcIr = dcIr;
      l.dcRojo = dcRojo;
    } else {
      l.acIr = azar();
      l.acRojo = azar();
      l.dcIr = l.dcRojo = 2.9f;                  // sin dedo llega toda la luz
    }
    return l;
  }

 private:
  static const int N = 128;
  float forma[N];
  float fs = 100, fase = 0, cosDeriva = 1, senDeriva = 0, cx = 1, cy = 0;
  uint32_t semilla = 12345;

  float azar() {                                  // entre -ruido y +ruido
    semilla = semilla * 1664525u + 1013904223u;
    return ((int)(semilla >> 9 & 0xFFFF) / 32768.0f - 1) * ruido;
  }
};
