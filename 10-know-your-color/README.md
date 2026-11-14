# Chapter 10 — Know Your Colour

A Stroop-test reaction game. The OLED shows a colour **word**; the WS2812 lights
a colour. Press the button only when the two agree.

Both files are the same game: `main.py` for MicroPython, `PicoBricks.ino` for
Arduino. They share one set of ringtones in `../ringtones/`.

| File | Runtime | Entry point |
|---|---|---|
| `main.py` | MicroPython | `main()` at the bottom |
| `PicoBricks.ino` | Arduino C++ | `setup()` / `loop()` |

## Hardware

| Pin | Part | Used for |
|---|---|---|
| GP4 / GP5 | SSD1306 OLED | I²C, **400 kHz** |
| GP6 | WS2812 | the colour to judge |
| GP7 | red LED | flicks twice when a heart is lost |
| GP10 | button | reads HIGH when pressed |
| GP20 | buzzer | all four tunes |
| GP26 | potentiometer | speed step, 1–10 |

## The rules

| Outcome | What happened | Effect |
|---|---|---|
| **hit** | pressed, colour matches the word | `+10 × level`, ✅ coin |
| **wrong** | pressed, mismatch | 💔 heart, ❌ buzz + GP7 ×2 |
| **miss** | a match went by unpressed | 💔 heart, ❌ buzz + GP7 ×2 |
| **pass** | correctly sat on your hands | nothing |

Six hearts, game over on the **fifth** lost (`LIVES = 5`), so the last heart is
still showing under the jingle. Set `LIVES = HEARTS` to play all six out.

A match is decided *first*, then the colours are chosen to suit it
(`MATCH_IN_TEN = 4`). Picking both independently from six colours would agree
only 1 round in 6, and a game where there is almost never anything to press is
not a game.

### Levels, speed and score

Every `SPEEDUP_EVERY` (6) right choices is a level. One number does two jobs:

```python
def level_of(hits):
    return hits // SPEEDUP_EVERY + 1
```

A level-up reads the knob **once** and uses that one number twice — the pace and
the pay move by the same ratio, so a level that demanded twice the speed is
worth twice as much:

```python
boost = speed_boost_pct()                        # one reading, both uses
round_ms = round_ms * (100 - boost) // 100       # 🏃 faster
points   = (points * (100 + boost) + 99) // 100  # 🏆 worth more
```

| Knob | Pace per level | A hit pays |
|---|---|---|
| +10% | ×0.9 | ×1.1 → 10, 11, 13, 15 … |
| +50% | ×0.5 | ×1.5 → 10, 15, 23, 35 … |
| +100% | ×0.0 → floor | ×2.0 → 10, 20, 40, 80 … |

Both compound off the **previous** level, not off level 1. A hit is paid at the
level the round was *played* at, before any level-up that same hit triggers.

The `+ 99` rounds up. Truncation would swallow a small boost whole — `10 × 1.1`
is exactly 11, but `11 × 1.1 = 12.1` would fall back to 12 and then stall, and
the low end of the dial would look broken. Rounding up costs a little
overshoot on small integers (the +10% row above averages ×1.14), which is the
price of keeping every step of the dial visible in the score.

The two halves are gated differently, on purpose:

- The **1-UP** sounds only when the pace *actually* dropped. At the floor
  nothing changes, so a sound meaning "that got faster" would be a lie.
- The **pay** rises on every level-up regardless. At knob steps 7–10 the pace is
  pinned from the first level-up onwards, and freezing the pay too would turn
  the whole top of the dial into one level-up followed by a flat grind.

### The knob

```python
def speed_step():
    return pot.read_u16() * SPEED_STEPS // 65536 + 1
```

Step *n* takes *n* tenths off: step 1 → −10%, step 10 → −100%. Read fresh at
every level-up and every redraw, so turning it mid-game takes effect at the next
level. The in-flight round is deliberately **not** re-timed — shrinking the
prompt under a thumb already moving would be unfair.

