# Night and Day — levels, lives and a light sensor that calibrates itself

The screen says **NIGHT** or **DAY**. Cover the light sensor (LDR) for NIGHT,
leave it uncovered for DAY. When the clock runs out, the sensor is checked: right
pays points, wrong costs a heart. Every few right answers the game levels up and
gets faster, and the knob decides by how much.

Built on the patterns of chapter 10 (levels, knob, scoring) and chapter 13
(hearts and the life-colour LED), using the same shared `ringtones/*.json`.

## What changed from the vendor sketch

| Vendor sketch | This sketch |
|---|---|
| One fixed 2 s pace, forever | Levels: 2 s on level 1, shorter every 5 right answers by what the knob says |
| 10 points per answer | Pay climbs with speed, by the same percentage as the speed-up |
| First mistake ends the game | 6 hearts, game over on the 5th lost |
| `analogRead(27) > 200`, a fixed threshold | Calibrated to the room on the title screen |
| `randomSeed(28)` | Seeded from the RP2040's hardware RNG |
| Beep on every round | Ringtones and RGB light shows per event |
| Word only on screen | Live sensor reading, threshold, verdict, countdown, level, speed |
| Win at exactly 100 points | Endless; play until out of hearts, best score is remembered |

Three vendor bugs are worth knowing about, because they explain the rewrite:

- **`randomSeed(28)` seeds with the constant 28.** That is the *pin number*, not a
  reading from it, so every power-up dealt the identical NIGHT/DAY sequence.
- **The game never actually stops.** After `Wrong()` sets `counter=1`, the
  `while(1)` keeps going: no new word is drawn, but the old one is judged again
  against the live sensor every ~250 ms, beeping each time, so the "Game Over"
  screen gets overwritten by "10 Points" as soon as the sensor happens to agree.
- **`200` means different things in different rooms.** On a 10-bit scale that is
  about 20% — dark in one classroom, daylight in another.

## How a run goes

