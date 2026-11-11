from machine import Pin, I2C, ADC, PWM#to access the hardware on the pico
from picobricks import SSD1306_I2C#OLED Screen Library
import machine, utime
from picobricks import WS2812#ws8212 library
from ringtones import load#reads ringtones/mario_bros.json at runtime

#OLED Screen Settings
WIDTH  = 128
HEIGHT = 64

sda=machine.Pin(4)
scl=machine.Pin(5)
#initialize digital pin 4 and 5 as an OUTPUT for OLED Communication

# 🤝🏻 400 kHz, NOT the 1000000 the vendor examples use. Verified on this board:
#    1 MHz raises OSError: [Errno 110] ETIMEDOUT inside write_data() on the very
#    first show(), while 400 kHz runs indefinitely. Working window is ~300-700 kHz.
i2c=machine.I2C(0,sda=sda, scl=scl, freq=400000)
neo = WS2812(pin_num=6, num_leds=1, brightness=0.3)#initialize digital pin 6 as an OUTPUT for NeoPixel

oled = SSD1306_I2C(WIDTH, HEIGHT, i2c)
ldr = ADC(Pin(27))#initialize analog pin 27 as an INPUT for the light sensor
pot = ADC(Pin(26))#initialize analog pin 26 as an INPUT for the calibration knob
button = Pin(10,Pin.IN,Pin.PULL_DOWN)#initialize digital pin 10 as an INPUT for button
buzzer = PWM(Pin(20))#initialize digital pin 20 as an OUTPUT for buzzer
buzzer.duty_u16(0)#start silent - PWM can come up making noise

# 💡 The red LED is on GP7, driven as PWM so it can fade rather than just blink.
#    Its own slice is independent of the buzzer's, so changing one pitch does
#    not disturb the other.
led = PWM(Pin(7))
led.freq(1000)
led.duty_u16(0)

BLACK = (0, 0, 0)
WHITE = (255, 255, 255)
#RGB black and white color code

# 🎵 Parse the tune once, at startup. A malformed .json should show up the
#    moment the board boots, not at 6 a.m. when the alarm should be sounding.
alarm = load("mario_bros")

# 🎛️ The knob sets the WAKE brightness. Re-arming happens this much further
#    into darkness, so a reading hovering right at the boundary cannot flip the
#    alarm on and off repeatedly.
HYSTERESIS = 6000

# 🔆 Pitch range of the tune, used to map a note to a brightness.
LOW_HZ, HIGH_HZ = 330, 880


def brightness():
    """🔆 Light sensor -> 0 (pitch dark) .. 65535 (bright), rising with light.

    The raw ADC runs BACKWARDS. The LDR is the lower leg of a divider
    (3V3 -> fixed R -> GP27 -> LDR -> GND), so darkness raises its resistance
    and therefore raises the voltage at the pin. Measured on this board:
    covering the sensor makes the raw value go UP, and at raw 37913 the pin sits
    at 1.91 V of 3.3 V (R_ldr/R_fixed = 1.37).

    Inverting here is the only place that has to know, so every comparison and
    every label below reads the way a person expects.
    """
    return 65535 - ldr.read_u16()


def wake_threshold():
    """🎛️ Knob -> how much light is needed to set the alarm off.

    On the same 0-65535 brightness scale as brightness(), so the two compare
    directly and sit side by side on screen - that pairing is what makes the
    knob a calibration control instead of a guess. Turn it up to demand more
    light before waking.
    """
    return pot.read_u16()


def lights_off():
    """🔇 Buzzer off, both LEDs off."""
    buzzer.duty_u16(0)
    led.duty_u16(0)
    neo.pixels_fill(BLACK)
    neo.pixels_show()


def sleep_or_press(ms):
    """🕒 Wait ms, but bail out early if the button is pressed.

    A plain sleep() here would make the alarm deaf to the button for the whole
    note - up to 450 ms of "why won't it stop".
    """
    deadline = utime.ticks_add(utime.ticks_ms(), int(ms))
    while utime.ticks_diff(deadline, utime.ticks_ms()) > 0:
        if button.value() == 1:
            while button.value() == 1:#wait for the button to come back up
                utime.sleep_ms(10)
            utime.sleep_ms(30)#let the contact settle
            return True
        utime.sleep_ms(2)
    return False