`// 65536`, not `65535`: that splits the dial into ten equal bands. With 65535,
step 10 would be one raw value wide and effectively unreachable.

> ⚠️ **The floor flattens the top of the dial.** `1500 × 0.3 = 450`, so steps 7
> through 10 all collapse to `MIN_ROUND_MS` on the *first* level-up — one 1-UP
> and done. Only steps 1–6 give a gradient. Lower `MIN_ROUND_MS` to spread them
> out, but 450 ms is already near the limit for reading a word and pressing.

## The screens

```
 play                      game over                intro
┌────────────────┐        ┌────────────────┐       ┌────────────────┐
│❤❤❤❤♡♡ L3   120 │        │   GAME OVER    │       │  COLOUR MATCH  │
│                │        │                │       │                │
│     GREEN      │        │     Score      │       │ Press when the │
│                │        │      120       │       │   word fits!   │
│   Speed +70%   │        │ Press to retry │       │   Speed +70%   │
└────────────────┘        └────────────────┘       └────────────────┘
```

The intro **polls the knob** for `INTRO_MS` so the rate can be dialled in before
round one, redrawing only when the step changes.

`game_over()` plays the death jingle on plain sleeps — never `sleep_or_press` —
so it always finishes, then blocks in `wait_for_press()`. That function first
drains an already-held button, which is what makes the retry deliberate: the
press that cost you the last heart cannot roll straight into a new game.

## Ringtones

`../ringtones/<name>.json` is the single source of truth. Nothing is generated.

| Tune | Notes | Plays when |
|---|---|---|
| `correct.json` | 2 | ✅ right choice (Mario coin) |
| `wrong.json` | 3 | ❌ heart lost |
| `one_up.json` | 6 | 🏃 pace drops |
| `mario_lose_a_life.json` | 12 | 💀 game over |

Two readers, one file:

```python
from ringtones import load          # MicroPython: parses the .json at runtime
tune = load("one_up")
```

```cpp
static const char ONE_UP_JSON[] = { //  Arduino: the bytes are embedded at
#embed "ringtones/one_up.json"      //  compile time and parsed in setup()
  , '\0'
};
```

`wrong.json` is two notes around a rest *on purpose*: `play(flick_led=True)`
blinks GP7 once per note, so "flicks twice" lives in the tune rather than as a
hardcoded `2` in the game loop. Change the tune, the flicks follow.

The 1-UP **climbs** (E5 → G5 → E6 → C6 → D6 → G6). The first draft used the warp
pipe, which descends — it read as losing something, which is the wrong thing to
hear for a reward.

### Adding a tune

1. Drop `<name>.json` in `../ringtones/` with `palette`, `pitches`, `notes`.
   Every non-rest pitch needs a palette entry for its *pitch class* (`A#4` → `A#`).
2. MicroPython: `load("<name>")`, then copy it to the board.
3. Arduino: add an `#embed` block. Raise `RINGTONE_MAX_NOTES` (set to 16 here) if
   the tune is longer — `begin()` says so plainly if you forget.

## Installing on the Pico

All commands below are run **from the project root** (`~/PicoBricks`), inside
`nix develop`. The two runtimes are mutually exclusive — pick one.

> ⚠️ Uploading the Arduino sketch erases MicroPython *and* the board
> filesystem. Going back means re-flashing the `.uf2` and re-copying the tunes.

### MicroPython

```bash
# 0. Only if the board is not already running MicroPython
picotool load -f -x RPI_PICO_W-20260824-v1.29.0.uf2

# 1. The OLED/WS2812 driver and the tunes
mpremote connect /dev/ttyACM0 fs cp "Software/Pre-Installed Code/picobricks.py" :picobricks.py
mpremote connect /dev/ttyACM0 fs mkdir ringtones
mpremote connect /dev/ttyACM0 fs cp ringtones/__init__.py ringtones/*.json :ringtones/

# 2. The game itself, as :main.py so it autostarts at power-on
mpremote connect /dev/ttyACM0 fs cp 10-know-your-color/main.py :main.py

# 3. Check, then restart into it
mpremote connect /dev/ttyACM0 fs ls :ringtones/
mpremote connect /dev/ttyACM0 reset
```

