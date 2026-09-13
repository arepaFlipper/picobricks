# Graphic Monitor Project — Build & Flash Instructions

The Graphic Monitor project reads a **potentiometer on GP26** and uses its value
as a **PWM duty cycle on the red LED at GP7**, while printing the same value over
USB serial so it can be plotted in real time.

This repo contains two independent implementations of it:

| File | Language | Runtime on the board |
|---|---|---|
| `main.py` | MicroPython | MicroPython firmware interprets it |
| `PicoBricks.ino` | Arduino C++ | compiled to a `.uf2`, runs bare-metal |

Both match the vendor reference code in
`Software/Activities/Graphic Monitor/` exactly.

> [!IMPORTANT]
> **Only one of these can be on the board at a time.** They occupy the same
> flash. Flashing `PicoBricks.ino` erases MicroPython (and any `main.py` stored
> on the board); flashing MicroPython erases the Arduino sketch. Switching
> between them means reflashing — see each part below.

## Prerequisites

Every command below assumes the Nix devShell, since `arduino-cli`, `picotool`,
`mpremote`, and `pyserial` are **not** on `PATH` outside it:

```bash
cd /home/arepa/PicoBricks
nix develop
```

`sketch.yaml` already pins the board and upload method
(`rp2040:rp2040:rpipicow:uploadmethod=picotool`), so no `--fqbn` flags are needed.

---

## Part 1 — `main.py` (MicroPython)

### A note on "compiling" MicroPython

MicroPython is **interpreted** — there is no compile step for `main.py` in the
normal workflow. "Deploying" it is two separate things:

1. Flash the **MicroPython firmware** onto the board (once).
2. **Copy** `main.py` onto the board's filesystem, where it auto-runs at boot.

(If you do want a genuine compile step, see *Optional: precompiling with
`mpy-cross`* at the end of this part.)

### Step 1 — Put the board in BOOTSEL

If an **Arduino sketch** is currently running, use a 1200-baud touch:

```bash
python -c "
import serial, time
s = serial.Serial('/dev/ttyACM0', 1200); s.dtr = False; time.sleep(0.3); s.close()"
```

If **MicroPython** is already running, the touch does not work — use the REPL:

```bash
mpremote connect /dev/ttyACM0 exec "import machine; machine.bootloader()"
```

This raises a `serial` traceback as the device disconnects mid-command. That is
expected and harmless — the board is already in BOOTSEL.

Confirm before continuing (expect `pid=[0003]`, product `RP2 Boot`):

```bash
cat /sys/bus/usb/devices/2-1/idProduct /sys/bus/usb/devices/2-1/product
```

### Step 2 — Flash the MicroPython firmware

```bash
picotool load RPI_PICO_W-20260824-v1.29.0.uf2 -x
```

The board reboots and comes back as a serial device. Verify:

```bash
sleep 3 && ls /dev/serial/by-id/
# expect: usb-MicroPython_Board_in_FS_mode_<serial>-if00
```

> [!NOTE]
> **The MicroPython filesystem survives an Arduino flash.** It lives at the end
> of flash, and the ~80 KB sketch never reaches it. Verified 2026-09-12: after
> flashing the Arduino sketch and then reflashing MicroPython, `mpremote fs ls`
> still listed the vendor's `picobricks.py` and `resources.py` from a much
> earlier session. So files you copy here persist across round-trips to Arduino
> and back — but do not *rely* on that, since a firmware update that changes the
> filesystem layout will wipe them. Keep the canonical copy in the repo.

Check what is actually on the board with:

```bash
mpremote connect /dev/ttyACM0 fs ls
```

### Step 3 — Copy `main.py` to the board

```bash
mpremote connect /dev/ttyACM0 fs cp main.py :main.py
mpremote connect /dev/ttyACM0 reset
```

`main.py` is the reserved boot script name, so it starts automatically on every
power-up and after every reset.

To test the script **without** installing it, run it straight from the host
instead — nothing is written to the board, and `Ctrl-C` stops it:

```bash
mpremote connect /dev/ttyACM0 run main.py
```

### Step 4 — Verify

```bash
mpremote connect /dev/ttyACM0 repl
```

A stream of numbers should scroll past, changing as you turn the
potentiometer. **Values range 0–65535** (see *Value ranges* below).
Leave the REPL with `Ctrl-]`.

Because `main.py` loops forever, `mpremote` has to interrupt it before it can
run anything else. If a command appears to hang, press `Ctrl-C`, or:

