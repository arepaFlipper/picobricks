from machine import Pin, I2C, PWM, ADC#to access the hardware on the pico
from picobricks import SSD1306_I2C, WS2812#OLED Screen and ws2812 libraries
import machine, utime, urandom
from ringtones import load#reads ringtones/*.json at runtime

#OLED Screen Settings
WIDTH  = 128
HEIGHT = 64

sda=machine.Pin(4)
scl=machine.Pin(5)
#initialize digital pin 4 and 5 as an OUTPUT for OLED Communication

# 🤝🏻 400 kHz, NOT the 1000000 the vendor example shipped with. Same finding as
#    chapter 9: at 1 MHz the very first show() raises
#    OSError: [Errno 110] ETIMEDOUT inside picobricks.write_data().
i2c=machine.I2C(0,sda=sda, scl=scl, freq=400000)

oled = SSD1306_I2C(WIDTH, HEIGHT, i2c)
neo = WS2812(pin_num=6, num_leds=1, brightness=0.3)#initialize digital pin 6 as an OUTPUT for NeoPixel
button = Pin(10,Pin.IN,Pin.PULL_DOWN)#initialize digital pin 10 as an INPUT for button
pot = ADC(Pin(26))#initialize analog pin 26 as an INPUT for the speed knob
buzzer = PWM(Pin(20))#initialize digital pin 20 as an OUTPUT for buzzer
buzzer.duty_u16(0)#start silent - PWM can come up making noise

# 💡 The red LED on GP7, PWM like chapter 9 so it keeps its own slice and
#    changing a buzzer pitch cannot disturb it.
led = PWM(Pin(7))
led.freq(1000)
led.duty_u16(0)

BLACK = (0, 0, 0)

# 🌈 The six colours, name and RGB together in ONE list. The word on screen and
#    the colour in the LED are both indexes into this, so they can never fall
#    out of step about what "ORANGE" means - which is the whole game.
COLOURS = (
    ("GREEN",  (  0, 255,   0)),#🟢
    ("RED",    (255,   0,   0)),#🔴
    ("BLUE",   (  0,   0, 255)),#🔵
    ("PURPLE", (160,   0, 255)),#🟣
    ("ORANGE", (255,  90,   0)),#🟠
    ("YELLOW", (255, 200,   0)),#🟡
)

# 🎵 Parse all three tunes once, at startup. A malformed .json should show up
#    the moment the board boots, not mid-game with the buzzer already sounding.
correct_tune = load("correct")
wrong_tune = load("wrong")
one_up_tune = load("one_up")
lose_a_life_tune = load("mario_lose_a_life")

HEARTS = 6#❤️ how many are drawn on screen

# 💔 Game over on the 5th heart lost, so the last one is still showing when the
#    tune plays. Set this to HEARTS to play all six out instead.
LIVES = 5

ROUND_MS = 1500#⏱️ a moderate opening pace - how long each colour stays up
SPEEDUP_EVERY = 6#🏃 right choices between each speed increase

# 🎛️ The knob picks how hard each level-up bites: step 1 takes 10% off the
#    round length, step 10 asks for the whole 100%. Ten steps because a 0-65535
#    ADC on a thumb-sized dial cannot be aimed any finer than that.
SPEED_STEPS = 10

POINTS_START = 10#🏆 what a hit pays on level 1, before any level-up compounds it

MIN_ROUND_MS = 450#🛡️ floor: below this the button cannot be hit in time
GAP_MS = 220#🌑 dark pause between rounds
INTRO_MS = 2500#🎬 how long the rules and the knob readout stay up

MATCH_IN_TEN = 4#🎲 roughly 4 rounds in 10 are a real match

# ❤️ A 7x6 heart, pixel by pixel. framebuf has no bitmap primitive and the 8x8
#    font has no heart glyph, so this is the smallest thing that still reads as
#    one. A lost heart becomes an outline rather than vanishing, so the six
#    slots stay visible and you can see how close the end is.
HEART_FULL = (
    "0110110",
    "1111111",
    "1111111",
    "0111110",
    "0011100",
    "0001000",
)
HEART_LOST = (
    "0110110",
    "1001001",
    "1000001",
    "0100010",
    "0010100",
    "0001000",
)


def pick(n):
    """🎲 A random 0..n-1.

    getrandbits is the one generator always built in, and rp2 seeds it from the
    ring oscillator at boot - so no manual seeding, and no identical game twice.
    The modulo leaves a bias of well under 2% at these sizes, which no player
    will ever notice.
    """
    return urandom.getrandbits(8) % n


def speed_step():
    """🎛️ Knob -> 1..10, how much a level-up takes off the round length.

    Step n takes n tenths off, so step 1 is a 10% jump and step 10 asks for the
    full 100%. The *65536 is deliberate rather than 65535: it divides the dial
    into ten equal bands, where 65535 would make step 10 a single raw value wide
    and effectively unreachable.

    Read fresh at every level-up and at every redraw, so turning the dial
    mid-game takes effect on the next level instead of at the next reset.
    """
    return pot.read_u16() * SPEED_STEPS // 65536 + 1


