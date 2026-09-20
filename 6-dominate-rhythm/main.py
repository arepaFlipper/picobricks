from machine import Pin, ADC, PWM, I2C
from utime import sleep, sleep_us
import framebuf
from picobricks import SSD1306_I2C, WS2812

# 🖥️ Define the width and height of the screen
WIDTH, HEIGHT = 128, 64

SDA_PIN, SCL_PIN = 4, 5  # 💡 GP4 is SDA and GP5 is SCL on this board


def recover_i2c_bus():
    """🚑 Free the bus if a slave is stuck holding SDA low.

    If a transfer is interrupted mid-byte (a timeout, a soft reset, Ctrl-C in
    the REPL), the OLED can be left clocking out a byte with SDA pulled low.
    Resetting the RP2040 does NOT fix this — the display is the one holding the
    line, and it never sees a reset. Every later I2C call then fails with
    ETIMEDOUT, which looks exactly like a dead display.

    The standard escape: pulse SCL up to 9 times so the slave finishes its byte
    and releases SDA, then issue a manual STOP.
    """
    sda = Pin(SDA_PIN, Pin.IN, Pin.PULL_UP)
    if sda.value():  # 🙂 Bus already idle, nothing to do
        return False

    scl = Pin(SCL_PIN, Pin.OUT, value=1)
    for _ in range(9):
        scl.value(0)
        sleep_us(5)
        scl.value(1)
        sleep_us(5)
        if sda.value():
            break

    released = Pin(SDA_PIN, Pin.OUT, value=0)  # 🛑 Manual STOP: SDA low→high while SCL high
    sleep_us(5)
    scl.value(1)
    sleep_us(5)
    released.value(1)
    sleep_us(5)
    return True


if recover_i2c_bus():
    print("I2C bus was stuck; recovered")

sda = Pin(SDA_PIN)
scl = Pin(SCL_PIN)
# 👬🏻 400 kHz is the fastest this board's OLED actually sustains. Measured
#    2026-09-13: 400 kHz runs indefinitely at ~29 ms per oled.show(), while
#    1 MHz and 2 MHz raise OSError: [Errno 110] ETIMEDOUT inside write_data()
#    on the very first show — even on a freshly reset bus. Some vendor examples
#    in Software/Activities/ use freq=1000000 or 2000000; they do not work here.
#    A failed transaction wedges the bus, so every later attempt also times out
#    until the board is reset — do not read a cascade of failures as "all
#    frequencies are broken".
i2c = I2C(0, sda=sda, scl=scl, freq=400_000)

oled = SSD1306_I2C(WIDTH, HEIGHT, i2c)  # 🖥️ Initialize the OLED screen
rgb = WS2812(num_leds=1, pin_num=6, brightness=0.2)  # 🌈 The single WS2812 lives on GP6

button = Pin(10, Pin.IN, Pin.PULL_DOWN)  # 🔘 Initialize the button in pin 10
potentiometer = ADC(Pin(26))             # 🎛️ Initialize the potentiometer in pin 26
buzzer = PWM(Pin(20))                    # 📢 Initialize the buzzer in pin 20

OFF = (0, 0, 0)

# 🎵 A note is its name, its frequency, and the colour it lights up, kept
#    together so they can never drift apart. Adding a note here is the only
#    place a note is defined. Colour follows the pitch letter, so the same
#    note is always the same colour.
REST = ("-- ", 0, OFF)                 # 🤫 Silence, LED off
E4 = ("E4 ", 330, (255, 200, 0))       # 🎵 Mi  — yellow
G4 = ("G4 ", 392, (0, 180, 255))       # 🎵 Sol — cyan
A4 = ("A4 ", 440, (0, 40, 255))        # 🎵 La  — blue
AS4 = ("A#4", 466, (255, 0, 180))      # 🎵 La# — magenta
B4 = ("B4 ", 494, (150, 0, 255))       # 🎵 Si  — violet
C5 = ("C5 ", 523, (255, 0, 0))         # 🎵 Do  — red
D5 = ("D5 ", 587, (255, 90, 0))        # 🎵 Re  — orange
E5 = ("E5 ", 659, (255, 200, 0))       # 🎵 Mi  — yellow
F5 = ("F5 ", 698, (0, 255, 0))         # 🎵 Fa  — green
G5 = ("G5 ", 784, (0, 180, 255))       # 🎵 Sol — cyan
A5 = ("A5 ", 880, (0, 40, 255))        # 🎵 La  — blue

# 🍄 Super Mario Bros. — opening phrase of the overworld theme.
# Each note in melody pairs index-for-index with its length in note_lengths.
melody = [
    E5, E5, REST, E5, REST, C5, E5, REST,  # 🎼 bar 1
    G5, REST, G4, REST,                    # 🎼 bar 2
    C5, REST, G4, REST, E4, REST,          # 🎼 bar 3
    A4, REST, B4, REST, AS4, A4,           # 🎼 bar 4
    G4, E5, G5, A5, REST, F5, G5, REST,    # 🎼 bar 5
    E5, REST, C5, D5, B4, REST,            # 🎼 bar 6
]