Step 2 is what makes it an *install*: `:main.py` runs on every power-up, with no
host attached. To try it without installing, leave that step out and run it from
the host instead — the script is streamed and nothing on the board changes:

```bash
mpremote connect /dev/ttyACM0 run 10-know-your-color/main.py
```

Either way the import works from any folder, because `from ringtones import
load` resolves on the *board* (`/ringtones/`), never from the host path.

To take the board back for development, `mpremote connect /dev/ttyACM0 fs rm
:main.py` stops it autostarting.

Two mpremote traps:

- **`fs` needs its verb.** `fs cp a b :dest/` copies; `fs a b :dest/` silently
  treats the first path as the subcommand and copies nothing, exiting 0.
- **`fs mkdir ringtones` errors if the folder already exists.** Harmless, and
  the following `cp` still works.

### Arduino

The sketch cannot be compiled inside this folder, so it is staged first. One
`cp -rL` carries the tunes along, because `ringtones` here is a symlink to
`../ringtones` and `-L` resolves it:

```bash
stty -F /dev/ttyACM0 1200
STAGE=$(mktemp -d)
cp -rL 10-know-your-color "$STAGE/"
mv "$STAGE/10-know-your-color/PicoBricks.ino" "$STAGE/10-know-your-color/10-know-your-color.ino"

arduino-cli compile -b rp2040:rp2040:rpipicow:uploadmethod=picotool \
  --libraries ~/Arduino/libraries "$STAGE/10-know-your-color"
arduino-cli upload -b rp2040:rp2040:rpipicow:uploadmethod=picotool \
  -p /dev/ttyACM0 "$STAGE/10-know-your-color"

rm -rf "$STAGE"
```

Verified compiling this way: 335368 bytes flash (16%), 71368 bytes RAM (27%).

## Why the sketch needs staging

`arduino-cli` requires the main `.ino` to be **named after its folder**, and it
**concatenates every `.ino` in the folder** into one translation unit. Together
those rule out the obvious shortcuts — both were tried:

| Attempt | Result |
|---|---|
| Compile `10-know-your-color/` as-is | `Can't open sketch: main file missing from sketch: .../10-know-your-color.ino` |
| Point at `PicoBricks.ino` directly | same error — the path form makes no difference |
| Add a stub `10-know-your-color.ino` beside it | `error: 'Round' does not name a type` — generated prototypes land atop the *main* file, ahead of the struct in the appended one |
| Copy `PicoBricks.ino` to `10-know-your-color.ino` | `error: redefinition of 'const char CORRECT_JSON []'` — both files compile, so everything is declared twice |

So there must be exactly one `.ino`, named for its folder. Renaming
`PicoBricks.ino` → `10-know-your-color.ino` would make the chapter build in
place for good, at the cost of the naming convention chapters 8 and 9 follow;
staging keeps the convention instead.

The other half of the problem is already solved: **`#embed` paths resolve
relative to the sketch folder, and a sketch may only reach its own folder and
subfolders** — `../ringtones/...` fails, because arduino-cli compiles from a
copied build directory. That is what the `ringtones` symlink in this folder is
for. Without it the build stops at
`fatal error: ringtones/ringtone.h: No such file or directory`.

This is also why chapters 8, 9 and 10 were all developed as `PicoBricks.ino` at
the **repo root**, next to `ringtones/` — these chapter folders are archives,
and only chapter 10 has the symlink that makes it stageable.

Finally, `--profile pico` **cannot** work here: profiles ignore the sketchbook
and resolve libraries from the index, so they never find `Adafruit_NeoPixel.h`.
Pass `-b` with `--libraries` instead, as above.

