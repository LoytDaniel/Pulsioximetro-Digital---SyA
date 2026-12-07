/*
  ADS1115.h - Libreria para el ADC ADS1115 sencilla
  ---------------------------------------------------------
    La idea es establecer las configuraciones basica necesarias para
    el funcionamiento del ADC. Se van a poder variar los canales de 
    entrada, la ganancia y la velocidad de conversion. 
*/

#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <cstdint>

const uint8_t REGISTER_CONVERT = 0x00;
const uint8_t REGISTER_CONFIG = 0x01;

// Estado del ADC
const uint16_t OS_SINGLE = 0x8000; // Write
const uint16_t OS_BUSY = 0x0000; // Read: Bit=0 esta realizando una conversion
const uint16_t OS_NOTBUSY = 0x8000; // Read: Bit=1 ya termino la conversion

enum class Mux : uint16_t {
  DIFF_0_1 = 0x0000, // Diferencial VAL=AIN0 REF=AIN1
  DIFF_2_3 = 0x3000, // Diferencial VAL=AIN2 REF=AIN3
  SINGLE_0 = 0x4000, // Solo AIN0 (default in datasheet)
  SINGLE_1 = 0x5000, // Solo AIN1
  SINGLE_2 = 0x6000, // Solo AIN2
  SINGLE_3 = 0x7000  // Solo AIN3
};

// Ganancia programable
static constexpr uint16_t PGA[] = {
    0x0000,  // +/-6.144V rango  =  ganancia 2/3
    0x0200,  // +/-4.096V rango  =  ganancia 1
    0x0400,  // +/-2.048V rango  =  ganancia 2 (default in datasheet)
    0x0600,  // +/-1.024V rango  =  ganancia 4
    0x0800,  // +/-0.512V rango  =  ganancia 8
    0x0A00   // +/-0.256V rango  =  ganancia 16
};

const uint16_t MODE = 0x0100; // Por defecto - single shot
const uint16_t COMP_QUE = 0x0003; // Valor por defecto 

//Data rate (los pongo todos por tantear)
static constexpr uint16_t DR[] = {
    0x0000, // 8 muestras por segundo
    0x0020, // 16 muestras por segundo
    0x0040, // 32 muestras por segundo
    0x0060, // 64 muestras por segundo
    0x0080, // 128 muestras por segundo - por defecto
    0x00A0, // 250 muestras por segundo
    0x00C0, // 475 muestras por segundo
    0x00E0, // 860 muestras por segundo
};

// Coonversion a voltios
static constexpr float PGAV[] = {
    6.144,  // 2/3x
    4.096,  // 1x
    2.048,  // 2x
    1.024,  // 4x
    0.512,  // 8x
    0.256  // 16x
};

class ADS1115 {
    private:
        TwoWire& _bus;
        uint8_t address;
        int gain;
    
        public:
        ADS1115( int gain, uint8_t address, TwoWire& bus = Wire): _bus(bus), address(address), gain(gain) {}

        bool writeRegister(uint8_t reg, uint16_t value) {
            _bus.beginTransmission(address);
            _bus.write(reg);
            _bus.write((uint8_t)(value >> 8)); // MSB
            _bus.write((uint8_t)(value & 0xFF)); // LSB
            return _bus.endTransmission() == 0;
        }

        uint16_t readRegister(uint8_t reg){
            _bus.beginTransmission(address);
            _bus.write(reg);
            _bus.endTransmission(false);
            _bus.requestFrom(address, (uint8_t)2);
            uint8_t msb = _bus.read();
            uint8_t lsb = _bus.read();
            return (uint16_t)((msb << 8) | lsb);
        }

        int16_t read(int rate=4, Mux canal=Mux::SINGLE_0){
            uint16_t config = static_cast<uint16_t>(canal) | 
                        PGA[gain] | DR[rate] |MODE | 
                        COMP_QUE |OS_SINGLE; 
            if (!writeRegister(_REGISTER_CONFIG, config)) return 0;

            while (!(readRegister(REGISTER_CONFIG) & OS_NOTBUSY)) delayMicroseconds(100);
            return (int16_t)readRegister(_REGISTER_CONVERT);
        }

        float rawToVoltage(int16_t raw) {
            return (float)raw * PGAV[gain] / 32768.0f;
        }

};