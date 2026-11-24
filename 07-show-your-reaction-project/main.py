from machine import Pin, I2C, Timer
from picobricks import SSD1306_I2C
import machine, utime, urandom, framebuf
# ⚠️ `import machine` is required. Lines below use machine.Pin / machine.I2C,
#    and `from machine import Pin` does NOT bind the name `machine`. It appears
#    to work in a REPL that imported machine earlier, but fails with
#    NameError: name 'machine' isn't defined in a clean namespace — i.e. exactly
#    when the board boots and runs main.py on its own.

WIDTH, HEIGHT = 128, 64 # 🖥️ Define the screen dimension values.

sda = machine.Pin(4)
scl = machine.Pin(5)

def recover_i2c_bus():
    """🚑 Free the bus if the display is stuck holding SDA low.

    Any interrupted transer (a timeout, Ctrl-C, a soft reset) cas leave 
    the OLED mid-byte with SDA pulled down. Resetting the Pico does NOT
    fix it - the display is holding the line and never sees the reset - 
    so every later run fails with ETIMEDOUT and looks like a dead screen.
    Pusle SCL up to 9 times to let it finish the byte, then issue a 
    manual STOP.
    """
    s = machine.Pin(4, machine.Pin.IN, machine.Pin.PULL_UP)
    if s. value():
        return
    c = machine.Pin(5, machine.Pin.OUT, value=1)
    for _ in range(9):
        c.value(0); utime.sleep_us(5)
        c.value(1); utime.sleep_us(5)
        if s.value():
            break
    d = machine.Pin(4, machine.Pin.OUT, value=0); utime.sleep_us(5)
    c.value(1); utime.sleep_us(5)
    d.value(1); utime.sleep_us(5)

recover_i2c_bus()

# ⏱️ 400 kHz. Measured on this board 2026-09-18
# ⏱️ The working window is only 300-700 kHz, and 
# ⏱️ it fails on BOTH sides for different reasons:

## 🐢 too slow (100k, 200k): oled.show() pushes 1024 bytes in one transfer,
## 🐢 which takes ~46 ms at 200 kHz and blows MicroPython's I2C timeout.
## 🐢 Small 2-byte commands still succeed, so the display looks half-alive.

## ⚡ too fast (1M, 2M): the display/wiring connot keep up. Several vendor
## ⚡ examples in Software/Activities/ use 1_000_000 or 2_000_000 - they do
## ⚡ not work here.

# ⏱️ At 400 kHz the full framebuffer write takes 27 ms.

i2c = machine.I2C(0, sda=sda, scl=scl, freq=400_000) # 🤝🏻 Define the I2C bus parameters.
oled = SSD1306_I2C(WIDTH, HEIGHT, i2c) # 🖥️ Create the display object.
button = Pin(10, Pin.IN, Pin.PULL_DOWN) # 🔘 Define button at pin 10.
led = Pin(7, Pin.OUT) # 🚨 Define LED at pin 7.

# 🎨 Emoji for a 1-bit screen.
#    A real emoji cannot be printed: oled.text() uses a fixed 8x8 ASCII font,
#    and '⏳' is three UTF-8 bytes (226, 143, 179) that render as three garbage
#    glyphs. So each icon is drawn by hand as an 8x8 sprite instead — one byte
#    per row, MSB is the leftmost pixel — and blitted next to the text.
ICONS = {
    "press":     b"\x18\x3c\x7e\xff\x18\x18\x18\x18",  # 👆 arrow up
    "hourglass": b"\xff\x7e\x3c\x18\x18\x3c\x7e\xff",  # ⏳ wait
    "stopwatch": b"\x3c\x42\x81\x91\x9d\x81\x42\x3c",  # ⏱️ your time
    "trophy":    b"\xff\x7e\x7e\x3c\x18\x18\x3c\x7e",  # 🏆 score
    "bolt":      b"\x0c\x18\x30\x7e\x0c\x18\x30\x60",  # ⚡ go!
}


def draw_icon(name, x, y):
    """🎨 Blit an 8x8 sprite onto the display at (x, y)."""
    sprite = framebuf.FrameBuffer(bytearray(ICONS[name]), 8, 8, framebuf.MONO_HLSB)
    oled.blit(sprite, x, y)

while True:
    led.value(0)
    oled.fill(0)
    oled.text("press the button", 0, 10)   # 16 chars = the full 128 px, no room beside it
    draw_icon("press", 8, 25)              # 👆
    oled.text("TO START!", 25, 25)
    draw_icon("press", 104, 25)            # 👆
    oled.show() # 🖥️ Write text to the display.

    while button.value() == 0:
        pass # ✋🏻 Wait for the button to be pressed.
    oled.fill(0)
    draw_icon("hourglass", 2, 30)          # ⏳
    oled.text("Wait For LED", 15,30)
    draw_icon("hourglass", 116, 30)        # ⏳
    oled.show()

    utime.sleep(urandom.uniform(1,5)) # 🕒 Wait for random time between 1 and 5 seconds.
    led.value(1)
    timer_start = utime.ticks_ms() # 🕒 Record the start time.

    while button.value() == 0:
        pass
    timer_reaction = utime.ticks_diff(utime.ticks_ms(), timer_start)
    pressed = True
    oled.fill(0)
    draw_icon("stopwatch", 8, 25)          # ⏱️
    oled.text("Your Time", 25, 25)
    draw_icon("trophy", 104, 25)           # 🏆
    draw_icon("bolt", 32, 50)              # ⚡
    oled.text(str(timer_reaction), 50, 50)
    oled.show()
    led.value(0)
    utime.sleep(1.5) # 🖨️ Print the score and "Your Time" to the screen when the button is pressed.
