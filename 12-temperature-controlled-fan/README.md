# Chapter 12 — Temperature-Controlled Fan

A thermostat. The SHTC3 is read once a second, the OLED shows the reading and
what the fan is doing, and the fan runs whenever the room is over the limit.

Arduino only — there is no `main.py` in this chapter.

| File | Runtime | Entry point |
|---|---|---|
| `PicoBricks.ino` | Arduino C++ | `setup()` / `loop()` |

## Hardware

Everything in this chapter is on **one I²C bus** (GP4/GP5, the rp2040 core's
default `Wire` pins). No chapter-12 peripheral uses a GPIO directly.

| Address | Part | Used for |
|---|---|---|
| `0x22` | motor driver | the fan, DC output 1 |
| `0x3c` | SSD1306 OLED | the readout |
| `0x70` | Sensirion SHTC3 | temperature and humidity |

Scanning GP4/GP5 on this board answers with exactly those three and nothing
else:

```python
i2c = I2C(0, sda=Pin(4), scl=Pin(5), freq=400000)
i2c.scan()   # -> ['0x22', '0x3c', '0x70']
```

## This is a V2 board — the vendor sketch is for V1

The sketch this chapter started from is the vendor's V1 variant
(`Software/Activities/Smart Cooler/smart-cooler_arduino/smart_cooler_arduino_v1.ino`),
and **neither half of it can work here**:

| V1 | V2 (this board) |
|---|---|
| `DHT11 dht(11)` on GP11 | SHTC3 on I²C `0x70`; GP11 is unused |
| `digitalWrite(21, HIGH)` | motor driver on I²C `0x22`, command `0x26` |

