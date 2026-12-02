# Dinosaur Game — why the servo did nothing, and the instrumented rewrite

## The bug: the handout is V1 code and this is a V2 board

The chapter's sketch is

```cpp
#define MOTOR_2 22
ServoSimple Servo(MOTOR_2);
```

That is a PWM waveform on **GP22**, which is correct wiring **for a V1
PicoBricks** — on V1 the two motor headers are GP21 (`MOTOR_1`) and GP22
(`MOTOR_2`) straight off the RP2040, and `ServoSimple` drives them directly.

This is a **V2 board** (`tutor-agent.md` §6 — SHTC3 instead of DHT11). On V2 the
motor headers moved behind an **I²C motor-driver MCU at address `0x22`**. GP22 is
no longer connected to anything that turns, so the PWM is generated perfectly and
goes nowhere. Same shape of bug as running DHT11 code on this board and reading
`inf` forever: the code is fine, the peripheral is not there.

The vendor's own source says both things, in two different files:

| File | Line | Servo API |
|---|---|---|
| `Software/Arduino Test Code/V1/Picobricks.ino` | 51 | `ServoSimple Servo(MOTOR_1)` |
| `Software/Arduino Test Code/V2/Picobricks.ino` | 191 | `motor.servo(1, 0)` |
| `Software/Activities/Dinosaur Game/dinosaur-game-micropython/dinosaur_game_v2.py` | 15 | `motor.servo(1, 180)` |

The chapter handout picked the V1 one. Note that the **MicroPython version of
this very activity is on the I²C path** — which is why that one works on this
board and the Arduino one does not.

> ⚠️ Chapter 13's README claims "`GP21`/`GP22` are the motor driver's servo
> pins". That is V1-accurate and V2-wrong. It does not affect chapter 13 (which
> only needed to know those pins were *spoken for*, and they still are — by the
> V1 footprint), but do not carry it forward.

### How the sketch decides, rather than guessing

```cpp
useI2CServo = i2cPresent(0x22);   // zero-length write; ACK means present
```

A zero-length write is the cheapest question on the bus: `endTransmission()`
returns 0 only if something ACKed the address. If `0x22` answers, the servo goes
through `motorDriver::servo(1, angle)`; if it does not, this is a V1 board and
`ServoSimple(22).setAngle()` is used instead. **Every commanded angle goes
through one `servoTo()`**, so the revision question is answered in exactly one
place.

The answer is on the splash screen for 1.2 s at boot and in the serial report:

```
servo path: I2C motor driver 0x22, channel 1
```

`servo path: direct PWM on GP22 (0x22 did not answer - V1 board?)` means the
driver did not ACK — on this board that is a bus fault, not a V1 board, and
`i2cdetect`-style debugging starts there.

## The second bug: a level test where an edge test belongs

The vendor loop is

```cpp
if (light_sensor > 100) { tap(); delay(500); }
```

`> 100` against the 10-bit default scale is about 10% of full scale — it means
*"it is not pitch dark in here."* As a **level** test that is survivable, because
the arm just re-taps every 500 ms for as long as it holds; in any lit room it
flaps continuously. The MicroPython's `read_u16() > 4000` is the same ~6%
threshold with the same behaviour.

A cactus is an **event**, so this rewrite triggers on the **crossing**:

- the trigger **disarms on firing** and only re-arms once the level has come
  back out of the region by `FIRE_HYSTERESIS` (3000 of 65535). Without
  hysteresis, a reading sitting on the threshold rattles across it on ADC noise
  alone and taps dozens of times a second.
- it **boots disarmed** — `st.armed = clearOfFireRegion(firstReading)`. Booting
  armed in a room already inside the fire region would spend the first tap at
  power-on, before anyone was looking, and then sit there looking broken until
  the light changed twice.
- `FIRE_LEVEL` defaults to **32768**, mid-scale, *not* the vendor's ~6%. With an
  edge test the vendor number is worse than useless: a lit room is already past
  it at boot, so the one crossing happens unobserved and nothing ever happens
  again. Mid-scale means **putting a hand over the sensor** crosses it one way
  and lifting the hand crosses it back — a trigger you can demonstrate in two
  seconds with no props.

Retune `FIRE_LEVEL` from the live reading on row 0. That is what it is on screen
for.

## The screen

```
Light      41203     <- live LDR, 0-65535, right-aligned so it stops jumping
▮▮▮▮▮▮▮▮▮▮▯▯▯▯▯▯     <- the same number as a bar
Fire >     32768     <- the threshold, and which side of it fires

 Servo Y  20 deg     <- where the arm is: X = tapping, Y = resting
  X  45    Y  20     <- both endpoints, always

Taps 7         ARMED <- count, and whether a crossing will fire
```