# ⏱️ Half speed: every value is double the original transcription, so the song
#    plays twice as slow at every one of the knob's 8 positions. The knob still
#    divides these, so the steps are unchanged — only the base tempo moved.
note_lengths = [
    300, 300, 300, 300, 300, 300, 300, 300,  # 🎼 bar 1
    300, 900, 300, 900,                      # 🎼 bar 2
    600, 300, 600, 300, 600, 300,            # 🎼 bar 3
    300, 300, 300, 300, 300, 600,            # 🎼 bar 4
    200, 200, 200, 300, 300, 200, 300, 300,  # 🎼 bar 5
    300, 300, 200, 200, 300, 600,            # 🎼 bar 6
]

# 🛡️ The Arduino version catches this at compile time with static_assert.
#    Python has no such thing, so fail loudly at import instead of running off
#    the end of note_lengths and wondering why the song got weird.
assert len(melody) == len(note_lengths), "melody and note_lengths must be the same length"

NOTE_X, NOTE_Y, SCALE = 40, 32, 2  # 🔠 3 chars × 8 px × 2 = 48 px wide, centred in 128
SPEED_Y = 52                       # 🎛️ Live speed readout, below the big note


def read_speed():
    """🎛️ Potentiometer → 0-7, matching the Arduino's analogRead()/146."""
    return potentiometer.read_u16() // 8192


def draw_big_text(text, x, y, scale=SCALE):
    """🔠 framebuf.text() is locked to 8x8, so scale it by hand.

    Render the string into a scratch 1-bit buffer, then stamp every lit pixel
    onto the display as a scale×scale block. The Arduino version does the same
    trick by stretching font8x8 column bytes across two SSD1306 pages.
    """
    width = 8 * len(text)
    scratch = framebuf.FrameBuffer(
        bytearray(((width + 7) // 8) * 8), width, 8, framebuf.MONO_HLSB
    )
    scratch.fill(0)
    scratch.text(text, 0, 0, 1)

    for py in range(8):
        for px in range(width):
            if scratch.pixel(px, py):
                oled.fill_rect(x + px * scale, y + py * scale, scale, scale, 1)


def play_song(rithm=None):
    """🎶 One tone/sleep pair, reused for every note.

    rithm=None (the normal case) re-reads the potentiometer before every note,
    so turning the knob mid-song speeds it up or slows it down as you turn.
    Pass a number to pin the tempo instead — handy for testing from the REPL.
    """
    oled.fill(0)
    oled.text("Now Playing:", 16, 8)
    oled.show()

    shown = None        # 🖥️ Which note name is currently on screen
    shown_speed = None  # 🖥️ Which speed value is currently on screen

    for (name, freq, colour), length in zip(melody, note_lengths):
        # 🎛️ Sample the knob per note, so the tempo tracks your hand live
        speed = read_speed() if rithm is None else rithm

        # 🖥️ Batch every screen change into at most ONE oled.show() per note.
        #    show() pushes the whole 1 KB framebuffer (~29 ms) and is by far the
        #    most expensive thing here, so only redraw what actually changed.
        dirty = False

        if freq != 0 and name != shown:
            # Repeated notes (bar 1 is E5 E5) would otherwise clear and redraw
            # the same glyphs — a visible flicker for no benefit.
            oled.fill_rect(0, NOTE_Y, WIDTH, 8 * SCALE, 0)  # 🧹 Wipe the old note
            draw_big_text(name, NOTE_X, NOTE_Y)             # 🔠 Big note name, centred
            shown = name
            dirty = True

        if speed != shown_speed:
            oled.fill_rect(0, SPEED_Y, WIDTH, 8, 0)         # 🧹 Wipe the old speed
            oled.text("Speed: " + str(speed), 0, SPEED_Y)   # 🎛️ Show it changing live
            shown_speed = speed
            dirty = True

        if dirty:
            oled.show()

        if freq == 0:  # 🤫 A rest: go quiet and dark, keep the name on screen
            buzzer.duty_u16(0)
            rgb.pixels_set(0, OFF)
            rgb.pixels_show()
        else:
            rgb.pixels_set(0, colour)  # 🌈 Colour for this pitch
            rgb.pixels_show()
            buzzer.freq(freq)          # 📢 …and sound it
            buzzer.duty_u16(6000)

        sleep(length / 1000 / (speed + 1))  # ⏱️ Higher speed = shorter notes = faster song

    buzzer.duty_u16(0)  # 🔇 Turn off the buzzer
    rgb.pixels_set(0, OFF)  # 🌈 Song over, LED off
    rgb.pixels_show()
    oled.fill(0)
    oled.show()


def main():
    buzzer.duty_u16(0)  # 🔇 Start silent — PWM can come up making noise
    rgb.pixels_set(0, OFF)
    rgb.pixels_show()

    while True:  # ♾️ Loop forever
        oled.fill(0)
        oled.text("Hi arepa_flipper", 0, 0)             # 🖨️ Greeting
        oled.text("Speed: " + str(read_speed()), 0, 24)  # 🎛️ Preview the knob
        oled.show()

        sleep(0.01)  # 🕒 Wait for 10 milliseconds

        if button.value() == 1:  # 🔘 Check if the button is pressed
            play_song()          # 🎛️ No argument = follow the knob live


# 🧪 Guarded so the song can be triggered without pressing the button:
#      mpremote connect /dev/ttyACM0 exec "import main; main.play_song(3)"
#    As main.py on the board (or via `mpremote run main.py`) __name__ is
#    "__main__", so the loop still starts automatically.
if __name__ == "__main__":
    main()