## Things that bit us

Hard-won, and all of it applies to the next chapter too.

**I²C at 400 kHz, not 1 MHz.** The vendor example ships `freq=1000000`; at that
speed the very first `oled.show()` raises
`OSError: [Errno 110] ETIMEDOUT` inside `picobricks.write_data()`. 400 kHz runs
indefinitely. Working window is roughly 300–700 kHz.

**No `_thread`.** The vendor example polls the button on a second core. When the
main script then dies, that thread keeps spinning, and *every* later
`mpremote` call fails with `could not enter raw repl` — the board stops
servicing USB and only a replug recovers it. The polling helper
`sleep_or_press()` does the same job on one core, as in chapters 7–9.

**The OLED driver has no framebuffer.** `ACROBOTIC_SSD1306` is character-based —
`setTextXY()` addresses 8×8 cells, so `oled.pixel()` has no Arduino equivalent.
But `sendData()` is public and pushes one raw column byte at the cursor, which
is exactly enough for a glyph the font lacks:

```cpp
static const uint8_t HEART_FULL[8] = {0x06, 0x0F, 0x1F, 0x3E, 0x1F, 0x0F, 0x06, 0x00};
```

Eight bytes, one per pixel column, **LSB at the top** — confirmed by decoding
the library's own `font8x8` entries for `L` and `!`, not assumed.

**Rows, not pixels.** Because the driver addresses 8-pixel pages, MicroPython's
`y=28` and `y=52` become rows 3 and 6, and centring lands on whole cells. An
odd-length string sits up to 4 px further left on Arduino. It is the only place
the two screens differ.

**ADC scales differ.** `analogRead()` defaults to 10 bits and even
`analogReadResolution(16)` only shifts left (`4095 << 4 = 65520`), never
reaching full scale. MicroPython's `read_u16()` adds `+ (raw >> 8)`, which
carries 4095 all the way to 65535. `scaleU16()` reproduces it — without it, knob
step 10 is unreachable on Arduino while MicroPython reaches it fine.

**Arduino needs seeding.** Its PRNG starts from a fixed seed, so every power-up
would deal the identical colour sequence. `randomSeed(rp2040.hwrand32())` pulls
from the ring oscillator; the rp2 MicroPython port already seeds itself at boot.

**`#embed` sees arduino-cli's `#line` directives.** Every staged file gets one
prepended, *including* `.json`, so the parser receives
`#line 1 "/path/to/one_up.json"` before the opening brace.
`skipEmbedDirectives()` in `ringtone.h` strips it. A host `g++` build does not
reproduce this, which is how it once slipped through — check embedded data on
the board, not only on a PC.

## Checking it without a board

`main.py` is pure logic behind four pins, so the whole game runs on a host with
`machine`, `picobricks`, `utime` and `urandom` stubbed into `sys.modules` and a
**virtual clock** — `utime.sleep_ms` just advances a counter, so a 1500 ms round
costs nothing and a full game runs in milliseconds.

Worth stubbing properly:

- Make the fake `oled.text`/`oled.pixel` **assert against the panel bounds**. An
  off-screen layout becomes a hard failure instead of clipped pixels noticed
  later on the bench.
- Give the fake button a **release**. A stub that returns `1` forever hangs
  `sleep_or_press()`, which waits for the button to come back up — that is not a
  bug in the game, it is a bug in the stub.
- Put a **budget** in the virtual clock. Any loop that would have hung the board
  then fails loudly rather than spinning.
- Drive `play_game()` and `game_over()` separately. `main()` never returns by
  design, so it cannot be called from a test directly.

A second script diffs the two implementations — constants, the colour table,
which tunes each loads, and the heart glyphs rebuilt from the Arduino bytes and
compared against the MicroPython row strings. That is what keeps the pair honest
as either one changes.
