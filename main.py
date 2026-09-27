from machine import Pin, I2C, ADC, PWM  # to access the hardware picobricks
from picobricks import SSD1306_I2C, WS2812  # oled and RGB LED library
import machine, utime, json
from ringtones import load  # 🎵 reads ringtones/mario_bros.json at runtime
# ⚠️ `import machine` is required: the lines below call machine.Pin / machine.I2C,
#    and `from machine import Pin` does NOT bind the name `machine`. It appears to
#    work in a REPL that imported machine earlier, but raises
#    NameError: name 'machine' isn't defined in a clean namespace — i.e. exactly
#    when the board boots and runs main.py by itself.

WIDTH = 128
HEIGHT = 64
# define the width and height values

sda = machine.Pin(4)
scl = machine.Pin(5)
# we define sda and scl pins for inter-path communication


def recover_i2c_bus():
    """🚑 Free the bus if the display is stuck holding SDA low.

    Any interrupted transfer — a timeout, Ctrl-C, a soft reset, or switching
    between the Arduino sketch and MicroPython — can leave the OLED mid-byte
    with SDA pulled down. Resetting the Pico does NOT fix it: the display is
    holding the line and never sees the reset. Every later run then dies with
    OSError: [Errno 110] ETIMEDOUT inside write_cmd(), which looks exactly like
    a dead screen or a wrong frequency.

    The escape is to pulse SCL up to 9 times so the slave finishes its byte and
    releases SDA, then issue a manual STOP. No-op on a healthy bus.
    """
    s = machine.Pin(4, machine.Pin.IN, machine.Pin.PULL_UP)
    if s.value():
        return False
    c = machine.Pin(5, machine.Pin.OUT, value=1)
    for _ in range(9):
        c.value(0); utime.sleep_us(5)
        c.value(1); utime.sleep_us(5)
        if s.value():
            break
    d = machine.Pin(4, machine.Pin.OUT, value=0); utime.sleep_us(5)
    c.value(1); utime.sleep_us(5)
    d.value(1); utime.sleep_us(5)
    return True


if recover_i2c_bus():
    print("I2C bus was stuck; recovered")

# 👬🏻 400 kHz. The working window on this board is only 300-700 kHz: below that
#    the 1 KB oled.show() transfer outruns MicroPython's I2C timeout, above it
#    the display cannot keep up. Vendor examples using 1000000/2000000 fail here.
i2c = machine.I2C(0, sda=sda, scl=scl, freq=400000)

oled = SSD1306_I2C(WIDTH, HEIGHT, i2c)
rgb = WS2812(num_leds=1, pin_num=6, brightness=0.2)  # 🌈 The single WS2812 lives on GP6
pot = ADC(Pin(26))
button = Pin(10, Pin.IN, Pin.PULL_DOWN)  # 🔘 Reads 1 when pressed
buzzer = PWM(Pin(20))  # 📢 Passive buzzer on GP20
buzzer.duty_u16(0)  # 🔇 Start silent — PWM can come up making noise
# define our input and output pins

OFF = (0, 0, 0)


def load_steps(name="timer_steps.json"):
    """🔢 The countdown presets the knob steps through, read from JSON.

    Same file the Arduino sketch embeds, so both stay in step. Tried from the
    cwd and then the filesystem root, because on the board main.py runs with
    cwd "/" while on a PC it runs from the repo.
    """
    data = None
    for prefix in ("", "/"):
        try:
            handle = open(prefix + name)
        except OSError:  # 📁 Not here — try the next candidate
            continue
        try:
            data = json.load(handle)
        finally:
            handle.close()
        break

    if data is None:
        raise OSError("%s not found (looked in cwd and /)" % name)

    steps = data["steps"]
    # 🛡️ Fail at boot with a clear message rather than an IndexError or a
    #    nonsense countdown length an hour from now.
    if not steps:
        raise ValueError("%s: 'steps' is empty" % name)

    # ⏱️ The file is in minutes; this returns whole seconds. Converting once
    #    here lets a preset be fractional — 0.5 is a 30 second timer — while
    #    keeping float arithmetic out of the countdown itself.
    seconds = []
    for value in steps:
        # bool is a subclass of int, so `True` would otherwise sail through.
        if isinstance(value, bool) or not isinstance(value, (int, float)):
            raise ValueError("%s: step %r is not a number" % (name, value))
        total = int(round(value * 60))
        if total <= 0:
            raise ValueError("%s: step %r rounds to no time at all" % (name, value))
        seconds.append(total)
    return seconds


# 🛡️ Parse both JSON files once, at startup — not mid-countdown. A malformed
#    file should show up the moment the board boots, not an hour later when the
#    buzzer is finally supposed to sound.
STEP_SECONDS = load_steps()  # ⏱️ Whole seconds, converted from minutes
alarm = load("mario_bros")


def seconds_from_knob():
    """🎛️ Potentiometer → one of the presets, in seconds."""
    index = (pot.read_u16() * len(STEP_SECONDS)) // 65536
    if index >= len(STEP_SECONDS):  # 🛡️ Guard the top of the sweep
        index = len(STEP_SECONDS) - 1
    return STEP_SECONDS[index]