Per [issue #22](https://github.com/Robotistan/PicoBricks/issues/22) the DHT11
was dropped in the June/July revision. The trap is that the V1 code **compiles
and uploads without a single warning** and then sits there: `readTemperature()`
returns a meaningless value forever and GP21 drives nothing. The vendor's own
V2 sketch is in that same folder as `smart_cooler_arduino_v2.ino`; this chapter
follows it, but through the `PicoBricks-for-RPico` library classes rather than
raw `Wire` calls.

**How to tell which board you have:** scan the bus. `0x70` present → V2. If the
scan is empty, that is a wiring or bus problem, not a revision question.

## The screen

```
 ┌────────────────┐
 │  SMART COOLER  │  row 0   static
 │                │
 │ Temp     24.3C │  row 2   live
 │ Humid      41% │  row 3   live
 │ Limit    27.0C │  row 4   static — it is a constant
 │                │
 │ Fan         ON │  row 6   live
 └────────────────┘
```

128×64 with the default 8×8 font is **16 columns by 8 rows**. Labels sit at
column 0 and are drawn once in `setup()`; values are right-aligned into the ten
columns from column 6, so the `C` and `%` stay in a straight line as digits come
and go.

`ACROBOTIC_SSD1306` has no framebuffer, so every `putString()` is bus traffic on
the one bus the sensor and motor driver also share. Each field is pushed only
when its *rendered text* changes — for a room at rest that is almost never, and
it also removes the flicker a `clearDisplay()` per loop would cause.

## The control law

```cpp
bool want = fanOn ? (celsius > LIMIT_TEMPERATURE - FAN_HYSTERESIS)
                  : (celsius > LIMIT_TEMPERATURE);
```

| Fan is | Condition | Becomes |
|---|---|---|
| off | `> 27.0` | **on** |
| on | `≤ 26.0` | **off** |
| on | `26.0 … 27.0` | stays on |

The deadband is the point. The vendor sketch compares against one threshold, so
a room sitting at the limit chatters the fan on and off every loop — the SHTC3
reports to 0.01 °C and the last digits wander on their own. One whole degree of
hysteresis costs a little precision and buys a fan that settles.

`motor.dc()` is called **only when the state changes**. The driver latches its
last command, so re-sending it every second would add traffic and change
nothing.

## When the sensor does not answer

`SHTC3::readTemperature()` cannot be trusted on its own. From
`picobricks.cpp`:

```cpp
float SHTC3::readTemperature() {
    uint8_t data[6];          // uninitialised
    sendCommand(0x78, 0x66);
    delay(100);
    readData(data, 6);        // fills only what actually arrived
    ...
}
```

`readData()` stops at `Wire.available()` and returns no status, so a sensor that
never answers leaves the buffer holding whatever was on the stack — which can
easily look like an ordinary room temperature. Two guards, because one is not
enough:

1. `sensorPresent()` — a zero-length write to `0x70`, the same probe `i2c.scan()`
   uses. Answers the question the library doesn't.
2. `plausible()` — the reading must fall inside the SHTC3's rated −40…125 °C and
   0…100 %.

On a bad read the two live rows show `ERR` and **the fan is left exactly as it
is**. Cutting it on one dropped frame would be the worse lie: the last
temperature actually known still justifies the current state, and the next good
reading is under a second away. The Fan row keeps its value because it is still
true.

## Timing

`SAMPLE_MS` is 800, but the loop period is about a second: the library issues a
fresh `0x7866` measurement for *each* getter — with its own `delay(100)` — even
though one measurement returns both values. That costs an extra 100 ms per loop
and buys readable call sites. `shtc.begin()` adds a one-off `delay(500)` at boot,
which is why the chrome is drawn *before* it, so the screen is up immediately.

## Flashing it

All commands from the project root (`~/PicoBricks`), inside `nix develop`.

> ⚠️ This erases MicroPython **and** the board filesystem. Going back means
> `picotool load -f -x RPI_PICO_W-20260824-v1.29.0.uf2` and re-copying anything
> you had on the board.

### Pick the right board first

`sketch.yaml` sets `default_fqbn: rp2040:rp2040:rpipico2w`, which is **wrong for
this board**. Ask the board, don't guess:

```bash
mpremote connect /dev/ttyACM0 exec "import os; print(os.uname().machine)"
# -> Raspberry Pi Pico W with RP2040
```

That is an RP2040 Pico W, so the FQBN is `rpipicow`. `rpipico2w` is a real and
different board — the RP2350-based Pico 2 W — and a bare `arduino-cli compile`
would silently pick it up from `sketch.yaml` and build for the wrong
architecture. **Every command below passes `-b` explicitly**, as chapter 10 and
`tutor-agent.md` §2 both do.

### The steps

```bash
# 1. The board is running MicroPython, so put it into BOOTSEL this way. The
#    `stty -F /dev/ttyACM0 1200` trick from chapter 10 only works on a board
#    already running an Arduino sketch -- MicroPython's USB CDC does not
#    implement the 1200-baud reset.
mpremote connect /dev/ttyACM0 bootloader

# 2. Stage, renaming the sketch after its folder (see below)


  STAGE=$(mktemp -d)
  P_NAME=12-temperature-controlled-fan
  cp -rL "./$P_NAME/" "$STAGE/"
  mv "$STAGE/$P_NAME/PicoBricks.ino" "$STAGE/$P_NAME/$P_NAME.ino"

# 3. Build and upload
  arduino-cli compile -b rp2040:rp2040:rpipicow:uploadmethod=picotool --libraries ~/Arduino/libraries "$STAGE/$P_NAME"

  stty -F /dev/ttyACM0 1200

  arduino-cli upload -b rp2040:rp2040:rpipicow:uploadmethod=picotool -p /dev/ttyACM0 "$STAGE/$P_NAME"

  rm -rf "$STAGE"

# 4. Watch it
  picocom -b 115200 /dev/ttyACM0      # C-a C-x to quit
```

Expected on the wire, once a second:

```
Temp: 24.3 C  Hum: 41 %  Fan: OFF
```

Verified compiling this way: **320752 bytes flash (15%), 70124 bytes RAM (26%)**,
no warnings.

`uploadmethod=picotool` is not optional on this host — the core's default
uploader copies to a *mounted* RPI-RP2 volume via `udisksctl`, and there is no
udisks2 daemon here. See the comment at the top of `sketch.yaml`.

If the upload reports `No accessible RP-series devices in BOOTSEL mode were
found`, that one message has at least three distinct causes — `tutor-agent.md`
§7 has the triage. Run it before rebooting anything.

### Libraries

Both come from `~/Arduino/libraries` and are already installed:

| Library | Provides |
|---|---|
| `PicoBricks-for-RPico` | `SHTC3`, `motorDriver` |
| `ACROBOTIC_SSD1306` | `oled` |

Neither can be resolved by `--profile pico` — profiles ignore the sketchbook and
download their own pristine copies, and upstream `ACROBOTIC_SSD1306` 1.0.1 does
not compile under this core's `-Werror=return-type`. The copy in
`~/Arduino/libraries` carries a local fix. Pass `-b` with `--libraries`, as
above. `sketch.yaml` explains this at length.

### Why the sketch needs staging

Only one reason here, unlike chapter 10: **arduino-cli requires the main `.ino`
to be named after its folder.** Compiling in place fails with

```
Can't open sketch: main file missing from sketch:
  .../12-temperature-controlled-fan/12-temperature-controlled-fan.ino
```

Chapter 10's *other* staging problem — `#embed` paths and the `ringtones`
symlink — does not apply, because this chapter embeds nothing. So `cp -rL` here
is just a plain copy; the `-L` is harmless and kept for symmetry with chapter 10.

Renaming `PicoBricks.ino` → `12-temperature-controlled-fan.ino` would make the
chapter build in place for good, at the cost of the naming convention every
other chapter follows. Staging keeps the convention.

## Things that bit us

**`picobricks.h` does not include `pitches.h`.** Worth knowing, because
`tutor-agent.md` warns that `D0`–`D29` are already pin-number constants in this
core and note names collide with them. That bites the Mario chapters, not this
one — no conflict here, and `picobricks.h` can be included freely alongside
`ACROBOTIC_SSD1306.h`.

**No global `oled` collision.** `picobricks.h` declares its own `SSD1306` class
but instantiates nothing, so the `oled` object stays the ACROBOTIC one. The two
libraries coexist.

**`motorDriver::dc()` calls `Wire.begin()` on every invocation**, as does
`SHTC3::begin()`. Harmless, but it means the explicit `Wire.begin()` in
`setup()` is documentation rather than necessity — it is there so the shared bus
is visible at the top of the sketch instead of buried in a constructor.

**Don't let `t / 10` carry a sign.** `fmtTemp()` formats from integer tenths, and
truncation towards zero would render −0.5 °C as `0.5` — the only record of the
minus is lost. The sign is taken from `t < 0` before `labs()`. Irrelevant for
room temperature, wrong for a freezer.

**Watch which library globals you shadow.** `picobricks.cpp` defines
`float last_temp;` and `float last_hum;` at file scope. A sketch-level variable
of either name would collide at link time.

## Not yet verified on hardware

This sketch compiles clean but has **not been run on the board** — it was
written and built while the Pico was still carrying MicroPython. Specifically
unexercised:

- the SHTC3 readings and the fan actually spinning
- the `ERR` path (reasoned from the library source, not provoked)
- the exact on-screen alignment, which is arithmetic over an 8×8 grid rather
  than something anyone has looked at

The I²C addresses, the FQBN, the flash/RAM figures and the staging failure above
*were* all checked directly.
