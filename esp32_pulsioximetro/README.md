# Parte digital del pulsioxímetro

Programa en Arduino (C++) para la ESP32-C3 Super Mini. Controla los LEDs y los interruptores del circuito, lee el ADC, calcula el pulso y la SpO₂ y los muestra en la pantalla OLED.

## Cómo viaja la señal

```
ESP32 (8 pasos) -> LEDs -> dedo -> OPT101 -> S/H y restador -> demux -> filtros
                                                                          |
        pantalla OLED <- pulso y SpO2 <- procesamiento <- ADS1115 <-------+
```

## Los archivos

| Archivo | Qué hace | Dónde mirar |
|---|---|---|
| `esp32_pulsioximetro.ino` | Junta todo: cada 10 ms lee, calcula y muestra | `loop()` |
| `secuencia_leds.h` | Los 8 pasos: LEDs, S/H y demux | `TABLA` y `pasarAlSiguientePaso()` |
| `ADS1115.h` | Librería del ADC externo (I2C) | `read()` y `rawToVoltage()` |
| `procesamiento.h` | De los 4 voltajes a pulso y SpO₂ | `agregar()` y `marcarLatido()` |
| `pantalla_pulso.h` | Librería de la pantalla: la onda, el pulso y la SpO₂ | `dibujar()` y `actualizar()` |
| `simulador.h` | Un dedo inventado para probar sin circuito | `siguiente()` |

Aparte, en la carpeta `prueba_pantalla_ads1115`, hay un programa corto para probar solo el ADC y la pantalla: muestra el voltaje de la entrada A0. Va en otra carpeta porque Arduino une todos los `.ino` de una misma carpeta, y no puede haber dos `setup()`.

## Qué hay que instalar

1. Arduino IDE > Gestor de placas > **esp32** de Espressif, versión 3 o más nueva.
2. Administrar Bibliotecas > **Adafruit SSD1306** (para la pantalla). Cuando pregunte por las dependencias, elegir **Instalar todo** (Adafruit GFX y Adafruit BusIO).

`soc/gpio_reg.h`, `Wire.h` y `Arduino.h` vienen con el paquete esp32: no se descargan aparte. Si sale `soc/gpio_reg.h: No such file or directory`, hay otra placa seleccionada.

Placa: "Nologo ESP32C3 Super Mini" o "ESP32C3 Dev Module", con Herramientas > **USB CDC On Boot > Enabled** (si no, no se ve nada en el monitor).

## Conexiones

Los pines son una propuesta: se cambian en `PINES`, al principio del `.ino`.

| ESP32-C3 | Va a | Qué significa |
|---|---|---|
| GPIO4 | transistor del LED rojo | 1 = prendido |
| GPIO5 | transistor del LED IR | 1 = prendido |
| GPIO3 | control del 74HC4066 (S/H) | 1 = muestra, 0 = retiene |
| GPIO1 | entrada A del 74HC4052 | 0 = canal rojo, 1 = canal IR |
| GPIO0 | entrada INH (E) del 74HC4052 | 1 = todo abierto, 0 = conectado |
| GPIO6 | SDA del ADS1115 y de la OLED | datos I2C |
| GPIO7 | SCL del ADS1115 y de la OLED | reloj I2C |

- La entrada B del 74HC4052 va a tierra, porque solo se usan los canales 0 (rojo) y 1 (IR).
- Mientras la ESP32 arranca, los pines quedan sueltos. Conviene una resistencia de 10 kΩ a tierra en los LEDs y en el S/H, y una de 10 kΩ a 3.3 V en INH.
- El 74HC4066 y el 74HC4052 tienen que ir a 3.3 V. Con 5 V puede que no reconozcan el 1 de 3.3 V de la ESP32.

Entradas del ADS1115 (dirección 0x48, rango ±4.096 V):

| Entrada | Señal |
|---|---|
| A0 | AC rojo (el latido, amplificado) |
| A1 | AC IR |
| A2 | DC rojo (el nivel de luz) |
| A3 | DC IR |

## La secuencia de 8 pasos

| Paso | Tiempo (µs) | LED rojo | LED IR | S/H | Demux | Qué pasa |
|---|---|---|---|---|---|---|
| 1 | 0 – 312.5 | | | retiene | abierto | esperar a que se apague la luz anterior |
| 2 | 312.5 – 625 | | | **muestra** | abierto | guardar la luz ambiente |
| 3 | 625 – 937.5 | **sí** | | retiene | abierto | esperar a que suba la luz roja |
| 4 | 937.5 – 1250 | **sí** | | retiene | **rojo** | medir rojo − ambiente |
| 5 | 1250 – 1562.5 | | | retiene | abierto | esperar a que se apague el rojo |
| 6 | 1562.5 – 1875 | | | **muestra** | abierto | guardar otra vez la luz ambiente |
| 7 | 1875 – 2187.5 | | **sí** | retiene | abierto | esperar a que suba la luz IR |
| 8 | 2187.5 – 2500 | | **sí** | retiene | **IR** | medir IR − ambiente |

