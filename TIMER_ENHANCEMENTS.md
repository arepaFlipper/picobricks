# ⏱️ Timer Enhancements & the Shared Ringtones Format

## Overview

Two changes:

1. **Fibonacci timer steps** — the potentiometer steps through `1, 1, 2, 3, 5, 8,
   13, 21, 34, 55, 89, 144, 233` minutes instead of a linear 0–60 sweep.
   **MicroPython (`main.py`) only** — the Arduino timer still uses its original
   linear `(analogRead(26) * 60) / 1023` mapping.
2. **Ringtones as JSON** — one `.json` per tune is the single source of truth,
   read by *both* languages. Nothing is generated; there is no build step.

---

## The ringtones format

```
ringtones/
├── mario_bros.json   ← the only place the melody is written down
├── ringtone.h        ← C++: #embed + ArduinoJson → RingtoneNote[]
└── __init__.py       ← MicroPython: json.load() → notes
```

### Why JSON works on Arduino without a codegen step

Arduino C++ can't read a repo file at runtime — the sketch runs on the board,
which has no access to your disk. The usual workaround is a script that bakes
JSON into a header. That isn't needed here, because two things happen to line up:

- **`#embed` (GCC 16.1.0)** pulls the `.json` bytes into flash *at compile time*,
  verbatim. No script, no duplicated copy.
- **ArduinoJson 7.4.3** parses those bytes once in `setup()`.

So editing `mario_bros.json` and recompiling is the whole workflow.

`#embed` is a preprocessor directive and **cannot be wrapped in a macro**, so each
sketch spells the block out itself:

```cpp
#include "ringtones/ringtone.h"

static const char MARIO_JSON[] = {
#embed "ringtones/mario_bros.json"
  , '\0'
};

Ringtone song;   // song.begin(MARIO_JSON) in setup()
```

### The JSON shape

`palette` and `pitches` are lookup maps, so a pitch cannot drift to two
different colours or frequencies. `notes` is just `[pitch, milliseconds]` —
one line per bar.

```json
{
  "title": "Mario Bros",
  "palette": { "E": [255, 200, 0], "A#": [255, 0, 180], ... },
  "pitches": { "REST": 0, "E5": 659, "A#4": 466, ... },
  "notes": [
    ["E5", 300], ["E5", 300], ["REST", 300], ["E5", 300], ...
  ]
}
```

Both loaders apply the same two rules:

- **Display name** is padded to exactly 3 characters (`"E5 "`, `"-- "`), so a
  short name fully overwrites the previous one on the OLED.
- **Colour** is keyed by *pitch class* — octave digits are stripped, so `E4` and
  `E5` are both yellow. Sharps are their own class: `A#4` is magenta while `A4`
  is blue.

Each note carries its own duration, so the old parallel `melody[]` /
`note_lengths[]` arrays are gone — along with the `static_assert` and `assert`
that existed only to keep them the same length.

### Adding a ringtone

Drop in `ringtones/doorbell.json` with the same three keys. Then:

```python
tune = load("doorbell")            # MicroPython
```
```cpp
static const char DOORBELL_JSON[] = {   // Arduino
#embed "ringtones/doorbell.json"
  , '\0'
};
```

No header to hand-write, no export list to update.

---

## ⚠️ arduino-cli prepends `#line` to embedded files — strip it

**This bit us for real** (OLED read `bad json`, 2026-09-27). arduino-cli stages
every file in the sketch tree into its build cache with a `#line` directive
prepended, so that compiler errors point back at the original path. It does this
to **non-source files too**, and `#embed` faithfully embeds those bytes:

```
~/.cache/arduino/sketches/<hash>/sketch/timer_steps.json
  #line 1 "/home/arepa/PicoBricks/timer_steps.json"
  {
    "description": ...
```

So what reaches `deserializeJson()` starts with `#line …`, which is not JSON.
Confirmed by finding that exact string as *data* in `PicoBricks.ino.cpp.o`.

`ringtone.h` therefore routes every embed through `skipEmbedDirectives()`, which
steps over leading `#`-prefixed lines. It is a no-op on a pristine file.

