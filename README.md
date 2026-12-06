# Pulsioxímetro Digital - SyA
 
Proyecto final de Sensores y Actuadores, Universidad Nacional de Colombia.
 
## Autores
 
- Daniela Sabogal Suárez
- Daniel Felipe Loy Arias
- María Paula Rubiano Téllez
- Laura Sofía Ruiz Constante
 
## Roles
 
| Integrante | Rol |
|---|---|
| Daniela Sabogal Suárez | Acondicionamiento analógico de la señal (extracción y filtrado) |
| Daniel Felipe Loy Arias | Acondicionamiento analógico de la señal (extracción y filtrado) |
| María Paula Rubiano Téllez | Acondicionamiento analógico de la señal (amplificación y offset) |
| Laura Sofía Ruiz Constante | Acondicionamiento digital |
 
## Objetivos
 
### Objetivo general
 
Desarrollar un pulsioxímetro digital que mida la saturación de oxígeno en la sangre (SpO₂) y el pulso cardiaco, por medio del principio de funcionamiento fotoeléctrico de transmitancia.
 
### Objetivos específicos
 
1. Diseñar el acondicionamiento analógico y digital de la señal del sensor, que permita extraer el espectro útil de la señal recolectada.
2. Implementar una pantalla OLED como indicador que muestre la SpO₂ y el pulso cardiaco.
3. Realizar pruebas de funcionamiento en diferentes tonalidades de piel, para verificar las mediciones a distintos niveles de melanina.
4. Fabricar una placa de circuito impreso (PCB) junto con la envolvente estructural, para consolidar un producto final estético y funcional.
 
## Alcance esperado
 
Prototipo funcional de pulsioxímetro de dedo, hecho desde cero, que mide SpO₂ y frecuencia cardiaca por transmitancia.
 
| Componente | Alcance |
|---|---|
| **Sensor óptico** | LED rojo (650 nm), LED infrarrojo (950 nm) y fotodiodo. Parpadeo alterno y resta de luz ambiental. |
| **Procesamiento** | **Analógico:** transimpedancia, filtrado, amplificación y offset. **Digital:** filtrado y cálculo de SpO₂ y frecuencia cardiaca. |
| **Prototipo final** | Pantalla OLED con SpO₂ y pulso en tiempo real, integrada en una PCB y una carcasa propias. |
| **Calibración** | Calibrado para una sola persona, con un oxímetro comercial como referencia. |
 
### Limitaciones
 
- Es un prototipo académico, no un equipo médico.
- Las mediciones se realizan en reposo.
 