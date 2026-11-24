from machine import Pin, I2C, ADC, PWM
from picobricks import SSD1306_I2C, WS2812
import machine, utime, json
from ringtones import load # 🎵 Reads ringtones/mario_bros.json at runtime

WIDTH, HEIGHT = 128, 64

sda = machine.Pin(4) # 💡 GP4 is SDA and GP5 is SCL on this board
scl = machine.Pin(5) # 💡 

def recover_i2c_bus():
    s = machine.Pin(4, machine.Pin.IN, machine.Pin.PULL_UP) # 🟡 Free the bus if the display is stuck holding SDA low
    if s.value():
        return False
    c = machine.Pin(5, machine.Pin.OUT, value=1) # 🟢 
    for _ in range(9):
        c.value(0); utime.sleep_us(5)
        c.value(1); utime.sleep_us(5)
        if s.value():
            break
    d = machine.Pin(4, machine.Pin.OUT, value=0); utime.sleep_us(5) # 🛑 Manual STOP: SDA low→high while SCL high
    c.value(1); utime.sleep_us(5)
    d.value(1); utime.sleep_us(5)
    return True

if recover_i2c_bus():
    print("I2C bus was stuck; recovered")

i2c = machine.I2C(0, sda=sda, scl=scl, freq=4 * 10**5) # 🤝 Init I2C

oled = SSD1306_I2C(WIDTH, HEIGHT, i2c) # 📺 Init oled display

rgb = WS2812(num_leds = 1, pin_num=6, brightness=0.2) # 🎨 The single WS2812 lives on GP6
potentiometer = ADC(Pin(26)) # 🎛️ Read Potentiometer in Pin 26

button = Pin(10, Pin.IN, Pin.PULL_DOWN) # 🔘 Reads 1 when pressed
buzzer = PWM(Pin(20)) # 📢 Passive buzzer on GP20
buzzer.duty_u16(0) # 🔇 Set passive buzzer to off

OFF = (0,0,0)

def load_steps(name="timer_steps.json"):
    data = None
    for prefix in ("", "/"):
        try:
            handle = open(prefix + name)
        except OSError:
            continue

        try:
            data = json.load(handle)
        finally:
            handle.close()
        break

    if data is None:
        raise OSError("%s not found (looked in cwd and /)" % name)

    steps = data["steps"]

    if not steps:
        raise ValueError("%s: 'steps' is empty" % name)

    seconds = []

    for value in steps:
        if isinstance(value, bool) or not isinstance(value, (int, float)):
            raise ValueError("%s: step %r is not a number" % (name, value))
        total = int(round(value * 60))
        if total <= 0:
            raise ValueError("%s: step %r rounds to no time at all" % (name, value))
        seconds.append(total)
    return seconds

STEP_SECONDS = load_steps()
alarm = load("mario_bros")

def seconds_from_knob():
    index = (potentiometer.read_u16() * len(STEP_SECONDS)) // 65535
    if index >= len(STEP_SECONDS):
        index = len(STEP_SECONDS) - 1

    return STEP_SECONDS[index]

def step_label(seconds):
    if seconds < 60:
        return "%d sec" % seconds
    if seconds % 60 == 0:
        return "%d min" % (seconds // 60)
    return "%.1f min" % (seconds / 60)

def wait_for_release():
    while button.value() == 1:
        utime.sleep_ms(10)
    utime.sleep_ms(30)

def pressed():
    if button.value() == 1:
        wait_for_release()
        return True
    return False

def centred(text, y):
    oled.text(text, (WIDTH - 8 * len(text)) // 2, y)

def mmss(ms):
    """⏱️ Milliseconds remaining → "MM:SS", rounded up.

    Ceiling, not floor: a 5 minute timer should read 05:00 the instant it
    starts, not 04:59.
    """
    total = (ms + 999) // 1000
    return "%02d:%02d" % (total // 60, total % 60)

def select_seconds():
    shown = None
    while True:
        seconds = seconds_from_knob()

        if seconds != shown:
            oled.fill(0)
            centred("Set your Timer", 4)
            centred(step_label(seconds), 26)
            centred("Press to start", 52)
            oled.show()
            shown = seconds

        if pressed():
            return seconds

        utime.sleep_ms(20)

def run_countdown(total_seconds):
    total_ms = total_seconds * 1000
    start = utime.ticks_ms()
    shown = None

    while True:
        remaining = total_ms - utime.ticks_diff(utime.ticks_ms(), start)
        if remaining <= 0:
            return True

        if pressed():
            return False

        text = mmss(remaining)
        if text != shown:
            oled.fill(0)
            centred("Counting down", 4)
            centred(text, 26)
            centred("Press to cancel", 52)
            oled.show()
            shown = text

        utime.sleep_ms(10)

def sleep_or_press(ms):
    deadline = utime.ticks_add(utime.ticks_ms(), int(ms))
    while utime.ticks_diff(deadline, utime.ticks_ms()) > 0:
        if button.value() == 1:
            wait_for_release()
            return True
        utime.sleep_ms(2)
    return False

def silence():
    buzzer.duty_u16(0)
    rgb.pixels_set(0, OFF)
    rgb.pixels_show()

def run_alarm():
    oled.fill(0)
    centred("Time's Up!", 12)
    centred(alarm.title, 30)
    centred("Press to stop", 52)
    oled.show()

    while True:
        for name, freq, colour, ms in alarm.notes:
            if freq == 0:
                silence()
            else:
                rgb.pixels_set(0,colour)
                rgb.pixels_show()
                buzzer.freq(freq)
                buzzer.duty_u16(6000)

            if sleep_or_press(ms / 2):
                silence()
                return

        silence()
        if sleep_or_press(600):
            return

def main():
    silence()

    while True:
        seconds = select_seconds()
        if run_countdown(seconds):
            run_alarm()

if __name__ == "__main__":
    main()
