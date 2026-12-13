/*
  pantalla_pulso.h
  ---------------------------------------------------------------
  Muestra en una pantalla OLED SSD1306 de 128x64:

    - ARRIBA : la onda del pulso. Si no hay pulso, una línea recta.
    - ABAJO  : las pulsaciones (BPM) y la SpO2, en números grandes,
               uno al lado del otro.

         ┌────────────────────────────┐
         │  ~~~/\~~~~/\~~~~/\~~~      │  <- onda (filas 0 a 25)
         │────────────────────────────│  <- línea separadora
         │   BPM          SpO2 %      │  <- etiquetas pequeñas
         │   72            98         │  <- números grandes
         └────────────────────────────┘

  Usa la librería Adafruit_SSD1306 (instala también Adafruit_GFX).

  ---------------------------------------------------------------
  CÓMO SE USA (en tu .ino)
  ---------------------------------------------------------------
    #include <SPI.h>
    #include "pantalla_pulso.h"

    // Pantalla por SPI (ajusta los pines a los tuyos):
    Adafruit_SSD1306 oled(128, 64, &SPI, PIN_DC, PIN_RST, PIN_CS, 8000000UL);
    // Si fuera por I2C, en su lugar:
    //   Adafruit_SSD1306 oled(128, 64, &Wire, -1);

    PantallaPulso pantalla(oled);

    void setup() {
      SPI.begin(PIN_SCK, -1, PIN_MOSI, PIN_CS);
      oled.begin(SSD1306_SWITCHCAPVCC, 0, true, false);   // SPI
      // Con I2C:  oled.begin(SSD1306_SWITCHCAPVCC, 0x3C);
    }

    void loop() {
      // 1) En CADA muestra nueva (p. ej. 100 veces por segundo):
      pantalla.agregarMuestra(valorOnda);

      // 2) Unas 10 veces por segundo, refrescar la pantalla:
      pantalla.mostrar(spo2, bpm, hayPulso);
    }

  Si el ADC va en los mismos cables I2C, usar actualizar() en vez de
  mostrar(): mostrar() ocupa los cables unos 25 ms seguidos y se atrasan las
  lecturas. actualizar() manda la imagen en 16 franjas, una por lectura.

      pantalla.agregarMuestra(valorOnda);
      pantalla.actualizar(spo2, bpm, hayPulso);   // una vez por lectura

  - valorOnda : la señal del pulso YA FILTRADA (la que sube con cada
                latido, por ejemplo ac_ir).
  - spo2, bpm : los valores calculados.
  - hayPulso  : true si el algoritmo detecta un pulso válido,
                false si no hay dedo o no se detecta nada.
*/

#pragma once

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ===================== AJUSTES (puedes cambiarlos) =====================

// Pantalla de 128 x 64 píxeles
constexpr int PANT_ANCHO = 128;
constexpr int PANT_ALTO  = 64;
constexpr uint8_t DIRECCION_PANTALLA = 0x3C;   // solo si va por I2C

// Zona de la onda: filas 0 a 25, y una línea separadora en la fila 27
constexpr int ONDA_ALTO = 26;
constexpr int LINEA_Y   = 27;

// Etiquetas (texto pequeño) y números (texto grande)
constexpr int ETIQUETA_Y    = 30;
constexpr int ETIQUETA_TAM  = 1;
constexpr int NUMERO_Y      = 40;
constexpr int NUMERO_TAM    = 3;      // 3 = cada dígito mide 18 x 24 píxeles

// Cuántas muestras se saltan para dibujar la onda.
// La pantalla tiene 128 columnas = 128 puntos. A 100 muestras por segundo:
//   SUBMUESTREO 1 -> se ve 1.3 s de onda (casi un solo latido)
//   SUBMUESTREO 3 -> se ven 3.8 s (3 a 5 latidos)   <- recomendado
constexpr uint8_t SUBMUESTREO = 3;

// Textos de las etiquetas
constexpr const char *TEXTO_BPM  = "BPM";
constexpr const char *TEXTO_SPO2 = "SpO2 %";

// ========================================================================

constexpr int COLUMNA_ANCHO = PANT_ANCHO / 2;   // cada número tiene media pantalla

class PantallaPulso {
 public:
  // Recibe la pantalla ya creada en el .ino (ver ejemplo arriba)
  explicit PantallaPulso(Adafruit_SSD1306 &oled) : _oled(oled) {}

  // Guarda un punto de la onda. Llamar en cada muestra.
  void agregarMuestra(float valor) {
    _cuenta++;
    if (_cuenta < SUBMUESTREO) return;     // se salta las muestras sobrantes
    _cuenta = 0;

    _onda[_pos] = valor;                   // guarda en la posición actual
    _pos = (_pos + 1) % PANT_ANCHO;        // y avanza (al llegar al final vuelve a 0)
  }

  // Dibuja todo y lo envía a la pantalla de una sola vez (unos 25 ms por I2C).
  void mostrar(int spo2, int bpm, bool hayPulso) {
    dibujar(spo2, bpm, hayPulso, "");
    _oled.display();                       // sin esto no se ve nada
  }

