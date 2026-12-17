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
| `procesamiento.h` | De los 2 voltajes (rojo e IR) a pulso y SpO₂ | `agregar()` y `marcarLatido()` |
| `pantalla_pulso.h` | Librería de la pantalla: la onda, el pulso y la SpO₂ | `dibujar()` y `actualizar()` |
| `simulador.h` | Un dedo inventado para probar sin circuito | `siguiente()` |

Aparte, en la carpeta `prueba_pantalla_ads1115`, hay un programa corto para probar solo el ADC y la pantalla: muestra el voltaje de la entrada A0. Va en otra carpeta porque Arduino une todos los `.ino` de una misma carpeta, y no puede haber dos `setup()`.

## Qué hay que instalar

1. Arduino IDE > Gestor de placas > **esp32** de Espressif, versión 3 o más nueva.
2. Administrar Bibliotecas > **Adafruit SSD1306** (para la pantalla). Cuando pregunte por las dependencias, elegir **Instalar todo** (Adafruit GFX y Adafruit BusIO).

`soc/gpio_reg.h`, `Wire.h` y `Arduino.h` vienen con el paquete esp32: no se descargan aparte. Si sale `soc/gpio_reg.h: No such file or directory`, hay otra placa seleccionada.

Placa: "Nologo ESP32C3 Super Mini" o "ESP32C3 Dev Module", con Herramientas > **USB CDC On Boot > Enabled** (si no, no se ve nada en el monitor).

## Conexiones

Los pines son una propuesta: se cambian en `PINES`, al principio del `.ino`. La tabla es para la ESP32-C3 Super Mini. En una ESP32 clásica (la grande) el programa usa otros: LED rojo 25, LED IR 26, S/H 27, canal del demux 18, INH 19, SDA 21, SCL 22 y botón 32.

| ESP32-C3 | Va a | Qué significa |
|---|---|---|
| GPIO4 | transistor del LED rojo | 1 = prendido |
| GPIO2 | transistor del LED IR | 1 = prendido |
| GPIO3 | control del 74HC4066 (S/H) | 1 = muestra, 0 = retiene |
| GPIO1 | entrada A del 74HC4052 | 0 = canal rojo, 1 = canal IR |
| GPIO0 | entrada INH (E) del 74HC4052 | 1 = todo abierto, 0 = conectado |
| GPIO6 | SDA del ADS1115 y de la OLED | datos I2C |
| GPIO7 | SCL del ADS1115 y de la OLED | reloj I2C |
| GPIO10 | botón para empezar una medida, entre el pin y tierra | 0 = oprimido |

- El programa arranca apagado y funciona como un pulsioxímetro de farmacia. Al oprimir el botón empieza una medida de 60 s (en la pantalla se ven los segundos que faltan). Al terminar se apagan los LEDs y queda el RESULTADO: el promedio del pulso y la SpO₂ de los latidos buenos, sin los primeros 10 s. A los 30 s la pantalla se apaga sola. Oprimir el botón durante la medida la cancela. Los tiempos se cambian en `SEGUNDOS_MEDIDA`, `SEGUNDOS_DESCARTE` y `SEGUNDOS_RESULTADO`, al principio del `.ino`.
- La entrada B del 74HC4052 va a tierra, porque solo se usan los canales 0 (rojo) y 1 (IR).
- Mientras la ESP32 arranca, los pines quedan sueltos. Conviene una resistencia de 10 kΩ a tierra en el S/H, y una de 10 kΩ a 3.3 V en INH.
- El 74HC4066 y el 74HC4052 tienen que ir a 3.3 V. Con 5 V puede que no reconozcan el 1 de 3.3 V de la ESP32.

Entradas del ADS1115 (dirección 0x48, rango ±4.096 V):

| Entrada | Señal |
|---|---|
| A0 | Rojo completo: nivel de luz (DC) con el latido (AC) encima |
| A1 | IR completo: DC con AC |
| A2 y A3 | Sin usar |

El AC y el DC se separan en el programa, no en el circuito. Para que funcione:

- Entre el demux y el ADC **no puede haber un pasa altas ni un offset**: cambian el DC, y sin el DC no hay SpO₂. Un pasa bajas sí se puede, igual en los dos canales.
- En cada salida del demux (rojo e IR) va **un condensador a tierra** (10 nF en la guía de diseño, igual en los dos). El demux conecta cada señal solo 1/8 del tiempo, y el condensador sostiene el voltaje mientras el ADC lo mide. Sin él, la medida no sirve.
- Si se amplifica, se amplifica la señal completa, sin pasar del voltaje con que se alimenta el ADS1115.
- Conviene que el DC quede alto (entre 1 y 2 V) sin saturar el OPT101: el latido es cerca del 1 o 2 % del DC, y mientras más grande, mejor se mide.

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

