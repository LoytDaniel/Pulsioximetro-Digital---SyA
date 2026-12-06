#miniarchivo para lo basico del ACS1115 (solo lo que voy a usar)
import time
from micropython import const

_REGISTER_CONVERT = const(0x00)
_REGISTER_CONFIG = const(0x01)
_REGISTER_LOWTHRESH = const(0x02)
_REGISTER_HITHRESH = const(0x03)

#Estado del ADC
_OS_SINGLE = const(0x8000)  # Write: 
_OS_BUSY = const(0x0000)  # Read: Bit=0 esta realizando una conversion
_OS_NOTBUSY = const(0x8000)  # Read: Bit=1 ya termino la conversion

# Seleccion de entradas
_MUX = {
    (0,1):const(0x0000), # Diferencial VAL=AIN0 REF=AIN1 
    (2,3):const(0x3000), # Diferencial VAL=AIN2 REF=AIN3
    (0, None): const(0x4000), #Solo AIN0 (default in datasheet)
    (1, None): const(0x5000), #Solo AIN1
    (2, None): const(0x6000), #Solo AIN2
    (3, None): const(0x7000), #Solo AIN3
}

# Ganancia programable

_PGA=(
    const(0x0000),  # +/-6.144V rango  =  ganancia 2/3
    const(0x0200),  # +/-4.096V rango  =  ganancia 1
    const(0x0400),  # +/-2.048V rango  =  ganancia 2 (default in datasheet)
    const(0x0600),  # +/-1.024V rango  =  ganancia 4
    const(0x0800),  # +/-0.512V rango  =  ganancia 8
    const(0x0A00)  # +/-0.256V rango  =  ganancia 16
)


_MODE = const(0x0100) #Por defecto - single shot

#Data rate (los pongo todos por tantear)
_DR = (
    const(0x0000), # 8 muestras por segundo
    const(0x0020), # 16 muestras por segundo
    const(0x0040), # 32 muestras por segundo
    const(0x0060), # 64 muestras por segundo
    const(0x0080), # 128 muestras por segundo - por defecto
    const(0x00A0), # 250 muestras por segundo
    const(0x00C0), # 475 muestras por segundo
    const(0x00E0), # 860 muestras por segundo
    )

#Los COMP_MODE y COMP_POL se dejan por defecto, entonces no hay necesidad de ponerlo como const

_COMP_QUE = const(0x0003) # Valor por defecto (ultimos bits no necesita MASK)

# Para conversión a voltios
_PGA_V = (
    6.144,  # 2/3x
    4.096,  # 1x
    2.048,  # 2x 
    1.024,  # 4x
    0.512,  # 8x
    0.256  # 16x
)

class ADS1115:
    def __init__(self, i2c, address=0x48, gain=1):
        self.i2c = i2c
        self.address = address
        self.gain = gain
        self.trama = bytearray(2)
    
    def _write_reg(self,register, value):
        self.trama[1] = value >> 8
        self.trama[0] = value & 0xFF
        self.i2c.writeto_mem(self.address, register, self.trama)
        
    
    def _read_reg(self, register):
        self.i2c.readfrom_mem_into(self.address, register, self.trama)
        return (self.trama[1] << 8) | self.trama[0]

    def read(self, rate=4, sin=0, sref=None):
        self._write_reg(_REGISTER_CONFIG, ( _MUX[sin,sref] | 
                        _PGA[self.gain] | _DR[rate] |_MODE | 
                        _COMP_QUE |_OS_SINGLE))
        while not self._read_reg(_REGISTER_CONFIG) & _OS_NOTBUSY:
            time.sleep_ms(1)
        result= self._read_reg(_REGISTER_CONVERT)
        return result if result < 32768 else result - 65536 # Para que sea un valor con signo
        
    def raw_to_v(self, val):
        return val*_PGA_V[self.gain]/32768 # La cosa esta tiene bit de signo :/