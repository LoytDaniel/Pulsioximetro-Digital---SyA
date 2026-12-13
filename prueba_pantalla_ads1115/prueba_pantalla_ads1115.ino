#include <Wire.h>
#include "../esp32_pulsioximetro/ADS1115.h"
#include "../esp32_pulsioximetro/pantalla_pulso.h"

#if CONFIG_IDF_TARGET_ESP32C3
const int PIN_SDA = 6;
const int PIN_SCL = 7;
#else
const int PIN_SDA = 21;
const int PIN_SCL = 22;
#endif

const uint8_t OLED_ADDR = 0x3C;
const uint8_t ADS_ADDR = 0x48;
const int ADS_GANANCIA = 1;  // Rango +/-4.096 V
const int ADS_VELOCIDAD = 7; // 860 muestras/s

Adafruit_SSD1306 oled(128, 64, &Wire, -1);
PantallaPulso pantalla(oled);
ADS1115 ads(ADS_GANANCIA, ADS_ADDR);

void detenerConError(const char *mensaje) {
  Serial.println(mensaje);
  while (true) delay(1000);
}

void setup() {
  Serial.begin(115200);
  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(400000);

  if (!oled.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    detenerConError("No se pudo iniciar la pantalla OLED (0x3C)");
  }

  Wire.beginTransmission(ADS_ADDR);
  if (Wire.endTransmission() != 0) {
    detenerConError("No se encuentra el ADS1115 en 0x48");
  }
}

void loop() {
  static uint32_t ultimaMuestra = 0;
  static uint32_t ultimoDibujo = 0;
  uint32_t ahora = millis();

  if (ahora - ultimaMuestra >= 10) {
    ultimaMuestra = ahora;
    int16_t raw = ads.read(ADS_VELOCIDAD, Mux::SINGLE_0);
    float voltaje = ads.rawToVoltage(raw);
    pantalla.agregarMuestra(voltaje);
    Serial.print("AIN0 raw=");
    Serial.print(raw);
    Serial.print(", voltaje=");
    Serial.print(voltaje, 3);
    Serial.println(" V");
  }

  if (ahora - ultimoDibujo >= 100) {
    ultimoDibujo = ahora;
    pantalla.mostrar(0, 0, true);
  }
}
