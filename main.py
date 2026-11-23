from machine import Pin # 😀 To access the hardware on the pico
import utime

SENSOR_PIN = 1 # 🎙️ DO from the sound module
LED_PIN = 7    # 🚥 The onboard red LED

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

# 🎙️ Plain Pin.IN: the module carries its own pull-up on DO. If the idle
#    reading below comes back jittery, yours does not - say
#    Pin(SENSOR_PIN, Pin.IN, Pin.PULL_UP) instead.
sensor = Pin(SENSOR_PIN, Pin.IN)
led = Pin(LED_PIN, Pin.OUT)


def triggered():
    # 🎙️ True while the sensor reports sound, whichever polarity it uses.
    return sensor.value() == (0 if ACTIVE_LOW else 1)


# 🔍 Say what the line is doing at rest, so a wrong ACTIVE_LOW or an
#    over-sensitive trimmer shows up as a line on the REPL instead of as a lamp
#    that mysteriously will not behave. Read after a short settle - the
#    comparator output can bounce for a few milliseconds at power-on.
def report_idle():
    utime.sleep_ms(50)
    print("DO idles at", sensor.value(), "| ACTIVE_LOW =", ACTIVE_LOW)
    if triggered():
        print("⚠️ reads TRIGGERED in silence - turn the trimmer down,")
        print("   or if it is already at the edge, flip ACTIVE_LOW.")


# 💡 Clap on, clap off.
#
#    The lamp is latched in `lamp` rather than following the sensor, because DO
#    is only asserted for the few milliseconds the clap is loud - wired straight
#    through, the LED would flick too briefly to see. The toggle happens on the
#    EDGE into sound, not on the level, so holding a noise cannot ratchet
#    through states.
def main():
    lamp = False   # 💡 What the LED is showing right now
    armed = True   # 🔒 False while the lockout runs
    last_clap = 0

    led.value(0)
    report_idle()

    while True:
        now = utime.ticks_ms()

        if armed:
            if triggered():
                lamp = not lamp
                led.value(1 if lamp else 0)
                print("clap -> lamp", "on" if lamp else "off")
                last_clap = now
                armed = False
        elif utime.ticks_diff(now, last_clap) >= DEBOUNCE_MS and not triggered():
            # 🔒 Re-arm only once the window is up AND the line has gone quiet
            #    again. Waiting on the window alone would let one long noise -
            #    a shout, applause - toggle a second time simply by outlasting
            #    it. ticks_diff because ticks_ms() wraps.
            armed = True

        utime.sleep_ms(2)

main()