  // Lo mismo, pero por pedazos: cada llamada manda una franja vertical de las
  // 16 (menos de 2 ms), de izquierda a derecha. Solo para la pantalla por I2C.
  // "aviso" es un texto corto (3 letras) que sale entre las dos etiquetas.
  void actualizar(int spo2, int bpm, bool hayPulso, const char *aviso = "") {
    if (_franja == 0) dibujar(spo2, bpm, hayPulso, aviso);   // imagen nueva

    const int x = _franja * FRANJA_ANCHO;                    // primera columna
    const uint8_t zona[] = { 0x00,                           // 0x00 = siguen órdenes
                             SSD1306_COLUMNADDR, (uint8_t)x, (uint8_t)(x + FRANJA_ANCHO - 1),
                             SSD1306_PAGEADDR, 0, FILAS - 1 };
    enviar(zona, sizeof(zona));

    uint8_t datos[1 + FILAS * FRANJA_ANCHO] = { 0x40 };      // 0x40 = sigue imagen
    for (int fila = 0; fila < FILAS; fila++) {
      memcpy(datos + 1 + fila * FRANJA_ANCHO,
             _oled.getBuffer() + fila * PANT_ANCHO + x, FRANJA_ANCHO);
    }
    enviar(datos, sizeof(datos));
    _franja = (_franja + 1) % FRANJAS;
  }

 private:
  static const int FRANJAS = 16;
  static const int FRANJA_ANCHO = PANT_ANCHO / FRANJAS;      // 8 columnas
  static const int FILAS = PANT_ALTO / 8;                    // cada byte son 8 puntos de alto

  void enviar(const uint8_t *datos, int cuantos) {
    Wire.beginTransmission(DIRECCION_PANTALLA);
    Wire.write(datos, cuantos);
    Wire.endTransmission();
  }

  // Dibuja en la memoria de la ESP32. Todavía no se ve en la pantalla.
  void dibujar(int spo2, int bpm, bool hayPulso, const char *aviso) {
    _oled.clearDisplay();
    _oled.setTextColor(SSD1306_WHITE);
    _oled.setTextWrap(false);

    dibujarOnda(hayPulso);
    _oled.drawFastHLine(0, LINEA_Y, PANT_ANCHO, SSD1306_WHITE);

    dibujarDato(0,             TEXTO_BPM,  bpm,  hayPulso);   // columna izquierda
    dibujarDato(COLUMNA_ANCHO, TEXTO_SPO2, spo2, hayPulso);   // columna derecha

    _oled.setTextSize(ETIQUETA_TAM);                          // aviso, en el centro
    _oled.setCursor((PANT_ANCHO - (int)strlen(aviso) * 6) / 2, ETIQUETA_Y);
    _oled.print(aviso);
  }

  Adafruit_SSD1306 &_oled;
  float   _onda[PANT_ANCHO] = {};          // los últimos 128 puntos de la onda
  int     _pos    = 0;                     // dónde se guardará el próximo punto
  uint8_t _cuenta = 0;                     // cuenta para saltar muestras
  int     _franja = 0;                     // qué franja de la imagen sigue

  // ---- La onda ----
  void dibujarOnda(bool hayPulso) {
    // Sin pulso: línea recta en medio de la zona
    if (!hayPulso) {
      lineaRecta();
      return;
    }

    // Busca el valor más bajo y el más alto, para escalar la onda al alto
    // disponible. Así se ve bien sin importar la amplitud de la señal.
    float minimo = _onda[0];
    float maximo = _onda[0];
    for (int i = 1; i < PANT_ANCHO; i++) {
      if (_onda[i] < minimo) minimo = _onda[i];
      if (_onda[i] > maximo) maximo = _onda[i];
    }
    float rango = maximo - minimo;
    if (rango < 0.001f) {                  // señal totalmente plana
      lineaRecta();
      return;
    }

    // Dibuja de izquierda a derecha. El punto más antiguo es el de _pos,
    // por eso la onda "avanza" hacia la izquierda con el tiempo.
    int yAnterior = 0;
    for (int x = 0; x < PANT_ANCHO; x++) {
      float valor = _onda[(_pos + x) % PANT_ANCHO];

      // 0.0 = valor mínimo (abajo)   1.0 = valor máximo (arriba)
      float normalizado = (valor - minimo) / rango;

      // En pantalla la fila 0 está ARRIBA, por eso se resta.
      // Se deja 1 píxel de margen arriba y abajo.
      int y = (ONDA_ALTO - 2) - (int)(normalizado * (ONDA_ALTO - 3));

      if (x > 0) _oled.drawLine(x - 1, yAnterior, x, y, SSD1306_WHITE);
      yAnterior = y;
    }
  }

  void lineaRecta() {
    _oled.drawFastHLine(0, ONDA_ALTO / 2, PANT_ANCHO, SSD1306_WHITE);
  }

  // ---- Etiqueta + número de una columna ----
  void dibujarDato(int xColumna, const char *etiqueta, int valor, bool valido) {
    char texto[5];
    if (valido && valor > 0) {
      snprintf(texto, sizeof(texto), "%d", constrain(valor, 0, 999));
    } else {
      strcpy(texto, "--");                 // sin dato válido se muestra --
    }
    dibujarCentrado(etiqueta, xColumna, ETIQUETA_Y, ETIQUETA_TAM);
    dibujarCentrado(texto,    xColumna, NUMERO_Y,   NUMERO_TAM);
  }

  // Escribe un texto centrado dentro de una columna
  void dibujarCentrado(const char *texto, int xColumna, int y, int tam) {
    int anchoTexto = strlen(texto) * 6 * tam;      // cada letra ocupa 6 px a tamaño 1
    int x = xColumna + (COLUMNA_ANCHO - anchoTexto) / 2;
    _oled.setTextSize(tam);
    _oled.setCursor(x, y);
    _oled.print(texto);
  }
};
