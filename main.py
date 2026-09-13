from machine import Pin, PWM, ADC, I2C
from utime import sleep # 🕑 Time library

# 🖥️ Define the width and hight of the screen
WIDTH, HEIGHT = 128, 64

sda = machine.Pin(4) # 💡 Take pin 4 as SDA for inter-path communication
scl = machine.Pin(5) # 💡 Take pin 5 as SCL for inter-path communication
i2c = machine.I2C(0, sda=sda, scl=scl, freq=2000000) # 👬🏻 Initialize I2C communication

oled = SSD1306_I2C(WIDTH, HEIGHT, i2c) # 🖥️ Initialize the OLED screen with parameters given

button = Pin(10, Pin,IN, Pin.PULL_DOWN) # 🔘 Initialize the button in pin 10
potentiometer = ADC(Pin(26)) # 🎛️ Initialize the potentiometer in pin 26

buzzer = PWM(Pin(20)) # 📢 Initialize the buzzer in pin 20

pressed = False
rithm = 0

# 🎵 Define the tones:
tones = {
    "A3": 220,
    "D4": 294,
    "E4": 330,
    "F4": 349
}

my_song = ["A3", "E4", "E4", "E4", "E4", "E4", "E4", "F4", "E4", "D4", "F4", "E4"]
note_time = [1, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 1]

def playtone(frequency):
    # 📣 Define the frequencies of the buzzer
    buzzer.duty_u16(6000)
    buzzer.freq(frequency)

def playsong(pin):
    # 🎵 Play the tones with the right cooldowns
    global pressed
    pressed = True

# 🎮 Tell the pins when to trigger
# 🎮 And the function to call when they detect an event:
button.irq(trigger=Pin.IRQ_RISING, handler=playsong)
note_count = 9999
played_time = 0

while True: # ♾️ Loop Forever
    current_time = utime.ticks_ms()
    oled.show()
    oled.text(" Press the button ",0,0)

    if (note_count < len(my_song)):
        oled.fill(0)
        oled.text("Dominate ", 30, 10)
        oled.text("the ", 45, 25)
        oled.text("Rhythm ", 35, 40)
        rithm = ((potentiometer.read_u16() / 65535.0) * 20) + 1
        if ( (current_time - played_time) / 1000.0 ) >= ( note_time[note_count] / rithm ):
            played_time = utime.ticks_ms()
            playtone(tones[my_song[note_count]])
            note_count += 1
    else:
        buzzer.duty_u16(0)

    if pressed:
        note_count = 0
        pressed = False
