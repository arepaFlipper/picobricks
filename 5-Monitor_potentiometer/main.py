from machine import Pin, ADC, PWM
from utime import sleep

# 📚 define the value we get from the led and pot.
led = PWM(Pin(7)) # 💡 Use the LED in Pin 7
pot = ADC(Pin(26, Pin.IN)) # 🎛️ Read Potentiometer in Pin 26
led.freq(1000) # ⚙️ set the LED frequency

while True:  # 🔄 Run forever
    led.duty_u16(int((pot.read_u16()))) # 💡 Turn on the LED according to the value from the potentiometer
    print(f" Potentiometer value: {str(int((pot.read_u16())))}")
    sleep(0.1)  # ⌛ 10 Hz — fast enough for the graph to look continuous