1. Se leen rojo e IR 100 veces por segundo. Cada uno se mide 2 veces y se promedia.
2. Se separan: un filtro de 0.5 a 5 Hz deja solo el latido (AC) y un promedio lento deja solo el nivel de luz (DC).
3. Un latido se marca donde la señal IR cae más rápido. Es cuando entra la sangre y pasa menos luz.
4. Pulso = 60 / segundos entre latidos.
5. R = (AC rojo / DC rojo) / (AC IR / DC IR), y SpO₂ = 110 − 25 × R.
6. Se usan los últimos 5 latidos, para que uno malo no cambie el resultado. Si la luz cambia más del 20 % de golpe (se puso o se quitó el dedo) o pasan 3 s sin pulso, se empieza de cero y la pantalla muestra `--` y una línea recta.

### De dónde salen los números

| Qué | Valor | De dónde sale |
|---|---|---|
| Fórmula de la SpO₂ | 110 − 25 × R | Guía de diseño del grupo. Coincide con la nota AN4327 de Freescale: R = 1 es 85 % y R = 0.4 es 100 % |
| Filtro del AC | 0.5 a 5 Hz | Guía de diseño del grupo. Son dos filtros Butterworth de segundo orden: un pasa altas y un pasa bajas |
| Por qué filtros y no solo restar el promedio | | Restar un promedio (DC = promedio, AC = señal − DC) también sirve, y el DC se calcula así. Para el AC, en la simulación el filtro de segundo orden tuvo menos de la mitad del error en SpO₂, porque quita mejor la deriva de la respiración |
| Promedio | 5 latidos | AN4327 también promedia las últimas 5 medidas |
| Umbral del latido | 65 % de la caída más fuerte | Elegido y probado con la señal simulada. Hay que revisarlo con señales reales |
| Amplitud mínima | 3 mV | Valor de arranque. Hay que revisarlo con el circuito |
| Cambio de luz | 20 % | Elegido: un latido cambia la luz mucho menos que eso |

## La pantalla y el ADC en los mismos cables

Mandar una imagen completa por I2C ocupa los cables unos 25 ms, pero el ADC se lee cada 10 ms. Por eso `actualizar()` manda la imagen en 16 franjas, una después de cada lectura. La pantalla se renueva unas 6 veces por segundo y las lecturas no se atrasan.

## Cómo probarlo

| Prueba | Qué hacer | Qué se debe ver |
|---|---|---|
| Sin circuito | `SIMULAR = true`, subir y oprimir el botón | En el Serial Plotter (115200), la onda del pulso. Con `e`, unos 75 lpm y 90 % (en el simulador R = 0.8). Con `d` se quita el dedo. A los 60 s, la línea `RESULTADO` |
| Pantalla | Conectar la OLED a 6 y 7 y oprimir el botón | La onda, los números y los segundos que faltan. A los 60 s, RESULTADO con "SIM" y los LEDs apagados |
| Solo ADC y pantalla | Abrir `prueba_pantalla_ads1115` y subirlo | El voltaje de A0, en la onda y en el monitor |
| Secuencia | Osciloscopio en GPIO4 y GPIO2, y oprimir el botón | Pulsos de 625 µs cada 2.5 ms, nunca los dos a la vez |
| Secuencia a simple vista | `VUELTAS_POR_SEGUNDO = 1` | Cada paso dura 1/8 de segundo. Solo si la corriente de los LEDs es segura de forma continua (unos 20 mA) |
| Con el circuito | `SIMULAR = false`, subir y oprimir el botón | La medida del dedo |

## Cómo calibrar con el oxímetro comercial

1. Poner `SIMULAR = false`, subir el programa, oprimir el botón y escribir `e` en el monitor (115200). Cada medida dura 60 s: oprimir otra vez para seguir anotando, o subir `SEGUNDOS_MEDIDA` mientras se calibra.
2. Poner el oxímetro comercial en un dedo y el prototipo en otro de la misma mano. Quedarse quieto hasta que los dos se estabilicen.
3. Anotar unas 10 veces la R del prototipo y la SpO₂ del comercial, y sacar el promedio de cada una.
4. Calcular `SPO2_A = SpO₂ comercial + 25 × R` y cambiarlo en `procesamiento.h`. Ejemplo: con 98 % y R = 0.56, A = 98 + 14 = 112.

Así solo se ajusta A. Para ajustar también B harían falta medidas con SpO₂ bajas, y eso no se debe provocar: B se deja en 25. El pulso no se calibra, solo se compara.

## Qué se ha comprobado y qué falta

Comprobado en el computador, con la placa, el ADC y la pantalla simulados: los 8 pasos y su orden, pulsos de 40 a 180 lpm (error menor que 2 lpm), SpO₂ de 85 a 100 % (error de hasta 1.5 % con un latido IR del 2 % del DC; con uno del 1 % llega a 3 %, y con 0.5 % a 6 %), y que dibujar la pantalla no atrasa las lecturas. Compila para la ESP32-C3 Super Mini.

Falta:

- Probarlo en la placa y con el circuito.
- Confirmar los pines y qué señal va en cada entrada del ADC.
- Revisar `AMPLITUD_MINIMA` (en `procesamiento.h`) con señales reales.
- Calibrar `SPO2_A` (en `procesamiento.h`) con el oxímetro comercial.

Es un prototipo académico, no un equipo médico.