- **Por qué 8 pasos:** el OPT101 tarda unos 160 µs en estabilizarse cuando cambia la luz. En el primer paso de cada luz se espera y en el segundo se mide.
- **Por qué 400 Hz:** a 400 vueltas por segundo cada paso dura 312.5 µs, más que los 160 µs. A 800 duraría 156.25 µs y no alcanza. Se cambia en `VUELTAS_POR_SEGUNDO`.
- **Orden en cada cambio:** primero se abren los interruptores, después cambian los LEDs y al final se cierra el interruptor que toque. Así no se mide el instante del cambio.
- Un temporizador de la ESP32 llama a `pasarAlSiguientePaso()`, así que la secuencia no depende de lo que esté haciendo el `loop()`.

## De los voltajes al resultado

1. Se leen las 4 entradas del ADC 100 veces por segundo.
2. El AC se filtra entre 0.5 y 5 Hz: solo queda lo que puede ser un latido.
3. Un latido se marca donde la señal IR cae más rápido. Es cuando entra la sangre y pasa menos luz.
4. Pulso = 60 / segundos entre latidos.
5. R = (AC rojo / DC rojo) / (AC IR / DC IR), y SpO₂ = 110 − 25 × R.
6. Se usan los últimos 5 latidos, para que uno malo no cambie el resultado. Si en 3 s no hay pulso, la pantalla muestra `--` y una línea recta.

### De dónde salen los números

| Qué | Valor | De dónde sale |
|---|---|---|
| Fórmula de la SpO₂ | 110 − 25 × R | Guía de diseño del grupo. Coincide con la nota AN4327 de Freescale: R = 1 es 85 % y R = 0.4 es 100 % |
| Filtro del AC | 0.5 a 5 Hz | Guía de diseño del grupo. Son dos filtros Butterworth de segundo orden: un pasa altas y un pasa bajas |
| Promedio | 5 latidos | AN4327 también promedia las últimas 5 medidas |
| Umbral del latido | 65 % de la caída más fuerte | Elegido y probado con la señal simulada. Hay que revisarlo con señales reales |
| Amplitud mínima | 0.01 V | Valor de arranque. Hay que revisarlo con el circuito |

## La pantalla y el ADC en los mismos cables

Mandar una imagen completa por I2C ocupa los cables unos 25 ms, pero el ADC se lee cada 10 ms. Por eso `actualizar()` manda la imagen en 16 franjas, una después de cada lectura. La pantalla se renueva unas 6 veces por segundo y las lecturas no se atrasan.

## Cómo probarlo

| Prueba | Qué hacer | Qué se debe ver |
|---|---|---|
| Sin circuito | `SIMULAR = true` y subir | En el Serial Plotter (115200), la onda del pulso. Con `e`, unos 75 lpm y 97.5 %. Con `d` se quita el dedo |
| Pantalla | Conectar la OLED a 6 y 7 | La onda, los números y el aviso "SIM" |
| Solo ADC y pantalla | Abrir `prueba_pantalla_ads1115` y subirlo | El voltaje de A0, en la onda y en el monitor |
| Secuencia | Osciloscopio en GPIO4 y GPIO5 | Pulsos de 625 µs cada 2.5 ms, nunca los dos a la vez |
| Secuencia a simple vista | `VUELTAS_POR_SEGUNDO = 1` | Cada paso dura 1/8 de segundo. Solo si la corriente de los LEDs es segura de forma continua (unos 20 mA) |
| Con el circuito | `SIMULAR = false` | La medida del dedo |

## Qué se ha comprobado y qué falta

Comprobado en el computador, con la placa, el ADC y la pantalla simulados: los 8 pasos y su orden, pulsos de 40 a 180 lpm (error menor que 2 lpm), SpO₂ de 85 a 100 %, y que dibujar la pantalla no atrasa las lecturas. Compila para la ESP32-C3 Super Mini.

Falta:

- Probarlo en la placa y con el circuito.
- Confirmar los pines y qué señal va en cada entrada del ADC.
- Si la ganancia del AC rojo y la del AC IR no son iguales, ponerlas en `GANANCIA_AC_ROJO` y `GANANCIA_AC_IR` (en `procesamiento.h`).
- Calibrar `SPO2_A` y `SPO2_B` (en `procesamiento.h`) con el oxímetro comercial.

Es un prototipo académico, no un equipo médico.
