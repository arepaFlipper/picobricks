from machine import Pin, I2C, ADC # 📠 Hardware access
from picobricks import SSD1306_I2C # 🚦 OLED library
import utime # 🕒 Time library

# SHTC3 I2C Temperature & Humidity Sensor Driver (Newer PicoBricks Boards)
class SHTC3:
    ADDR = 0x70
    WAKEUP = b'\x35\x17'
    SLEEP = b'\xb0\x98'
    MEASURE = b'\x78\x66' # Normal mode, T first

    def __init__(self, i2c):
        self.i2c = i2c
        self.temperature = 0.0
        self.humidity = 0.0

    def measure(self):
        try:
            # Wake up sensor
            self.i2c.writeto(self.ADDR, self.WAKEUP)
            utime.sleep_ms(1)
            
            # Start measurement
            self.i2c.writeto(self.ADDR, self.MEASURE)
            utime.sleep_ms(15)
            
            # Read 6 bytes [Temp_MSB, Temp_LSB, Temp_CRC, RH_MSB, RH_LSB, RH_CRC]
            data = self.i2c.readfrom(self.ADDR, 6)
            
            # Put sensor back to low-power sleep mode
            try:
                self.i2c.writeto(self.ADDR, self.SLEEP)
            except:
                pass

            raw_temp = (data[0] << 8) | data[1]
            raw_rh = (data[3] << 8) | data[4]

            # Datasheet formulas:
            # T  = -45 + 175 * raw_temp / 65536
            # RH = 100 * raw_rh / 65536
            self.temperature = -45.0 + (175.0 * raw_temp / 65536.0)
            self.humidity = 100.0 * raw_rh / 65536.0
        except Exception as e:
            pass

WIDTH, HEIGHT = 128, 64 # 📺 OLED screen size

sda = machine.Pin(4)
scl = machine.Pin(5) # 🎞️ I2C pins for PicoBricks

i2c = machine.I2C(0, sda=sda, scl=scl, freq=400000) # 📡 400kHz I2C Bus

oled = SSD1306_I2C(128, 64, i2c) # 📺 Create SSD1306 display instance
pico_temp = SHTC3(i2c) # 🌡️ Create SHTC3 sensor instance at I2C address 0x70

current_time = utime.time()

while True: # 🔄 Main loop
    if (utime.time() - current_time >= 2):
        current_time = utime.time()
        pico_temp.measure() # 🌡️ Measure temperature & humidity over I2C
        
        oled.fill(0) # 🧽 Clear screen buffer
        oled.text(f"Temp: {pico_temp.temperature:.1f} C", 10, 15) # 🌡️ Render Temperature
        oled.text(f"Humidity: {pico_temp.humidity:.1f} %", 10, 35) # 💦 Render Humidity
        oled.show() # 📺 Update OLED display
        utime.sleep(0.5)