**Both** embeds were affected, not just the steps — the ringtone was equally
broken, and only looked healthy because `loadTimerSteps()` halts first and
execution never reached it.

### The testing lesson

A host `g++` build does **not** reproduce this, because g++ reads the pristine
repo file and never goes through arduino-cli's staging. Host tests validated the
*parser* while the *toolchain path* was what was broken. Anything checking
embedded data must be verified **on the board**, or at minimum against the
staged copy under `~/.cache/arduino/sketches/<hash>/sketch/`.

That is why the sketch now has `printStatus()` over Serial: without it, a board
running on wrong data is indistinguishable from a healthy one.

---

## Two arduino-cli constraints worth knowing

Both were verified by compiling, not assumed:

**A sketch can only reach its own folder and subfolders.** `#include` and
`#embed` with `"../ringtones/..."` fail — arduino-cli compiles from a *copied*
build directory, so `../` lands somewhere else:

```
fatal error: ../ringtones/probe.h: No such file or directory
```

That's why every sketch here uses the folder-relative `ringtones/…`.

**The chapter `.ino` files are snapshots, not buildable sketches.** arduino-cli
requires the main file to match its folder, so `6-dominate-rhythm/PicoBricks.ino`
gives:

```
Can't open sketch: main file missing from sketch:
  .../6-dominate-rhythm/6-dominate-rhythm.ino
```

Only the repo-root `PicoBricks.ino` builds. The chapter copies use the *same*
`ringtones/…` paths as the root, so copying one back to the root just works.

---

## Cost

Measured against the previous hand-written-header build:

| | Before | After | Delta |
|---|---|---|---|
| Flash | 323,788 | 330,584 | **+6,796 B** (ArduinoJson) |
| RAM | 70,104 | 71,192 | **+1,088 B** (parsed note array) |

The `JsonDocument` is scoped to `begin()`, so its heap is returned before
playback — only the flat `RingtoneNote[]` survives. `RINGTONE_MAX_NOTES`
defaults to 64 (Mario uses 38); raise it for a longer tune.

---

## Verification performed

| Check | Result |
|---|---|
| Root `PicoBricks.ino` compiles | ✅ |
| `6-dominate-rhythm` sketch compiles (in a correctly-named scratch dir) | ✅ |
| Parsed JSON == the original hand-written `melody[]`/`note_lengths[]`, all 38 notes | ✅ |
| C++ and MicroPython loaders produce byte-identical note lists | ✅ |
| All Python files parse | ✅ |
| Arduino sketch parses both JSON files **on the board** | ✅ (see below) |

The board reports what it parsed on every serial attach:

```
timer steps (13): 30s 60s 120s 180s 300s 480s 780s 1260s 2040s 3300s 5340s 8640s 13980s
ringtone: Mario Bros / 38 notes
```

Still untested: **every button transition** (start, cancel, stop-alarm) and the
`waitForRelease()` debounce, because that needs a physical press. The OLED is
also unverified by machine — nobody has checked the countdown digits update
once per second without flicker.

### MicroPython portability note

`ringtones/__init__.py` deliberately avoids `raise ... from err`. MicroPython has
no exception chaining and rejects that syntax at *parse* time — one `from` would
stop the whole module importing on the board while working fine on a PC.

It also can't rely on `__file__` (absent in frozen builds), so `_SEARCH_PATHS`
tries `ringtones/`, `/ringtones/`, then `""` to find the `.json`.

---

## Flashing

**MicroPython** — the `.json` must be on the board, not just the `.py`:

```bash
mpremote connect /dev/ttyACM0 fs cp -r ringtones :
mpremote connect /dev/ttyACM0 fs cp main.py :main.py
mpremote connect /dev/ttyACM0 reset
```

⚠️ The `fs cp -r` form above is **unverified on hardware** this session (no
`/dev/ttyACM0`). Confirm `/ringtones/mario_bros.json` exists afterwards:

```bash
mpremote connect /dev/ttyACM0 fs ls /ringtones
```

**Arduino** — `sketch.yaml` pins the FQBN, so no flags:

```bash
arduino-cli compile . && arduino-cli upload .
```

Enter BOOTSEL first per `tutor-agent.md` §4.