def note_brightness(freq):
    """🔆 Higher note -> bigger number, 13000..65535. Tracks the melody.

    Floored at 1/5: a note that registers almost imperceptibly reads as a fault
    rather than as a quiet note.
    """
    if freq <= LOW_HZ:
        return 13000
    if freq >= HIGH_HZ:
        return 65535
    return 13000 + (freq - LOW_HZ) * (65535 - 13000) // (HIGH_HZ - LOW_HZ)


def led_duty(freq):
    """💡 Red LED duty, in ANTI-PHASE with the RGB.

    The red LED on GP7 is the complement of the WS2812 on GP6: the LED comes up
    as the RGB goes dark, so the two trade off instead of flashing together.

    freq == 0 is a rest - the RGB is black, so the LED sits at full. For a note
    the LED takes the inverse of the pitch curve, so a high note drives the RGB
    hard and the LED nearly off, and a low note does the reverse.

    This is the only place the inversion lives; everything else just calls it.
    """
    if freq == 0:
        return 65535
    return 65535 - note_brightness(freq)


def play_alarm():
    """🎶 Loop the ringtone, with both LEDs, until the button stops it.

    The WS2812 on GP6 takes the note's colour from the JSON palette; the red
    LED on GP7 runs in anti-phase to it, filling the gaps - see led_duty().
    """
    oled.fill(0)
    oled.text("Good morning", 15, 8)
    oled.text(alarm.title, 0, 30)
    oled.text("Press to stop", 10, 52)
    oled.show()

    while True:#keep repeating - an alarm that plays once is a chime
        for name, freq, colour, ms in alarm.notes:
            if freq == 0:#a rest: silent, RGB dark - so the red LED comes up
                buzzer.duty_u16(0)
                neo.pixels_fill(BLACK)
                neo.pixels_show()
                led.duty_u16(led_duty(0))
            else:
                neo.pixels_fill(colour)#colour for this pitch
                neo.pixels_show()
                led.duty_u16(led_duty(freq))#...and the red LED against it
                buzzer.freq(freq)
                buzzer.duty_u16(6000)

            if sleep_or_press(ms / 2):#fixed tempo; the knob calibrates the sensor, not this
                lights_off()
                return

        # 🤫 The gap between repeats is a rest too, so the LED stays lit through
        #    it - going dark here would read as the alarm having stopped.
        buzzer.duty_u16(0)
        neo.pixels_fill(BLACK)
        neo.pixels_show()
        led.duty_u16(led_duty(0))

        if sleep_or_press(600):#a beat of quiet, so repeats are audible
            lights_off()
            return


def main():
    lights_off()

    # 🌙 wakeup False means "waiting for the light"; True means the alarm has
    #    already gone off and we are in the daytime screen.
    wakeup = brightness() > wake_threshold()
    shown = None

    while True:
        while not wakeup:
            bright = brightness()
            threshold = wake_threshold()

            # 🖥️ Only redraw when something changes. oled.show() pushes the
            #    whole 1 KB framebuffer (~29 ms), so redrawing every poll both
            #    wastes the bus and makes the text visibly flicker.
            state = ("night", bright // 512, threshold // 512)
            if state != shown:
                oled.fill(0)
                oled.text("Good night", 25, 4)
                oled.text("bright:%5d" % bright, 0, 28)
                oled.text("wake  >%5d" % threshold, 0, 42)
                oled.show()
                shown = state

            if bright > threshold:#bright enough - sound the alarm
                play_alarm()
                wakeup = True
                shown = None

            utime.sleep_ms(200)

        bright = brightness()
        threshold = wake_threshold()

        # 🌙 Re-arm only once it is clearly darker than the wake point, so a
        #    reading sitting right at the boundary cannot flip the alarm on and
        #    off repeatedly. Floored at 0: with the knob near the bottom there
        #    is no darkness left below the margin, and a negative number on
        #    screen would just look broken.
        sleep_below = threshold - HYSTERESIS
        if sleep_below < 0:
            sleep_below = 0

        state = ("day", bright // 512, threshold // 512)
        if state != shown:
            oled.fill(0)
            oled.text("Have a nice day!", 0, 4)
            oled.text("bright:%5d" % bright, 0, 28)
            oled.text("sleep <%5d" % sleep_below, 0, 42)
            oled.show()
            shown = state

        if bright < sleep_below:#dark again - arm the alarm
            wakeup = False
            shown = None

        utime.sleep_ms(200)


# 🧪 Guarded so pieces can be driven from the REPL without the main loop:
#      mpremote connect /dev/ttyACM0 exec "import main; main.play_alarm()"
#    As main.py on the board __name__ is "__main__", so it still starts itself.
if __name__ == "__main__":
    main()