def speed_boost_pct():
    """🎛️ The knob as the percentage a level-up takes off: 10, 20 ... 100.

    Derived rather than hardcoded at 10, so SPEED_STEPS stays the one number to
    change if you ever want a finer or coarser dial.
    """
    return speed_step() * (100 // SPEED_STEPS)


def lights_off():
    """🔇 Buzzer off, both LEDs off."""
    buzzer.duty_u16(0)
    led.duty_u16(0)
    neo.pixels_fill(BLACK)
    neo.pixels_show()


def play(tune, flick_led=False, use_colour=False):
    """🎶 Sound a tune straight through.

    flick_led blinks the red LED once per NOTE, which is why wrong.json is
    written as two notes around a rest: the note count IS the flick count, so
    the "flicks twice" lives in the tune rather than in a magic 2 down here.

    use_colour also drives the WS2812 from the note's palette colour, the way
    chapter 9 does - saved for the game over tune, since during play the RGB
    belongs to the game.
    """
    for name, freq, colour, ms in tune.notes:
        if freq == 0:#a rest: silent, and both lights down
            buzzer.duty_u16(0)
            led.duty_u16(0)
            if use_colour:
                neo.pixels_fill(BLACK)
                neo.pixels_show()
        else:
            buzzer.freq(freq)
            buzzer.duty_u16(6000)
            if flick_led:
                led.duty_u16(65535)
            if use_colour:
                neo.pixels_fill(colour)
                neo.pixels_show()
        utime.sleep_ms(ms)
    lights_off()


def sleep_or_press(ms):
    """🕒 Wait ms, but bail out early if the button is pressed.

    Taken from chapter 9. The wait for the button to come back up is what keeps
    one long press from registering as a hit in the next round too.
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


def draw_heart(x, y, full):
    """❤️ Blit one heart at x, y - filled if full, outlined if lost."""
    rows = HEART_FULL if full else HEART_LOST
    for dy in range(len(rows)):
        row = rows[dy]
        for dx in range(len(row)):
            if row[dx] == "1":
                oled.pixel(x + dx, y + dy, 1)


def centred(text, y):
    """🖥️ One line of 8x8 text, centred on the 128 px panel."""
    oled.text(text, (WIDTH - len(text) * 8) // 2, y)


def draw(word, hearts, score, level):
    """🖥️ The whole screen: hearts, level and score up top, the word in the
    middle, the knob's setting along the bottom.

    One redraw per change, never per poll: show() pushes the full 1 KB
    framebuffer (~29 ms at 400 kHz), so redrawing in the button loop would both
    flood the bus and make the word visibly flicker.
    """
    oled.fill(0)

    for i in range(HEARTS):
        draw_heart(i * 9, 0, i < hearts)#9 px pitch: 7 of heart, 2 of gap

    # 🏆 In the gap the hearts leave, at 54..77 - clear of a four digit score.
    oled.text("L%d" % level, 56, 0)

    # 🔢 Right aligned, so the digits grow leftwards into the gap instead of
    #    running off the panel at 100.
    digits = str(score)
    oled.text(digits, WIDTH - len(digits) * 8, 0)

    centred(word, 28)

    # 🎛️ The knob on screen beside what it changes: this is what the NEXT
    #    level-up will take off, so turning the dial mid-game is something you
    #    can see rather than a hidden setting.
    centred("Speed +%d%%" % speed_boost_pct(), 52)

    oled.show()


def play_round(round_ms, hearts, score, level):
    """🎯 One prompt. Returns (result, word).

    A match is decided FIRST, then the colours are chosen to suit it. Picking
    both at random independently would only agree 1 in 6 rounds, and a game
    where there is almost never anything to press is not a game.

    result is one of:
      "hit"   pressed on a match        -> score
      "wrong" pressed on a mismatch     -> heart
      "miss"  let a match go by         -> heart
      "pass"  correctly sat on your hands
    """
    word_i = pick(len(COLOURS))
    match = pick(10) < MATCH_IN_TEN

    if match:
        led_i = word_i
    else:
        # 🎲 Offset by at least 1 so the colour is guaranteed to differ - a
        #    re-roll until different could spin for an unbounded time.
        led_i = (word_i + 1 + pick(len(COLOURS) - 1)) % len(COLOURS)

    word = COLOURS[word_i][0]
    draw(word, hearts, score, level)
    neo.pixels_fill(COLOURS[led_i][1])
    neo.pixels_show()

    pressed = sleep_or_press(round_ms)

    if pressed:
        return ("hit" if match else "wrong"), word
    return ("miss" if match else "pass"), word


def gap(ms):
    """🌑 Dark pause between rounds.

    Also where a still-held button is waited out: carried into the next round it
    would fire the instant that round armed, scoring a hit the player never
    aimed at.
    """
    lights_off()
    utime.sleep_ms(ms)
    while button.value() == 1:
        utime.sleep_ms(10)


def wait_for_press():
    """🔘 Block until the button goes down and comes back up.

    The first loop throws away a press that is already down. That is what makes
    the retry deliberate: the press that cost you the last heart, or an
    impatient one held through the jingle, cannot roll straight into a new game
    before you have read your score.
    """
    while button.value() == 1:
        utime.sleep_ms(10)
    while button.value() == 0:
        utime.sleep_ms(10)
    while button.value() == 1:
        utime.sleep_ms(10)
    utime.sleep_ms(30)#let the contact settle


def intro():
    """🎬 The rules, and a live readout of the knob.

    Polled rather than drawn once, so the dial can be set while this is up and
    the first level-up is not a surprise. Redrawn only when the step actually
    changes - at ~29 ms a show(), redrawing every poll would flicker.
    """
    shown = None
    deadline = utime.ticks_add(utime.ticks_ms(), INTRO_MS)
    while utime.ticks_diff(deadline, utime.ticks_ms()) > 0:
        step = speed_step()
        if step != shown:
            oled.fill(0)
            centred("COLOUR MATCH", 4)
            centred("Press when the", 24)
            centred("word fits!", 36)
            centred("Speed +%d%%" % (step * (100 // SPEED_STEPS)), 54)
            oled.show()
            shown = step
        utime.sleep_ms(50)


def game_over(score):
    """💀 Final score, the death jingle, then wait for a press to play again.

    The tune runs on plain sleeps rather than sleep_or_press, so it always plays
    out whole - it is the reward for dying, and cutting it off with the button
    that killed you would be a poor trade.
    """
    lights_off()
    oled.fill(0)
    centred("GAME OVER", 4)
    centred("Score", 22)
    centred(str(score), 34)
    centred("Press to retry", 52)
    oled.show()
    play(lose_a_life_tune, use_colour=True)
    wait_for_press()


def level_of(hits):
    """🏆 Level 1 for the first SPEEDUP_EVERY right choices, 2 for the next...

    One number doing two jobs: it is both the pace being played at and what a
    hit is worth, so the two can never drift apart.
    """
    return hits // SPEEDUP_EVERY + 1


def play_game():
    """🎮 One game, from six hearts down to the last one. Returns the score."""
    score = 0
    lost = 0
    hits = 0
    round_ms = ROUND_MS
    points = POINTS_START

    while lost < LIVES:
        level = level_of(hits)
        result, word = play_round(round_ms, HEARTS - lost, score, level)

        if result == "hit":
            # 🏆 Paid at the level the round was PLAYED at, before any level-up
            #    this same hit triggers.
            score += points
            hits += 1

            climbed = level_of(hits) != level
            draw(word, HEARTS - lost, score, level_of(hits))#🔢 points, then chime
            play(correct_tune)

            if climbed:
                # 🎛️ ONE knob reading, driving both the pace and the pay. Read
                #    twice and a dial moving between the two calls could shorten
                #    the round by 20% while paying for 30%.
                boost = speed_boost_pct()

                # 🏃 The rounds shorten by what the knob asks, compounding - so
                #    the game keeps leaning on you instead of settling at one
                #    harder speed. The 1-UP marks it because it CLIMBS: a
                #    falling run reads as losing something, which is the wrong
                #    thing to hear for a reward. Gated on being above the floor,
                #    since once there nothing changes and a sound meaning "that
                #    got faster" should stay honest.
                if round_ms > MIN_ROUND_MS:
                    round_ms = round_ms * (100 - boost) // 100
                    if round_ms < MIN_ROUND_MS:
                        round_ms = MIN_ROUND_MS
                    play(one_up_tune)

                # 🏆 ...and the pay climbs by that SAME ratio, so a level that
                #    demanded twice the speed is worth twice as much: +100%
                #    doubles a hit, +50% takes it to 1.5x, +10% to 1.1x.
                #    Compounds off the previous level rather than off level 1.
                #
                #    The +99 rounds UP, so a small boost can never be swallowed:
                #    10 at +10% must become 11, where truncation would leave it
                #    at 10 and the knob would look broken at the low end.
                #
                #    NOT gated on the floor above. At knob steps 7-10 the pace
                #    is pinned from the first level-up onwards, and freezing the
                #    pay there too would turn the whole top of the dial into one
                #    level-up followed by a flat grind.
                points = (points * (100 + boost) + 99) // 100

        elif result == "wrong" or result == "miss":
            # 💔 Both cost a heart and both get the same feedback: pressing on a
            #    mismatch and letting a match go are the same mistake to the
            #    score, so they should not look different on screen.
            lost += 1
            draw(word, HEARTS - lost, score, level)#💔 heart goes, then buzz
            play(wrong_tune, flick_led=True)

        gap(GAP_MS)

    return score


def main():
    lights_off()

    # 🔁 Forever: play, show the score, wait for the button, play again. The
    #    intro sits inside the loop on purpose - those two seconds are what
    #    stops the first round of a retry from opening under a finger still on
    #    its way off the button.
    while True:
        intro()
        score = play_game()
        game_over(score)


main()