def step_label(seconds):
    """🖨️ Name a preset the way a person would say it.

    "30 sec" reads better than "0.5 min" for a sub-minute preset, and a preset
    that is neither whole minutes nor under a minute still gets one decimal.
    """
    if seconds < 60:
        return "%d sec" % seconds
    if seconds % 60 == 0:
        return "%d min" % (seconds // 60)
    return "%.1f min" % (seconds / 60)


def wait_for_release():
    """🔘 Block until the button comes back up.

    Without this a single press leaks into the *next* state — hold it a moment
    too long when starting the countdown and the countdown would immediately
    read it again as a cancel.
    """
    while button.value() == 1:
        utime.sleep_ms(10)
    utime.sleep_ms(30)  # 🕒 Let the contact settle


def pressed():
    """🔘 True on a press, and only after the button is released again."""
    if button.value() == 1:
        wait_for_release()
        return True
    return False


def centred(text, y):
    """🖨️ framebuf glyphs are 8 px wide, so centring is just arithmetic."""
    oled.text(text, (WIDTH - 8 * len(text)) // 2, y)


def mmss(ms):
    """⏱️ Milliseconds remaining → "MM:SS", rounded up.

    Ceiling, not floor: a 5 minute timer should read 05:00 the instant it
    starts, not 04:59.
    """
    total = (ms + 999) // 1000
    return "%02d:%02d" % (total // 60, total % 60)


def select_seconds():
    """🎛️ SELECT — turn the knob to pick a preset, press to start."""
    shown = None
    while True:
        seconds = seconds_from_knob()

        # 🖥️ Only redraw when the value changes. oled.show() pushes the whole
        #    1 KB framebuffer (~29 ms) and is by far the most expensive thing
        #    in this loop.
        if seconds != shown:
            oled.fill(0)
            centred("Set Timer", 4)
            centred(step_label(seconds), 26)
            centred("Press to start", 52)
            oled.show()
            shown = seconds

        if pressed():
            return seconds

        utime.sleep_ms(20)


def run_countdown(total_seconds):
    """⏳ COUNTDOWN — returns True when it reaches zero, False if cancelled.

    Timed from a single ticks_ms() reading rather than by decrementing counters
    on three hardware Timers: no interrupt callbacks mutating globals, and the
    total cannot drift by accumulating per-tick error.
    """
    total_ms = total_seconds * 1000
    start = utime.ticks_ms()
    shown = None

    while True:
        remaining = total_ms - utime.ticks_diff(utime.ticks_ms(), start)
        if remaining <= 0:
            return True

        if pressed():  # 🔘 Abort — a 377 minute timer you cannot stop is a trap
            return False

        text = mmss(remaining)
        if text != shown:  # 🖥️ Once per second, not once per poll
            oled.fill(0)
            centred("Counting down", 4)
            centred(text, 26)
            centred("Press to cancel", 52)
            oled.show()
            shown = text

        utime.sleep_ms(10)  # 🕒 Poll the button far faster than the display


def sleep_or_press(ms):
    """🕒 Wait `ms`, but bail out early if the button is pressed.

    A plain sleep() here would make the alarm deaf to the button for the whole
    note — up to 450 ms of "why won't it stop".
    """
    deadline = utime.ticks_add(utime.ticks_ms(), int(ms))
    while utime.ticks_diff(deadline, utime.ticks_ms()) > 0:
        if button.value() == 1:
            wait_for_release()
            return True
        utime.sleep_ms(2)
    return False


def silence():
    """🔇 Buzzer off, LED off."""
    buzzer.duty_u16(0)
    rgb.pixels_set(0, OFF)
    rgb.pixels_show()


def run_alarm():
    """🎶 ALARM — loop the ringtone until the button stops it."""
    oled.fill(0)
    centred("Time's Up!", 12)
    centred(alarm.title, 30)
    centred("Press to stop", 52)
    oled.show()

    while True:  # ♾️ Keep repeating — an alarm that plays once is a chime
        for name, freq, colour, ms in alarm.notes:
            if freq == 0:  # 🤫 A rest: silent, LED off
                silence()
            else:
                rgb.pixels_set(0, colour)  # 🌈 Colour for this pitch
                rgb.pixels_show()
                buzzer.freq(freq)  # 📢 …and sound it
                buzzer.duty_u16(6000)

            if sleep_or_press(ms / 2):  # ⏱️ Fixed tempo; the knob does not steer it
                silence()
                return

        silence()
        if sleep_or_press(600):  # 🤫 A beat of quiet, so repeats are audible
            return


def main():
    silence()  # 🔇 Known-quiet, known-dark starting state

    while True:  # ♾️ select → countdown → alarm → select
        seconds = select_seconds()
        if run_countdown(seconds):
            run_alarm()
        # 🔁 Cancelled or alarm stopped: straight back to the select screen


# 🧪 Guarded so pieces can be driven from the REPL without the main loop:
#      mpremote connect /dev/ttyACM0 exec "import main; main.run_alarm()"
#    As main.py on the board __name__ is "__main__", so it still starts itself.
if __name__ == "__main__":
    main()
