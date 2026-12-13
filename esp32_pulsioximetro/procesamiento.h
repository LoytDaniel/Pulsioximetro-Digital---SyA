/*
  procesamiento.h : de las lecturas del ADC a pulso y SpO2
  ---------------------------------------------------------
  Recibe, varias veces por segundo, dos voltajes del circuito: rojo e IR.
  Cada uno trae dos cosas sumadas, y aquí se separan:
     DC = el nivel de luz que atraviesa el dedo (casi fijo, grande)
     AC = el latido (cambia rápido, pequeño: cerca del 1 o 2 % del DC)

  Qué hace, en orden:
     1. Separa. Con un filtro entre 0.5 y 5 Hz queda solo el AC: se va el DC, la
        deriva lenta y el ruido rápido. Con un promedio que se mueve lento queda
        solo el DC.
     2. Marca cada latido en el instante en que la señal IR cae más rápido.
        Eso pasa una sola vez por latido: cuando entra la sangre, la luz que
        atraviesa el dedo baja de golpe. La muesca que viene después también
        hace bajar la señal, pero más despacio, y no se cuenta.
     3. Entre una marca y la siguiente mide el máximo y el mínimo (AC pico a
        pico) y el DC promedio, para rojo y para IR.
     4. Pulso = 60 / segundos entre latidos.
        R = (AC rojo / DC rojo) / (AC IR / DC IR)   ->   SpO2 = A - B x R
     5. Usa los últimos 5 latidos, para que un latido malo no cambie el resultado.

  No guarda la señal: solo lo del latido actual y 3 números por latido.
  Todos los voltajes en voltios.
*/
#pragma once
#include <math.h>
#include <stdint.h>

// ======================= LO QUE SE CALIBRA =======================
const float SPO2_A = 110.0f;          // SpO2 = A - B x R. Valores de arranque de los documentos;
const float SPO2_B = 25.0f;           // se ajustan comparando con el oxímetro comercial.
const float AMPLITUD_MINIMA = 0.003f; // V pico a pico del latido IR. Menos que esto se toma como ruido.

// ==================== LO QUE NO HACE FALTA TOCAR ====================
const float FILTRO_DESDE_HZ = 0.5f;   // 30 latidos/min
const float FILTRO_HASTA_HZ = 5.0f;   // 300 latidos/min, y conserva la forma del pulso
const float LATIDO_MIN_S    = 0.3f;   // 200 latidos/min
const float LATIDO_MAX_S    = 2.0f;   // 30 latidos/min
const float SIN_PULSO_S     = 3.0f;   // tanto tiempo sin latidos = se borra todo
const float ARRANQUE_S      = 2.0f;   // tiempo para que los filtros se acomoden
const float CAMBIO_DE_LUZ   = 0.2f;   // si la luz cambia más del 20 % de golpe, se puso o se
                                      // quitó el dedo: se empieza de cero
const float FRACCION_CAIDA  = 0.65f;  // un latido tiene que caer al menos el 65 % de lo que
                                      // cayeron los anteriores (la muesca cae menos del 50 %)
const int   LATIDOS_PROMEDIO = 5;     // se usan los últimos 5 latidos
const int   LATIDOS_MINIMOS  = 3;     // con menos no se muestra resultado

struct Lectura {
  float rojo, ir;                     // voltajes completos: DC + AC
};

struct Resultado {
  bool     valido = false;            // false = todavía no hay pulso confiable
  float    bpm = 0;                   // latidos por minuto
  float    spo2 = 0;                  // %
  float    r = 0;                     // la razón R, sirve para calibrar
  uint32_t latidos = 0;               // latidos contados desde que hay pulso
  float    filtradoRojo = 0;          // la señal filtrada, para graficarla
  float    filtradoIr = 0;
};

// Filtro de segundo orden (Butterworth), con las fórmulas de siempre (RBJ).
struct Filtro {
  float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

  void pasaBajas(float fc, float fs) { disenar(fc, fs, false); }
  void pasaAltas(float fc, float fs) { disenar(fc, fs, true); }

  float procesar(float x) {
    float y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }

 private:
  void disenar(float fc, float fs, bool altas) {
    float w = 6.2831853f * fc / fs;
    float c = cosf(w), alfa = sinf(w) / (2 * 0.70710678f);
    float a0 = 1 + alfa;
    float k = altas ? (1 + c) / 2 : (1 - c) / 2;
    b0 = k / a0;
    b1 = (altas ? -2 * k : 2 * k) / a0;
    b2 = k / a0;
    a1 = -2 * c / a0;
    a2 = (1 - alfa) / a0;
    z1 = z2 = 0;
  }
};

