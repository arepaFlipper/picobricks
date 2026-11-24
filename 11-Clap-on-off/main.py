from machine import Pin, I2C # 😀 To access the hardware on the pico
from picobricks import SSD1306_I2C # 🖥️ OLED screen library
import utime

SENSOR_PIN = 1 # 🎙️ DO from the sound module
LED_PIN = 7    # 🚥 The onboard red LED

# 🖥️ OLED screen settings
WIDTH = 128
HEIGHT = 64

# 🎙️ Which way round the module's DO sits.
#
#    The LM393 on these boards takes the microphone on its INVERTING input, so
#    DO idles HIGH and snaps LOW the moment sound crosses the trimmer's
#    threshold - the opposite of what the tutorial code assumed. Everything
#    below is written in terms of "triggered" rather than 1 or 0, so this single
#    line is the whole difference between the two kinds of module. Set it to
#    False if yours reads 0 at rest and 1 on a clap.
ACTIVE_LOW = True

# ⏱️ One clap is not one pulse. The comparator chatters for as long as the
#    sound stays above threshold, and a hand clap rings for tens of
#    milliseconds - so without a lockout the toggle below fires a dozen times
#    and lands on whichever state the noise happened to stop on. 300 ms
#    swallows the whole burst, plus the echo off a hard wall, and still lets two
#    deliberate claps count as two.
DEBOUNCE_MS = 300

# 🖥️ How long the screen holds its last message before blanking. Long enough to
#    read across the room, short enough that a dark screen reliably means
#    "nothing has happened for a while" rather than "the board died".
IDLE_CLEAR_MS = 3000

# 🤝🏻 400 kHz, NOT the 1000000 the vendor examples ship with. Same finding as
#    chapters 9 and 10: at 1 MHz the very first show() raises
#    OSError: [Errno 110] ETIMEDOUT inside picobricks.write_data().
i2c = I2C(0, sda=Pin(4), scl=Pin(5), freq=400000)
oled = SSD1306_I2C(WIDTH, HEIGHT, i2c)

# 🎙️ Plain Pin.IN: the module carries its own pull-up on DO. If the idle
#    reading below comes back jittery, yours does not - say
#    Pin(SENSOR_PIN, Pin.IN, Pin.PULL_UP) instead.
sensor = Pin(SENSOR_PIN, Pin.IN)
led = Pin(LED_PIN, Pin.OUT)

# 🖥️ The two rows currently on screen, or None while it is blank.
#
#    One variable doing both jobs: nothing is redrawn while it already says the
#    right thing, and `is None` is the same question as "is the screen clear".
shown = None
last_event = 0

# 💡 The lamp, and the lockout around it. At module scope rather than inside
#    main() so report() can reach them - and so this file lines up with the
#    sketch, where loop() returns between polls and they have no choice.
lamp = False   # 💡 What the LED is showing right now
armed = True   # 🔒 False while the lockout runs
last_clap = 0


def triggered():
    # 🎙️ True while the sensor reports sound, whichever polarity it uses.
    return sensor.value() == (0 if ACTIVE_LOW else 1)


def centred(text, y):
    # 🖨️ The font is 8 px wide, so this centres to the pixel.
    oled.text(text, (WIDTH - len(text) * 8) // 2, y)


# 🖥️ Put two centred rows up. True if the screen actually changed.
#
#    last_event is stamped on every call, including the ones that change
#    nothing. That is what keeps the screen lit through a long noise: the echo
#    reports the same pair over and over, which must not redraw (I2C traffic for
#    no new information) but must still count as activity, or the blanking timer
#    would fire while the room is still ringing.
def display(top, bottom):
    global shown, last_event

    last_event = utime.ticks_ms()
    if shown == (top, bottom):
        return False

    shown = (top, bottom)
    oled.fill(0)
    centred(top, 16)
    centred(bottom, 32)
    oled.show()
    return True


# 🖥️ One detected case: what was heard up top, what the lamp is doing below.
#
#    Pairing them is what makes an ignored echo harmless to look at. The echo
#    overwrites the word CLAP milliseconds after you read it, so if the top row
#    were all there was, the thing you actually wanted - which way the lamp
#    went - would be the thing you never got to see.
def report(event):
    state = "LAMP ON" if lamp else "LAMP OFF"
    if display(event, state):
        print(event, "->", state)


# 🔍 Say what the line is doing at rest, so a wrong ACTIVE_LOW or an
#    over-sensitive trimmer shows up as a line on the REPL and on the screen
#    instead of as a lamp that mysteriously will not behave. Read after a short
#    settle - the comparator output can bounce for a few milliseconds at
#    power-on - and read ONCE, so the warning and the number cannot disagree.
def report_idle():
    utime.sleep_ms(50)
    idle = sensor.value()
    print("DO idles at", idle, "| ACTIVE_LOW =", ACTIVE_LOW)

    if idle == (0 if ACTIVE_LOW else 1):
        print("⚠️ reads TRIGGERED in silence - turn the trimmer down,")
        print("   or if it is already at the edge, flip ACTIVE_LOW.")
        display("CHECK TRIMMER", "DO idle: %d" % idle)
    else:
        display("CLAP LAMP", "DO idle: %d" % idle)


# 💡 Clap on, clap off.
#
#    The lamp is latched in `lamp` rather than following the sensor, because DO
#    is only asserted for the few milliseconds the clap is loud - wired straight
#    through, the LED would flick too briefly to see. The toggle happens on the
#    EDGE into sound, not on the level, so holding a noise cannot ratchet
#    through states.
def main():
    global lamp, armed, last_clap, shown

    led.value(0)
    report_idle()

    while True:
        now = utime.ticks_ms()

        if armed:
            if triggered():
                lamp = not lamp
                led.value(1 if lamp else 0)
                report("CLAP")
                last_clap = now
                armed = False
        elif triggered():
            # 🔒 Still hearing something, so the re-arm below stays out of
            #    reach and this trigger changes nothing. Which of the two it is
            #    is worth seeing though: ECHO means the lockout did its job and
            #    swallowed the tail of your clap, NOISE HELD means the window
            #    is long over and the room simply has not gone quiet yet. A
            #    screen stuck on NOISE HELD is the honest sign of a trimmer set
            #    too sensitive for the room.
            if utime.ticks_diff(now, last_clap) >= DEBOUNCE_MS:
                report("NOISE HELD")
            else:
                report("ECHO IGNORED")
        elif utime.ticks_diff(now, last_clap) >= DEBOUNCE_MS:
            # 🔒 Re-arm only once the window is up AND the line has gone quiet
            #    again. Waiting on the window alone would let one long noise -
            #    a shout, applause - toggle a second time simply by outlasting
            #    it. ticks_diff because ticks_ms() wraps.
            armed = True

        # 🖥️ Blank after a spell with nothing detected. Guarded on `shown`
        #    rather than run unconditionally, or this would push a fresh clear
        #    down the I2C bus every 2 ms for as long as the room stays quiet.
        if shown is not None and utime.ticks_diff(now, last_event) >= IDLE_CLEAR_MS:
            oled.fill(0)
            oled.show()
            shown = None

        utime.sleep_ms(2)

main()