```bash
mpremote connect /dev/ttyACM0 soft-reset
```

### Optional: precompiling with `mpy-cross`

To actually *compile* MicroPython source to bytecode — worth it only for large
projects, where it saves RAM and import time — use `mpy-cross` to produce a
`.mpy`. This does **not** apply to `main.py` itself: boot scripts must stay as
`.py`. It is for imported modules:

```bash
mpy-cross some_module.py          # -> some_module.mpy
mpremote connect /dev/ttyACM0 fs cp some_module.mpy :some_module.mpy
```

`mpy-cross` is **not** available in the devShell, and **nixpkgs has no
`mpy-cross` package** (only `micropython` 1.27.0, whose bytecode version would
not match the 1.29.0 firmware here anyway). Install it into the repo's existing
`env/` venv instead, matching your firmware version:

```bash
pip install 'mpy-cross==1.29.*'
```

The `.mpy` bytecode version is tied to the firmware version — a `.mpy` built by
the wrong `mpy-cross` fails at import with `ValueError: incompatible .mpy file`.

---

## Part 2 — `PicoBricks.ino` (Arduino)

### Step 1 — Compile

```bash
arduino-cli compile .
```

Expect roughly:

```
Sketch uses 79972 bytes (3%) of program storage space. Maximum is 2093056 bytes.
Global variables use 69768 bytes (26%) of dynamic memory, ...
```

The ~26% RAM baseline is normal for a Pico **W** — it includes the CYW43 WiFi
firmware, even though this sketch never touches WiFi.

To keep the build output in `./build/` (the project convention):

```bash
arduino-cli compile --output-dir build .
```

### Step 2 — Put the board in BOOTSEL

The runtime currently on the board decides which method works. Coming straight
from Part 1, MicroPython is running, so:

```bash
mpremote connect /dev/ttyACM0 exec "import machine; machine.bootloader()"
```

**This always prints a `serial` traceback ending in
`OSError: [Errno 5] Input/output error`. That is success, not failure** — the
board reset and yanked the serial port out from under `mpremote` before it could
read a reply. Ignore the traceback and check the board state instead.

> [!WARNING]
> **Do not use `lsblk` to check this.** Part 2 uploads with `picotool`, which
> writes over **raw USB** — no drive is ever mounted, and none will ever appear
> in `lsblk`. Waiting for an `RPI-RP2` volume here means waiting forever.
> (`lsblk` is only relevant to the core's *default* `uf2conv` uploader, which
> this project does not use — see `tutor-agent.md` §3.)

The only check that matters:

```bash
cat /sys/bus/usb/devices/2-1/idProduct /sys/bus/usb/devices/2-1/product
```

| Output | Meaning |
|---|---|
| `0003` / `RP2 Boot` | **Ready** — continue to Step 3 |
| `0005` / `Board in FS mode` | Still in MicroPython; the reset did not happen — rerun the command above |
| `f00a` / `Pico W` | An Arduino sketch is running; use the 1200-baud touch from Part 1, Step 1 instead |

> [!NOTE]
> Do **not** rely on `picotool load -f` to reset a running board — it does not
> work on this host, for reasons documented in `tutor-agent.md` §4. Always put
> the board in BOOTSEL explicitly first.

### Step 3 — Upload

```bash
arduino-cli upload .
```

Expect `The device was rebooted to start the application.` Verify:

```bash
sleep 3 && ls /dev/serial/by-id/
# expect: usb-Raspberry_Pi_Pico_W_<SERIAL>-if00
```

Compile and upload in one line, once the board is already in BOOTSEL:

```bash
arduino-cli compile . && arduino-cli upload .
```

### Step 4 — Verify

```bash
python -c "
import serial, time
s = serial.Serial('/dev/ttyACM0', 9600, timeout=2); s.dtr = True; time.sleep(1)
for _ in range(10): print(s.readline().decode(errors='replace').strip())"
```

Numbers should change as you turn the potentiometer. **Values range 0–255.**

`cat /dev/ttyACM0` also works, but asserting DTR as above is more reliable.

---

## Watching the graph in the terminal

The vendor chapter's graph monitor is **MicroBlocks-only** — the tutorial at
<https://picobricks.com/blogs/robotic-stem-projects/graphic-monitor> shows no
equivalent for MicroPython or Arduino. The GUI options that do exist (Thonny's
plotter for MicroPython, the Arduino IDE Serial Plotter) are both out of scope
for a terminal-only setup, and `arduino-cli` has no plotter of its own.

