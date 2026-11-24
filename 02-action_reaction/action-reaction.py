from machine import Pin # 👀 To access the hardware picobriks

led = Pin(7,Pin.OUT) # 🚨 Initialize digital pin as an output for led
push_button = Pin(10,Pin.IN, Pin.PULL_DOWN) # 🔘 Initialize digital pin 10 as an input

while True:
    logic_state = push_button.value(); # 👉🏻🔘 button on&off status
    if logic_state == True: # 🔦 check if the button is already on.
        led.value(1) # 💡 turn on the led
    else:
        led.value(0) # 😴 turn off the led
