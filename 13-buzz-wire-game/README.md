# Buzz Wire Game — levels, lives and a score

> ⚠️ The rest of this file below "Flashing it" is still chapter 12's README,
> carried over when the chapter folder was created. Treat anything about
> `SMART COOLER`, the SHTC3 or `fmtTemp()` as belonging to another chapter.

## Wiring — three conductors, not one

The vendor build is a single bent wire on `GP1`: touch it anywhere and you lose.
There is no way to ask *"did the ring reach the end of it"*, because the whole
length is one conductor at one potential — a pad spliced onto either end would
just be more `GP1`.

So the two goal pads have to be their **own conductors, electrically isolated
from the course**. Three wires into three pulled-up inputs, one shared ground
through the player's ring:

| Conductor | Pin | Reads `LOW` when | Costs / pays |
|---|---|---|---|
| The bent course wire | **`GP1`** | the ring touches the course | ❤️ one heart |
| Goal pad at **end A** | **`GP14`** | the ring is parked on pad A | 🏆 clears a level |
| Goal pad at **end B** | **`GP15`** | the ring is parked on pad B | 🏆 clears a level |
| Player's ring | **`GND`** | — | — |

### Why `GP14` and `GP15`

They are broken out on the Picoboard header (the ebook's HC-SR04 project wires a
sensor to exactly these two), they are adjacent so the two jumpers land side by
side, and no onboard peripheral wants them. `GP21`/`GP22` are the motor driver's
servo pins and `GP16`–`GP19` are the RC522 SPI block, so both of those stay
clear. `GP0` is the IR receiver, `GP12` the relay, `GP26`/`GP27` the pot and LDR.

### Building the two pads

Starting from the vendor build (course wire bent through the protoboard, one end
twisted to a jumper going to `GP1`, ring on `GND`):

1. Cut two **3–4 cm stubs** of the same 0.8 mm conductive wire. These are the
   goal pads.
2. Push one stub into the protoboard **2–3 mm clear of each end of the course
   wire** — close enough that the ring slides off the course straight onto the
   pad, far enough that the two never touch. That air gap is the whole trick: if
   a pad and the course ever conduct, `GP1` and the pad go low together and the
   course wire wins nothing — the sketch checks the goal first precisely because
   a ring *arriving* usually bridges both.
3. Bend each stub into a small open hook or ring, so the player's loop can rest
   *on* it without being threaded through it.
4. Jumper the pad at one end to **`GP14`** (that end is now "A") and the pad at
   the other end to **`GP15`** ("B").

Nothing else changes: the course wire still goes to `GP1` and the ring still
goes to `GND`.

### Checking it before you play

All three pins are `INPUT_PULLUP`, so an **unconnected pin reads `HIGH` — which
is exactly what "not touching" reads.** A missing `GP1` jumper looks like a
flawless player; a missing `GP14` looks like an unwinnable level. There is no way
for the sketch to tell, so it reports all three live instead:

```bash
picocom -b 115200 /dev/ttyACM0      # C-a C-x to quit
```

```
wire GP1: clear | end A GP14: clear | end B GP15: clear
hearts 6, lives 5, level 1 = 60000 ms worth 100
knob raw 32784 | step 6 | next level +60%
tunes: wrong 3 / lose-a-life 12 / correct 2 / 1-up 6 notes
```

Touch the ring to the course, then to each pad in turn, and reconnect the serial
monitor (the report reprints whenever a host attaches). Each should flip to
`TOUCHING`. That is the whole acceptance test.

## How a run goes

- **Arm it.** Press the button for the title screen, set the knob, press again,
  then park the ring on **end A**. The clock does not start until the pad
  answers, so the game always knows where the ring is.
- **Cross.** One minute to reach the far pad on level 1. Touching the course
  costs a heart and buzzes (`wrong.json`, then a flat 220 Hz for as long as you
  stay on the wire). The clock keeps running through the penalty.
- **Clear it.** Touching the target pad ends the level and pays out. Half of a
  level's worth is for finishing it, half scales with the clock you left on the
  table — so a scraped clear still pays, and a fast one pays nearly double.
- **Turn around.** The target alternates every level, so you finish each level
  standing where the next one starts. A → B, B → A, A → B…
- **Run out of clock** and it costs a heart exactly like a touch does, then the
  *same* level restarts with a fresh minute and the same target.
- **Five hearts gone** and it is over: final score, level reached, and
  `mario_lose_a_life.json` driving the WS2812 from its own palette.

### The knob

`GP26` sets how much each level-up bites — step 1 takes **10%** off the next
level's clock, step 10 asks for the whole **100%** (straight to the
`MIN_LEVEL_MS` floor of 10 s). The *same* reading raises what a level pays by the
same ratio, so a level that demanded twice the speed is worth twice as much. One
reading per level-up drives both, so the dial cannot shorten the clock by 20%
while paying for 30%. It is live on screen as `Next +N%` and can be turned
mid-level.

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
  P_NAME=13-buzz-wire-game
  cp -rL "./$P_NAME/" "$STAGE/"
  mv "$STAGE/$P_NAME/PicoBricks.ino" "$STAGE/$P_NAME//$P_NAME.ino"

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

Chapter 10's *other* staging problem applies here too, now that this chapter
plays `wrong.json` and `mario_lose_a_life.json`: `#embed` resolves its paths
relative to the **staged** sketch folder, and `ringtones` in this folder is a
symlink to `../ringtones`. **The `-L` in `cp -rL` is therefore load-bearing** —
a plain `cp -r` copies the symlink as a symlink, it dangles one directory deeper
in the staging dir, and the build dies on `embed file not found`.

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
