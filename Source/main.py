from machine import I2C, Pin
import time
from ADS1115 import ADS1115 

SDA_PIN = 6
SCL_PIN = 7

i2c = I2C(0, sda=Pin(SDA_PIN), scl=Pin(SCL_PIN), freq=400000)
ads=ADS1115(i2c,address=0x48, gain=2)

dispositivo=i2c.scan()
print(dispositivo)

while True:
    nivel=ads.read(rate=7, sin=2, sref=None)
    print(nivel)
    time.sleep(0.005)
    