// Ordena una copia (son máximo 5 números).
inline void ordenar(const float *v, int n, float *c) {
  for (int i = 0; i < n; i++) {
    float x = v[i];
    int j = i;
    while (j > 0 && c[j - 1] > x) { c[j] = c[j - 1]; j--; }
    c[j] = x;
  }
}

// El del medio. Un valor muy raro no lo mueve.
inline float mediana(const float *v, int n) {
  float c[LATIDOS_PROMEDIO];
  ordenar(v, n, c);
  return (n % 2) ? c[n / 2] : (c[n / 2 - 1] + c[n / 2]) / 2;
}

// Promedio sin el mayor ni el menor (si hay 5). Casi tan robusto como la
// mediana, pero no se queda pegado en pasos de una muestra.
inline float promedioRecortado(const float *v, int n) {
  float c[LATIDOS_PROMEDIO];
  ordenar(v, n, c);
  int desde = (n >= 5) ? 1 : 0, hasta = (n >= 5) ? n - 1 : n;
  float suma = 0;
  for (int i = desde; i < hasta; i++) suma += c[i];
  return suma / (hasta - desde);
}

class Procesador {
 public:
  Resultado resultado;

  void iniciar(float muestrasPorSegundo) {
    fs = muestrasPorSegundo;
    suavizadoDc = 1 - expf(-6.2831853f * FILTRO_DESDE_HZ / fs);
    nArranque = (uint32_t)(ARRANQUE_S * fs);
    primera = true;
    resultado = Resultado();
    borrar();
  }

  // Se llama con cada lectura. Devuelve true cuando termina un latido y hay
  // resultado nuevo en "resultado".
  bool agregar(const Lectura &l) {
    if (primera || fabsf(l.ir - dcIr) > CAMBIO_DE_LUZ * dcIr) empezarDesde(l);

    // Separar el AC: el pasa altas quita el DC y el pasa bajas quita el ruido.
    float rojo = bajasRojo.procesar(altasRojo.procesar(l.rojo - inicioRojo));
    float ir   = bajasIr.procesar(altasIr.procesar(l.ir - inicioIr));
    resultado.filtradoRojo = rojo;
    resultado.filtradoIr = ir;

    // Separar el DC: se acerca despacio a cada lectura, así no sigue al latido.
    dcRojo += (l.rojo - dcRojo) * suavizadoDc;
    dcIr   += (l.ir - dcIr) * suavizadoDc;

    float caida = anteriorIr - ir;        // cuánto bajó desde la lectura anterior
    anteriorIr = ir;

    n++;
    if (n <= nArranque) {                 // los filtros todavía se están acomodando
      nUltimaActividad = n;
      return false;
    }

    // Máximos, mínimos y DC desde la última marca.
    if (ir > maxIr) maxIr = ir;
    if (ir < minIr) minIr = ir;
    if (rojo > maxRojo) maxRojo = rojo;
    if (rojo < minRojo) minRojo = rojo;
    sumaDcRojo += dcRojo;
    sumaDcIr += dcIr;
    nVentana++;

    // Busca la caída más fuerte: empieza cuando la caída pasa el umbral y
    // termina cuando vuelve a quedar por debajo de la mitad del umbral.
    bool nuevo = false;
    if (!cayendo && caida > umbral) {
      cayendo = true;
      caidaMayor = caida;
      nCaidaMayor = n;
    }
    if (cayendo) {
      if (caida > caidaMayor) { caidaMayor = caida; nCaidaMayor = n; }
      if (caida < umbral / 2) {
        cayendo = false;
        nuevo = marcarLatido();
      }
    }

    if (n - nUltimaActividad > (uint32_t)(SIN_PULSO_S * fs)) borrar();
    return nuevo;
  }

 private:
  float fs = 100, suavizadoDc = 0, dcRojo = 0, dcIr = 0, anteriorIr = 0, umbral = 0;
  float inicioRojo = 0, inicioIr = 0;   // la primera lectura
  Filtro altasRojo, bajasRojo, altasIr, bajasIr;
  uint32_t n = 0, nArranque = 0, nUltimaActividad = 0, nCaidaMayor = 0, nMarca = 0, nVentana = 0;
  bool primera = true, cayendo = false, hayMarca = false;
  float caidaMayor = 0, caidaMarca = 0;
  float maxIr = 0, minIr = 0, maxRojo = 0, minRojo = 0, sumaDcRojo = 0, sumaDcIr = 0;
  float intervalos[LATIDOS_PROMEDIO], razones[LATIDOS_PROMEDIO], caidas[LATIDOS_PROMEDIO];
  int nHistoria = 0, siguiente = 0;