The bar is two custom glyphs pushed a column byte at a time (`0x7E` solid,
`0x42` for the two rails of an empty trough), the same `sendData()` trick
chapter 13 uses for its hearts — this driver is character-based with no
framebuffer, but `sendData()` writes one raw 8-pixel column at the cursor. All
eight columns of a cell carry the same byte, so filled cells run together into
one unbroken bar instead of a dotted line.

`ARMED` vs `WAIT` earns its five cells: it is the whole difference between this
sketch and the vendor's flapping arm.

**Every field is cached and pushed only when its rendered text changes.**
`ACROBOTIC_SSD1306` has no framebuffer, so every `putString()` is I²C traffic —
and on a V2 board that is *the same bus the servo command goes out on*. A
still screen costs nothing, and `SCREEN_MS = 80` keeps a redraw of a five-digit
number from ever queueing ahead of a servo command.

### The light sensor scale

`scaleU16()` is chapter 13's helper, reused for the same reason: it reproduces
MicroPython's `machine.ADC.read_u16()` on the rp2 port (`raw * 16 + (raw >> 8)`),
so the numbers on this screen are directly comparable with the
`ldr.read_u16() > 4000` in `dinosaur_game_v2.py`. `analogReadResolution(12)` in
`setup()` is required — the core defaults to 10-bit reads, which would put the
same light level at a sixty-fourth of the number on screen.

## The button: two jobs, one button

| Gesture | Does |
|---|---|
| **Short press** | Tap now, whatever the light is doing — manual override |
| **Press & hold ≥ 600 ms** | **Invert** the trigger: fire on *dark* instead of on *light* |

A tap is the thing you do constantly, so it gets the short press; the polarity is
set once per setup, so it gets the hold.

The hold fires **the moment `LONG_PRESS_MS` is up, not on release**, so the
confirmation arrives while your finger is still down — and the release is then
swallowed, which is what stops one hold from also counting as a tap.

**Inverting re-arms against the new polarity before anything can fire.** A
threshold that was just crossed one way is by definition on the wrong side of the
other way round; without that re-arm, inverting would always throw a tap the
instant the button came up.

Feedback is deliberately distinct from a tap — **three LED flashes and no
movement at all**, versus a tap's single blip and one stroke of the arm — so you
never have to wonder which of the button's two jobs you just did.

### Why inversion is the feature this chapter was missing

The Chrome dinosaur runs on a **white background with a dark cactus**. Tape the
LDR over the track and the light **drops** as a cactus arrives. The vendor sketch
fires on light **rising**, which is backwards for the default theme and only
correct in the browser's dark mode.

So: **light background → press and hold to get `Fire <`.** Dark mode → leave it
at `Fire >`.

## Buzzer and red LED

- **`ringtones/correct.json`** (the Mario coin, B5 90 ms → E6 260 ms) sounds on
  every tap, manual or triggered. Embedded verbatim with `#embed` and parsed at
  boot, so editing the `.json` is all it takes to change the alert.
- The 350 ms tune **is the tap's dwell** — comfortably longer than the 100 ms the
  arm needs to reach `x`, so the alert and the hold are the same wait rather than
  two stacked. `tapOnce()` tops it up to `TAP_HOLD_MS` anyway, so shortening the
  `.json` cannot quietly shorten the travel time.
- **GP7 red LED is lit for the whole stroke**, not just the notes — it reads as
  "the arm is moving", which is what it is being asked to show. `playTapAlert()`
  drops it between notes and `tapOnce()` puts it back.
- `RINGTONE_MAX_NOTES` is set to **2** before the include. `correct.json` is two
  notes and the header defaults to 64, each carrying a full `RingtoneNote`;
  sizing it to the tune actually used hands the rest back. A longer `.json` makes
  `begin()` say so in as many words rather than silently truncating.

## Flashing it

All commands from the project root (`~/PicoBricks`), inside `nix develop`.

The sketch needs **staging** for two reasons, both of which make `cp -rL`
load-bearing:

1. arduino-cli requires the main `.ino` to be named after its folder.
2. `#embed` resolves relative to the **staged** sketch folder, and `ringtones`
   here is a symlink to `../ringtones`. A plain `cp -r` copies the symlink as a
   symlink, it dangles one directory deeper, and the build dies on
   `embed file not found`.

> ⚠️ `export` these, or set them again after entering the nix shell. Plain shell
> variables are **not** inherited by `nix develop --command zsh`, and both
> expand to empty in the new shell — the compile then fails with
> `main file missing from sketch: /.ino`.

