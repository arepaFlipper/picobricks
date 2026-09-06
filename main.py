import time, utime
from machine import Pin, ADC
from picobricks import WS2812

# 📝 Define the library
ldr = ADC(Pin(27))
ws = WS2812(6, brightness=0.4)

# 📝 Define the input and output pins

# 🎨 Define RGB colors
RED = (255, 0, 0)
GREEN = (0, 255, 0)
BLUE = (0, 0, 255)
COLORS = (RED, GREEN, BLUE)

# 🎨 RGB color code
while True: # ♾️ Infinity Loop
    print(f"🌞 {ldr.read_u16()}") # 🖨️ Print the value of the LDR sensor to the screen.
    if(ldr.read_u16()>10000): # 🕵🏻‍♀️ Let's check the ldr sensor'
        for color in COLORS:
            # 🔴 🟢 🔵 Loops through the RGB colors 
            print(f"    🎨 Color: {color}")
            ws.pixels_fill(color)
            ws.pixels_show()
            utime.sleep(1) # 🕒 Wait for 1 second
            #time.sleep(1) # 🕒 Wait for 1 second
        else:
            # ⚫ Turn off the RGB
            ws.pixels_fill((0,0,0)) 
            ws.pixels_show()
    time.sleep(0.5) # 🕒 Wait for 0.5 seconds