1. **Title screen.** Shows the rules, the live LDR reading and the knob setting.
   Keep the sensor **uncovered** and press the button — that moment's reading
   becomes "DAY" (see [The light sensor](#the-light-sensor)).
2. **A round.** A word appears with a countdown bar under it. You have the whole
   bar to get your hand into position. The answer is judged **when time runs
   out**, as in the vendor game — so DAY after DAY means keeping your hand off,
   not a free pass the instant the word shows.
3. **Right:** points added, coin chime, `RIGHT!`.
   **Wrong:** a heart goes, low buzz, `WRONG!`.
4. A short blank pause, so two NIGHTs in a row read as two rounds, then the next
   word.
5. **Every 5 right answers:** level up.
6. **On the 5th heart lost:** game over screen, death jingle, press to retry
   (from the title screen, so you can recalibrate if the light changed).

## Levels, the knob, and the score

The knob is read **once at each level-up**, in ten steps: **+10% … +100%**. That
single reading drives both changes, so the pace and the pay cannot disagree:

- **Time per word** shrinks by that percentage, compounding, down to a floor of
  **600 ms** — a hand has to physically move, and below that it stops being a
  reaction test.
- **Points per right answer** grow by that same percentage, compounding and
  rounded *up* (so +10% on 10 becomes 11, not 10). A level twice as fast pays
  twice as much. The pay keeps climbing even once the time has hit its floor —
  otherwise the top of the dial would be one level-up followed by a flat grind.

| Level | Knob +10% | Knob +30% | Knob +100% |
|---|---|---|---|
| 1 | 2000 ms · 10 pts | 2000 ms · 10 pts | 2000 ms · 10 pts |
| 2 | 1800 ms · 11 pts | 1400 ms · 13 pts | 600 ms · 20 pts |
| 3 | 1620 ms · 13 pts | 980 ms · 17 pts | 600 ms · 40 pts |
| 4 | 1458 ms · 15 pts | 686 ms · 23 pts | 600 ms · 80 pts |
| 5 | 1312 ms · 17 pts | 600 ms · 30 pts | 600 ms · 160 pts |

Turning the knob mid-game is fine. Row 7 always shows what the *next* level-up
will take off, so the setting is never hidden.

Points cap at 1 000 000 per answer and the score at 999 999 999 (the 9 digits row
0 has room for), so a long run at +100% cannot overflow into nonsense.

## Lives, lights and sounds

**Hearts:** 6 on screen. A lost heart becomes an outline rather than vanishing,
so you can see how close the end is. Game over on the 5th, so the last heart is
still showing when the jingle plays (`LIVES` in the sketch; set it to `HEARTS`
to play all six out).

**The RGB LED shows the lives left** for the whole game, using chapter 13's
`LIFE_COLOURS` table — the colour and the heart count are the same number:

| Hearts left | 6 | 5 | 4 | 3 | 2 | 1 |
|---|---|---|---|---|---|---|
| RGB | 🟢 green | yellow-green | 🟡 yellow | 🟠 orange | red-orange | 🔴 red |

**Each event has its own tune and light show:**

| Event | Tune | Lights | Screen |
|---|---|---|---|
| Right answer | `correct.json` (coin) | RGB flashes the tune's purple/yellow | `RIGHT!`, score updates |
| Lost a heart | `wrong.json` (two low beats) | Red LED flicks per note, then the RGB blinks the new life colour twice | `WRONG!`, heart outlined |
| Level up | `one_up.json`, twice | RGB plays the tune's colours | `LEVEL n!`, new speed and pay |
| Game over | `mario_lose_a_life.json` | RGB plays the tune's colours, then stays red | Score, level, best |

The red LED and the RGB never light together during a tune: the red LED sits
10 mm from the WS2812 and simply drowns it (chapter 13 found this the hard way).

## The screen

The driver is text-based: 16 columns × 8 rows of 8×8 cells. Hearts and the
countdown bar are custom glyphs pushed one pixel column at a time with
`sendData()`.

```
row 0   ♥♥♥♥♡♡       130     hearts · score
row 1   Lvl 3  +17 pts       level · what the next right answer pays
row 2
row 3        NIGHT           the word (or RIGHT! / WRONG! / LEVEL n!)
row 4   ██████████······     time left in this round
row 5    Sensor: NIGHT       what the sensor says RIGHT NOW
row 6   LDR 48211/38214      live reading / NIGHT threshold
row 7    980ms Next+30%      time per word · knob for next level-up
```

Each row is cached and only rewritten when its text changes — every write is
I²C traffic, and redrawing on every poll would flicker. The raw LDR and knob
numbers redraw at most every 120 ms; the `Sensor:` verdict redraws the instant
it flips.

Rows 5 and 6 are the point: if the game says you were wrong and you are sure
your hand was there, these show exactly what the sensor read and what it was
being compared against.

## The light sensor

### The scale

Readings are shown on **0–65535**, the same scale as MicroPython's
`read_u16()`, so numbers match a `main.py` version of this activity. The ADC is
read at its native 12 bits and widened the way the rp2 MicroPython port does it
(`raw * 16 + (raw >> 8)`), which, unlike a plain shift, reaches the full 65535.

On this board the reading **rises as light falls** — chapter 3 turns its lights
on *above* a threshold, and the vendor NIGHT here is the high side too.

### Calibration

While the title screen is up, the sketch keeps a running average of the sensor.
When you press START, that becomes the **DAY level**, and the NIGHT threshold is
placed **40% of the way from there to full dark**, but never closer than 3000
counts. For example, a room reading 20000 gives a threshold of
`20000 + 0.4 × (65535 − 20000) ≈ 38214`.

There is also **1500 counts of hysteresis**: once NIGHT, the reading has to come
back 1500 below the threshold to count as DAY again. Without it, a reading
sitting on the line would flicker NIGHT/DAY from ADC noise alone.

### Tuning

All of these are constants near the top of the sketch:

| Constant | Default | Change it when |
|---|---|---|
| `DARK_IS_HIGH` | `true` | Covering the sensor makes row 6's number **fall** — set to `false` |
| `NIGHT_PCT` | `40` | A cupped hand isn't enough to reach NIGHT (lower it) or room shadows trip it (raise it) |
| `MIN_NIGHT_GAP` | `3000` | The room is already dim and NIGHT triggers too easily |
| `LDR_HYSTERESIS` | `1500` | `Sensor:` flickers with your hand held still |
| `ROUND_MS` / `MIN_ROUND_MS` | `2000` / `600` | You want a different starting pace or floor |
| `SPEEDUP_EVERY` | `5` | Levels should come sooner or later |
| `POINTS_START` | `10` | You want a different level-1 pay |

If the room light changes a lot between games, just keep the sensor uncovered on
the title screen for a moment before pressing START — every game recalibrates.

## Serial output

At 115200 baud. A status report prints at boot and again whenever a serial
monitor attaches (the board usually boots before anyone is listening):

```
tunes: correct 2 / wrong 3 / 1-up 6 / lose-a-life 12 notes
ldr 20134 (dark is high) | knob step 3 -> Speed +30%
```

Then one line per calibration, round, level-up and game over:

```
calibrated: day 20134 | night >38214
L1 2000ms want NIGHT | ldr 51022 thr 38214 -> NIGHT | RIGHT | score 10
L1 2000ms want DAY   | ldr 47310 thr 38214 -> NIGHT | WRONG | score 10
LEVEL 2 | +30% -> 1400ms, 13 pts
GAME OVER | score 130 | level 3 | best 130
```

The numbers above illustrate the format; they were not captured from a board.

If a ringtone `.json` fails to parse, the sketch stops at boot and shows the file
and the reason on the OLED, repeating it over serial once a second.

## Flashing it

All commands from the project root (`~/PicoBricks`), inside `nix develop`.

The sketch needs **staging** for two reasons:

1. arduino-cli requires the main `.ino` to be named after its folder.
2. `#embed` resolves relative to the **staged** sketch folder. In chapters 13 and
   14, `ringtones` is a symlink to `../ringtones`, and a plain `cp -r` would copy
   the symlink so it dangles. This chapter currently has a **real copy** of
   `ringtones/` rather than the symlink, so `-L` doesn't matter today — but keep
   it, so switching to the symlink later doesn't break the build.

> ⚠️ `export` these, or set them again after entering the nix shell. Plain shell
> variables are **not** inherited by `nix develop --command zsh`, and both
> expand to empty in the new shell — the compile then fails with
> `main file missing from sketch: /.ino`.

```bash
export STAGE=$(mktemp -d)
export P_NAME=15-night-and-day

cp -rL "./$P_NAME" "$STAGE/"
mv "$STAGE/$P_NAME/PicoBricks.ino" "$STAGE/$P_NAME/$P_NAME.ino"

arduino-cli compile -b rp2040:rp2040:rpipicow:uploadmethod=picotool \
  --libraries ~/Arduino/libraries "$STAGE/$P_NAME"

# 1200-baud touch, from a running Arduino sketch (tutor-agent.md §4).
# If the board is running MicroPython instead: mpremote connect /dev/ttyACM0 bootloader
stty -F /dev/ttyACM0 1200
sleep 2

arduino-cli upload -b rp2040:rp2040:rpipicow:uploadmethod=picotool \
  -p /dev/ttyACM0 "$STAGE/$P_NAME"

rm -rf "$STAGE"

picocom -b 115200 /dev/ttyACM0      # C-a C-x to quit
```

Always pass `-b rp2040:rp2040:rpipicow` explicitly: `sketch.yaml`'s default
FQBN is `rpipico2w` (the RP2350 Pico 2 W), which is the wrong chip for this board.

Verified compiling this way: **337008 bytes flash (16%), 71264 bytes RAM (27%)**.

### Libraries

| Library | Provides |
|---|---|
| `ACROBOTIC_SSD1306` | `oled` (the copy in `~/Arduino/libraries` carries a local fix) |
| `Adafruit_NeoPixel` | the WS2812 RGB LED |
| `ArduinoJson` | parsing the ringtone `.json` in `ringtones/ringtone.h` |

### Pins

| Pin | Part |
|---|---|
| `GP6` | WS2812 RGB LED — lives left |
| `GP7` | Red LED — flicks on a lost heart |
| `GP10` | Button — start / retry |
| `GP20` | Passive buzzer |
| `GP26` | Potentiometer — speed-up per level |
| `GP27` | LDR light sensor |
| `GP4`/`GP5` | I²C to the OLED |

## Not yet verified on hardware

This sketch compiles clean but has **not been run on the board**. Specifically
unchecked:

- the LDR's polarity on this board (`DARK_IS_HIGH`), taken from chapter 3 and
  the vendor code rather than measured
- whether 40% of the headroom is a comfortable NIGHT threshold for a hand held
  over the sensor
- the exact on-screen alignment, which is arithmetic over an 8×8 grid rather
  than something anyone has looked at