```bash
export STAGE=$(mktemp -d)
export P_NAME=14-dinosaur-game

cp -rL "./$P_NAME" "$STAGE/"
mv "$STAGE/$P_NAME/PicoBricks.ino" "$STAGE/$P_NAME/$P_NAME.ino"

arduino-cli compile -b rp2040:rp2040:rpipicow:uploadmethod=picotool \
  --libraries ~/Arduino/libraries "$STAGE/$P_NAME"

# 1200-baud touch, from a running Arduino sketch (tutor-agent.md §4)
stty -F /dev/ttyACM0 1200
sleep 2

arduino-cli upload -b rp2040:rp2040:rpipicow:uploadmethod=picotool \
  -p /dev/ttyACM0 "$STAGE/$P_NAME"

rm -rf "$STAGE"

picocom -b 115200 /dev/ttyACM0      # C-a C-x to quit
```

`sketch.yaml` sets `default_fqbn: rp2040:rp2040:rpipico2w`, which is **wrong for
this board** — that is the RP2350-based Pico 2 W. This is an RP2040 Pico W, so
every command above passes `-b ...rpipicow` explicitly.

`uploadmethod=picotool` is not optional on this host: the core's default uploader
copies to a *mounted* RPI-RP2 volume via `udisksctl`, and there is no udisks2
daemon here. See the comment at the top of `sketch.yaml`.

If the upload reports `No accessible RP-series devices in BOOTSEL mode were
found`, that message has at least three distinct causes — `tutor-agent.md` §7
has the triage. Run it before rebooting anything.

### Libraries

| Library | Provides |
|---|---|
| `PicoBricks-for-RPico` | `motorDriver`, `ServoSimple` |
| `ACROBOTIC_SSD1306` | `oled` |
| `ArduinoJson` | via `ringtones/ringtone.h` |

All from `~/Arduino/libraries`. Neither of the first two can be resolved by
`--profile pico` — profiles ignore the sketchbook and download their own pristine
copies, and upstream `ACROBOTIC_SSD1306` 1.0.1 does not compile under this core's
`-Werror=return-type`. The copy in `~/Arduino/libraries` carries a local fix.
Pass `-b` with `--libraries`, as above.

### Expected on the wire

```
servo path: I2C motor driver 0x22, channel 1
servo x=45 y=20 | now 20 deg
light 41203 / 65535 | fire on LIGHT >32768 | hysteresis 3000 | waiting to re-arm
taps 0 | alert: Correct, 2 notes
button: short press = tap, hold 600 ms = invert
```

The report reprints whenever a host attaches — printing only from `setup()` loses
it to whoever was not yet listening, which is almost always the case since the
board boots long before a serial monitor opens.

Verified compiling this way: **331448 bytes flash (15%), 70292 bytes RAM (26%)**,
no warnings.

## Things that bit us

**`picobricks.h` coexists with `ACROBOTIC_SSD1306.h`.** `picobricks.h` declares
its own `SSD1306` class but instantiates nothing, so the `oled` object stays the
ACROBOTIC one. It also does *not* include `pitches.h`, so there is no collision
with this core's `D0`–`D29` pin-number constants — note names are a problem for
the Mario chapters, not this one.

**`motorDriver::servo()` calls `Wire.begin()` on every invocation**, as does
`oled.init()`. Harmless, but it means the explicit `Wire.begin()` in `setup()` is
documentation rather than necessity — it is there so the shared bus is visible at
the top of the sketch instead of buried in a constructor.

**`motorDriver::servo(1, …)` writes channel `servoNumber + 2`** on the wire
(`picobricks.cpp:541`). Servo 1 is protocol channel 3. Do not "fix" this by
passing 3.

**`ServoSimple::setAngle()` re-runs `gpio_set_function` and restarts the PWM
slice on every call** (`picobricks.cpp:241-247`). Only relevant on the V1
fallback path, but it means the angle write is not cheap there.

**Watch which library globals you shadow.** `picobricks.cpp` defines
`float last_temp;` and `float last_hum;` at file scope. A sketch-level variable
of either name would collide at link time.

## Not yet verified on hardware

This sketch compiles clean but has **not been run on the board**. Specifically
unexercised:

- **that `0x22` actually ACKs on this board** — the whole V1/V2 diagnosis above
  is reasoned from the vendor's two test sketches and `tutor-agent.md` §6, not
  from a bus scan. The splash screen and the first serial line report which path
  was taken; that is the acceptance test.
- the servo physically reaching 45° and returning to 20°
- the exact on-screen alignment, which is arithmetic over a 16×8 character grid
  rather than something anyone has looked at
- the bar glyphs, and whether `0x42` reads as an empty trough or as noise

The FQBN, the flash/RAM figures, the library APIs and the staging failure above
*were* all checked directly.