Three terminal-native replacements follow, all self-contained in the devShell.

### Sample rate

Both sketches are set to **10 Hz** — `sleep(0.1)` in `main.py`, `delay(100)` in
`PicoBricks.ino` — measured at 10.0 Hz on the wire. That is the rate these
instructions assume.

At the 1 Hz the chapter originally used, a 100-column chart takes over a minute
and a half to fill and looks like disconnected dots rather than a signal. If you
raise the rate further, note that the print itself becomes the bottleneck well
before the ADC does: at 9600 baud, `Potentiometer value: 41234` is ~28 bytes
≈ 29 ms of transmit time, so much past ~30 Hz the serial link, not the sketch,
sets the pace.

### The feed script

Both implementations print the value, but in **different formats** — `main.py`
prints `Potentiometer value: 41234`, `PicoBricks.ino` prints a bare `162`. This
one-liner handles both by taking the last integer on each line, and emits one
plain number per line for the plotters to consume:

```bash
feed() { python -u -c "
import serial, re
s = serial.Serial('/dev/ttyACM0', 9600, timeout=2); s.dtr = True
try:
    while True:
        m = re.search(r'(\d+)\s*\$', s.readline().decode(errors='replace').strip())
        if m: print(m.group(1), flush=True)
except (BrokenPipeError, KeyboardInterrupt):
    pass
"; }
```

> [!NOTE]
> Anything that reads `/dev/ttyACM0` claims it exclusively. Run **one** consumer
> at a time — a second one fails with `Resource busy`.

### Option 1 — `ttyplot` (closest to the MicroBlocks graph)

A real scrolling line chart with axes, live min/max/average. Set the scale with
`-s` to match the flashed implementation:

```bash
feed | ttyplot -s 65535 -t "Potentiometer (MicroPython)" -u raw    # main.py
feed | ttyplot -s 255   -t "Potentiometer (Arduino)"     -u raw    # PicoBricks.ino
```

Add `-b` for smoother braille line drawing. `Ctrl-C` quits.

### Option 2 — ASCII bar chart (no extra tools, `pyserial` only)

```bash
python -u -c "
import serial, re, shutil
FULL = 65535   # main.py. Use 255 for PicoBricks.ino.
s = serial.Serial('/dev/ttyACM0', 9600, timeout=2); s.dtr = True
w = max(10, shutil.get_terminal_size().columns - 12)
while True:
    m = re.search(r'(\d+)\s*$', s.readline().decode(errors='replace').strip())
    if not m:
        continue
    v = int(m.group(1))
    print(f'{v:6d} |' + '#' * int(min(v, FULL) / FULL * w))
"
```

**Set `FULL` to match whichever implementation is flashed**, or the bars will be
stuck at either full width or near zero.

### Option 3 — `gnuplot`, to keep a picture of the run

Capture a fixed number of samples, then render a PNG you can open later or drop
into a write-up:

```bash
feed | head -200 > /tmp/pot.dat
gnuplot -e "set terminal png size 900,400; set output '/tmp/pot.png';
            set title 'Potentiometer'; set xlabel 'sample'; set ylabel 'value';
            plot '/tmp/pot.dat' with lines notitle"
```

`set terminal dumb` instead renders it as ASCII straight into the terminal.

## Value ranges: the two versions are not on the same scale

This trips people up when comparing the two:

- **`main.py`** uses `pot.read_u16()` and `led.duty_u16()` — full 16-bit,
  so it prints **0–65535**.
- **`PicoBricks.ino`** uses `analogRead()` (10-bit, 0–1023) and `map()`s to
  `analogWrite()`'s 8-bit range, so it prints **0–255**.

Both drive the LED across its full brightness range; only the printed numbers
differ.

One quirk inherited from the vendor MicroPython code: it calls
`pot.read_u16()` **twice** — once to set the duty cycle, once to print. The two
reads happen microseconds apart, so the printed number can differ slightly from
the value actually driving the LED. Harmless here, but it means the graph is not
a perfectly faithful record of LED brightness.

## Troubleshooting

`No accessible RP-series devices in BOOTSEL mode were found` has several
distinct causes — see the triage table in `tutor-agent.md` §7 before rebooting
anything. In particular, an empty-looking `sdX` in `lsblk -f` is usually the
built-in card reader, **not** the Pico.