  // Primera lectura, o la luz cambió de golpe. La primera lectura se les resta a
  // las demás: así los filtros empiezan en 0 y no con un salto de más de 1 V, que
  // es mucho más grande que el latido.
  void empezarDesde(const Lectura &l) {
    altasRojo.pasaAltas(FILTRO_DESDE_HZ, fs);
    bajasRojo.pasaBajas(FILTRO_HASTA_HZ, fs);
    altasIr.pasaAltas(FILTRO_DESDE_HZ, fs);
    bajasIr.pasaBajas(FILTRO_HASTA_HZ, fs);
    inicioRojo = dcRojo = l.rojo;
    inicioIr = dcIr = l.ir;
    anteriorIr = 0;
    n = 0;
    primera = false;
    borrar();
  }

  bool marcarLatido() {
    if (!hayMarca) {                      // la primera marca solo sirve de punto de partida
      ponerMarca();
      return false;
    }
    float intervalo = (nCaidaMayor - nMarca) / fs;

    // Esta caída es mucho más fuerte que la de la marca anterior: la anterior
    // era la muesca, no un latido. Se empieza a contar desde aquí.
    if (caidaMayor * FRACCION_CAIDA > caidaMarca && intervalo >= LATIDO_MIN_S) {
      nHistoria = siguiente = 0;
      umbral = FRACCION_CAIDA * caidaMayor;
      ponerMarca();
      return false;
    }

    // Demasiado pronto para ser otro latido: se ignora y se sigue igual.
    if (intervalo < LATIDO_MIN_S) return false;

    bool nuevo = false;
    float ppIr = maxIr - minIr, ppRojo = maxRojo - minRojo;
    float dcR = sumaDcRojo / nVentana, dcI = sumaDcIr / nVentana;
    if (ppIr >= AMPLITUD_MINIMA) nUltimaActividad = n;   // parece pulso: no borrar
    if (intervalo <= LATIDO_MAX_S && ppIr >= AMPLITUD_MINIMA && ppRojo > 0 && dcR > 0 && dcI > 0) {
      intervalos[siguiente] = intervalo;
      razones[siguiente] = (ppRojo / dcR) / (ppIr / dcI);
      caidas[siguiente] = caidaMayor;
      siguiente = (siguiente + 1) % LATIDOS_PROMEDIO;
      if (nHistoria < LATIDOS_PROMEDIO) nHistoria++;

      float mayor = 0;                    // el umbral sigue a la caída más fuerte reciente
      for (int i = 0; i < nHistoria; i++) if (caidas[i] > mayor) mayor = caidas[i];
      umbral = FRACCION_CAIDA * mayor;
      nuevo = calcular();
    }
    ponerMarca();
    return nuevo;
  }

  void ponerMarca() {
    nMarca = nCaidaMayor;
    caidaMarca = caidaMayor;
    hayMarca = true;
    maxIr = maxRojo = -1e30f;
    minIr = minRojo = 1e30f;
    sumaDcRojo = sumaDcIr = 0;
    nVentana = 0;
  }

  bool calcular() {
    if (nHistoria < LATIDOS_MINIMOS) return false;
    float r = mediana(razones, nHistoria);
    float spo2 = SPO2_A - SPO2_B * r;
    if (spo2 > 100) spo2 = 100;
    if (spo2 < 0) spo2 = 0;
    resultado.bpm = 60.0f / promedioRecortado(intervalos, nHistoria);
    resultado.r = r;
    resultado.spo2 = spo2;
    resultado.latidos++;
    resultado.valido = true;
    return true;
  }

  // Sin pulso (se quitó el dedo, o solo hay ruido): se empieza de cero.
  void borrar() {
    nHistoria = siguiente = 0;
    hayMarca = cayendo = false;
    umbral = 3.1416f * AMPLITUD_MINIMA / fs;   // muy bajo: lo que caería un pulso mínimo
    nUltimaActividad = n;
    resultado.valido = false;
    resultado.latidos = 0;
    maxIr = maxRojo = -1e30f;
    minIr = minRojo = 1e30f;
    sumaDcRojo = sumaDcIr = 0;
    nVentana = 0;
  }
};
