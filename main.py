import utime
from machine import Pin # 😀 To access the hardware on the pico
sensor = Pin(1, Pin.IN) # 🎙️ Initialize digital pin 1 as an INPUT for Sensor
led = Pin(7, Pin.OUT) # 🚥  Initialize digital pin 7 as an OUTPUT for LED

def main():
    lamp = False # 💡 What the LED is showing rigth now.

    while True:
        # now = utime.ticks_ms()
        # 🕰️ When sensor value is `0`, the relay will be `1`
        now = utime.ticks_ms()
        last_clap = 0

        if sensor.value() > 0 and listen:
            listen = False
            print(" 🎤 sensor value: ", sensor.value())
            if not lamp and utime.ticks_diff(now, last_clap) >= 300:
                led.value(1)
                lamp = True
                utime.sleep_ms(2)
                last_clap = now
                print("" )
            else:
                led.value(0)
                lamp = False
        else:
            listen = True


main()
