# PicoBricks AI Tutor Guide (`tutor-agent.md`)

## 1. Overview & Project Intentions
This project is a **Zero-to-Hero learning journey** for working with **PicoBricks** on the **Raspberry Pi Pico (RP2040)** microcontroller. 

The student prefers a **terminal-first, minimal Linux environment** without GUI IDEs (such as VS Code or the Arduino IDE GUI). All development, compilation, and flashing are performed directly through the terminal.

---

## 2. Learner Profile & Preferences
- **Environment**: Linux (Arch / Nix Flake environment).
- **Tooling Preference**: 100% Terminal / Command Line Interface (CLI). No graphical IDEs.
- **Tutorial Format**: Following PicoBricks official tutorials written in **Arduino C syntax** (`setup()`, `loop()`, `pinMode()`, `digitalWrite()`, `digitalRead()`, `delay()`).
- **Learning Style**: Step-by-step explanations, patient guidance, clear root-cause error analysis, and actionable terminal commands.

---

## 3. Tech Stack & Environment Architecture

### Nix Flake (`flake.nix`)
Dependencies are managed declaratively via `flake.nix`:
- **Core Tools**: `arduino-cli`, `picotool`, `pico-sdk`, `gcc-arm-embedded`, `cmake`, `gnumake`.
- **System Libraries**: `systemd` (provides `libudev.so.1`), `libusb1` (provides `libusb-1.0.so.0`), `udisks2`.
- **Shell Environment**: Activated via `nix develop` (or `nix develop --command zsh`). Sets `PICO_SDK_PATH` and `LD_LIBRARY_PATH`.

### Arduino CLI Setup
- **Core / FQBN**: `rp2040:rp2040:rpipicow:uploadmethod=picotool` (Earle Philhower's `arduino-pico` core).
- **Board Index URL**: `https://github.com/earlephilhower/arduino-pico/releases/download/global/package_rp2040_index.json`.

#### The board is a Pico **W**, not a plain Pico
It self-reports as MicroPython build `RPI_PICO_W`, `machine` string
`Raspberry Pi Pico W with RP2040`. Use `rpipicow`. This makes no difference to
plain GPIO/ADC work, but it matters for `LED_BUILTIN` (which lives on the CYW43
WiFi chip, **not** GP25) and for anything using WiFi.

#### Why `uploadmethod=picotool` is mandatory here
The core's *default* uploader is `uf2conv.py`, which deploys by copying the
`.uf2` to a **mounted** `RPI-RP2` volume — it shells out to `udisksctl mount`
(see `tools/uf2conv.py`, `get_drives()`). This host has **no udisks2 daemon**
(no `udisksd` binary, no D-Bus system service, no systemd unit), so nothing ever
mounts and the upload dies with:

```
Scanning for RP2040 devices
No drive to deploy.
```

Adding `udisks2` to `flake.nix` does **not** fix this — a devShell can only
supply the `udisksctl` *client*, not the root daemon it talks to. `picotool`
writes over raw USB and needs no mount, no daemon, and no root.

### Sketch Defaults (`sketch.yaml`)
`sketch.yaml` pins the FQBN and upload method, so `--fqbn` is no longer needed:

```yaml
default_fqbn: rp2040:rp2040:rpipicow:uploadmethod=picotool
```

`arduino-cli compile .` and `arduino-cli upload .` now work with no flags.

---

## 4. Standard Project Conventions & Workflow Commands

### Project Structure
- Main sketch file matches parent directory name: `PicoBricks.ino` inside `/home/arepa/PicoBricks/` (or subfolder `sketch_name/sketch_name.ino`).
- Build output directory is explicitly set to `./build/`.

### Preferred Build & Flash Command (1-Liner)
Because `sketch.yaml` pins the FQBN and upload method, no flags are needed. The
board must be in BOOTSEL first — see "Entering BOOTSEL" below.

```bash
arduino-cli upload .
```

### Build and flash explicitly (equivalent, FQBN spelled out)
```bash
arduino-cli compile --fqbn rp2040:rp2040:rpipicow --output-dir build . \
  && picotool load -f build/PicoBricks.ino.uf2 -x
```

### Entering BOOTSEL: use the 1200-baud touch, not `picotool -f`
**`picotool load -f` does not reset this board from a running sketch.** Verified
on 2026-09-09: with the Arduino sketch running (`2e8a:f00a`), both `picotool
info -f` and `picotool load -f -x` fail with `No accessible RP-series devices in
BOOTSEL mode were found`. This is *not* a permissions problem and *not* a missing
reset interface — both were checked and are fine:

- `/dev/bus/usb/002/0NN` is `root:uucp` mode `0660`, and the user is in `uucp`.
- The sketch does expose the reset interface: `numif=[3]`, with interface
  `2-1:1.2` at `class=ff sub=00 proto=01` and no kernel driver bound.

Root cause unresolved. The **1200-baud touch works reliably** (used successfully
three times in a row), so prefer it unconditionally:

```bash
nix develop --command python -c "
import serial, time
s = serial.Serial('/dev/ttyACM0', 1200); s.dtr = False; time.sleep(0.3); s.close()"
sleep 3 && arduino-cli upload .
```

If the board is running **MicroPython** rather than a sketch, the touch does not
work either (MicroPython does not implement it). Use the REPL instead:

```bash
nix develop --command mpremote connect /dev/ttyACM0 exec "import machine; machine.bootloader()"
```

This raises a `serial` traceback as the device disconnects mid-command — that is
expected and harmless; the board is already in BOOTSEL.

---

## 5. Instructions & Expectations for AI Agent (Tutor)

1. **Terminal-First Guidance**:
   - Always provide pure Bash/Zsh CLI commands. Never suggest GUI operations, clicking buttons, or installing graphical IDEs.
2. **Support PicoBricks Tutorial Code**:
   - Accept and respect Arduino C code structure (`setup()`, `loop()`, `pinMode()`, `digitalWrite()`, `digitalRead()`, `delay()`).
   - Do not force conversion to native Pico C SDK unless requested.
3. **Educational & Encouraging Tone**:
   - Be patient, clear, and welcoming.
   - When errors occur, explain **why** they happened (e.g., linker issues, path errors, missing dynamic libraries) before offering fixes.
4. **Environment Awareness**:
   - Remember that dependencies are loaded through `nix develop`.
   - Ensure pre-compiled binaries have required shared libraries (`LD_LIBRARY_PATH`) properly configured in `flake.nix`.
5. **Continuous Assistance**:
   - Guide the student through each module of the PicoBricks tutorials, helping debug code, understand pinouts, and test hardware components effectively.

---

## 6. Board Revision: This Is a V2 Board (SHTC3, **not** DHT11)

This kit is a **newer PicoBricks revision**. Per [GitHub issue #22](https://github.com/Robotistan/PicoBricks/issues/22),
the DHT11 on GP11 was replaced by a **Sensirion SHTC3 I2C sensor** in the June/July timeframe.

**Confirmed hardware map:**

| Component | Bus / Pin | Address |
|---|---|---|
| SHTC3 temp/humidity | I2C | `0x70` |
| SSD1306 OLED | I2C | `0x3C` |

Verified against the vendor's own V2 source in this repo:
`Software/Arduino Test Code/V2/Picobricks.ino:47` → `SHTC3 shtc(0x70);`

**Symptom of using DHT11 code on this board:** `dht.readTemperature()` returns
`inf` (or `nan`) forever. There is no DHT11 to answer.

**Library in use:** `PicoBricks-for-RPico` v1.0.1 (the official Robotistan library).
Install with `arduino-cli lib install "PicoBricks-for-RPico"`. It provides an
`SHTC3` class (`begin()`, `readTemperature()`, `readHumidity()`) and also still
ships a `DHT11` class for older boards. `SHTC3::begin()` calls `Wire.begin()`
internally, so a separate `Wire.begin()` is not needed.

It coexists fine with `ACROBOTIC_SSD1306`, so tutorial OLED code (`oled.setTextXY`,
`oled.putString`) does **not** need to change.

---

## 7. Triage: `No accessible RP-series devices in BOOTSEL mode were found`

**This one error message has at least three distinct causes. Do not reach for the
reboot first — it only fixes cause (C).** Run this check to tell them apart:

```bash
for d in /sys/bus/usb/devices/*/; do v=$(cat $d/idVendor 2>/dev/null); \
  [ "$v" = "2e8a" ] && echo "$(basename $d) pid=[$(cat $d/idProduct)] \
conf=[$(cat $d/bConfigurationValue)] numif=[$(cat $d/bNumInterfaces)]"; done
```

| Reading | Cause | Fix |
|---|---|---|
| `pid=[0005]`, `conf=[1]` | **(A)** Board is running **MicroPython**, not in BOOTSEL. `picotool -f` cannot reset it and says so: *"appears to be an RP-series MicroPython device not in BOOTSEL mode"*. | `machine.bootloader()` via `mpremote` (§4) |
| `pid=[f00a]`, `conf=[1]`, `numif=[3]` | **(B)** Board is running an **Arduino sketch**. `picotool -f` fails to reset it here for unknown reasons (§4). | 1200-baud touch (§4) |
| `conf=[]`, `numif=[]` **both empty** | **(C)** xHCI exhaustion — see below. | Reboot the host |
| No `2e8a` line at all, **and other devices on the same controller are also missing** | **(D)** The whole xHCI controller has stopped enumerating. | Rebind `xhci_hcd` — see below |
| No `2e8a` line at all, but other USB devices are fine | Board not enumerating; check the cable (must be a data cable, not charge-only). | — |

Also beware a **false alarm**: an empty-looking `sdX` in `lsblk -f` is probably the
built-in card reader (`Generic- Multi-Card`, size `0B`, no FSTYPE), not the Pico.
Drive letters shift between boots. A real BOOTSEL device is unmistakable: a
**128 MiB** disk with a vfat `sdX1` partition labelled **`RPI-RP2`**, plus
`/dev/disk/by-id/usb-RPI_RP2_*-part1`. Allow ~2 s after BOOTSEL for udev to
create those symlinks — checking too early races the partition scan.

### Cause (D): Whole xHCI controller stopped enumerating — **rebind, do not reboot**

Symptom: no `2e8a` device *and* other things that live on the same controller
(e.g. the built-in card reader) have also disappeared. `lsblk -f` shows neither,
and `/dev/serial/by-id/` does not exist. Verified 2026-09-18.

There is **no service to restart.** `systemd-udevd` only reacts to devices the
kernel has already enumerated; here the kernel produces no device at all, so
udev/udisks/anything else cannot help. Rebooting works only because it resets
the xHCI controller — which can be done directly:

**1. Find the controller and check what else is on it** (anything attached will
be yanked, so make sure your keyboard is not one of them):

```bash
ls -l /sys/bus/pci/drivers/xhci_hcd/ | grep '0000:'          # usually 0000:00:14.0
for h in /sys/bus/usb/devices/usb*; do \
  echo "$(basename $h) -> $(readlink -f $h | sed 's|/usb[0-9]*$||')"; done
find /sys/devices/pci0000:00/0000:00:14.0/ -maxdepth 3 -name "[0-9]-[0-9]*" -printf "%f "; echo
```

On this laptop `0000:00:14.0` hosts `usb2` + `usb4`, while the webcam, Bluetooth
and internal hubs sit on the **EHCI** controllers `0000:00:1a.0` (`usb1`) and
`0000:00:1d.0` (`usb3`) — so they are unaffected. If the find prints only
`2-0:1.0 4-0:1.0` (the root-hub interfaces), nothing real is attached and the
rebind is free.

**2. Rebind:**

```bash
  sudo sh -c 'echo -n 0000:00:14.0 > /sys/bus/pci/drivers/xhci_hcd/unbind; sleep 2; echo -n 0000:00:14.0 > /sys/bus/pci/drivers/xhci_hcd/bind' # 🤯
```

**3. If that is not enough**, remove and rescan the PCI device:

```bash
sudo sh -c 'echo 1 > /sys/bus/pci/devices/0000:00:14.0/remove; sleep 2; echo 1 > /sys/bus/pci/rescan'
```

⚠️ **The board comes back *not* in BOOTSEL.** Unbinding drops port power, and
BOOTSEL only survives until reset — so the RP2040 power-cycles and boots its
application. Expect `pid=[0005]` (MicroPython), not `pid=[0003]`. That is
success. Re-enter BOOTSEL with `machine.bootloader()` per §4.

### Cause (C): xHCI Exhaustion

`picotool` reports the error even though the board is plugged in and physically
in BOOTSEL. Diagnosis shows:

```bash
# Device is present but NEVER configured:
for d in /sys/bus/usb/devices/*/; do v=$(cat $d/idVendor 2>/dev/null); \
  [ "$v" = "2e8a" ] && echo "$(basename $d) conf=[$(cat $d/bConfigurationValue)] numif=[$(cat $d/bNumInterfaces)]"; done
# -> 2-1 conf=[] numif=[]      <-- both EMPTY = stuck
```

Forcing `USBDEVFS_SETCONFIGURATION` fails with `[Errno 12] Cannot allocate memory`.

### Root Cause
`ENOMEM` here comes from the **host xHCI controller**, not the board. The
controller has run out of internal endpoint/slot resources after many USB
re-enumerations. The RP2040 is fine — its descriptors read back perfectly
(mass-storage interface class `08`, plus the vendor-specific `ff` PICOBOOT
interface). Replugging does **not** help; `devnum` just keeps climbing.

### Fix
**Try the cause-(D) `xhci_hcd` rebind first** — it resets the same controller a
reboot would, without losing your session. Reboot only if the rebind and the
PCI remove/rescan both fail. Nothing needs to be done to the board either way —
it is not bricked. BOOTSEL lives in the RP2040's mask ROM and cannot be
overwritten by any sketch.

### Related, already-fixed issue: udev permissions
`/etc/udev/rules.d/99-picotool.rules` is **already installed** (persists across
reboots; a copy lives at `tools/99-picotool.rules`). Without it, `picotool` on a
*running* board fails with `unable to connect. Maybe try 'sudo'`, because the USB
node is `root:root` with no write access for the user.

Note that the rule being correctly installed is **not** sufficient to make
`picotool load -f` reset a running sketch — verified 2026-09-09, permissions were
correct (`root:uucp`, `0660`, user in `uucp`) and `-f` still failed. A distinct
error message tells the two apart: `unable to connect. Maybe try 'sudo'` means
permissions; `No accessible RP-series devices in BOOTSEL mode were found` does not.

### Manual BOOTSEL entry
See "Entering BOOTSEL" in §4 — the 1200-baud touch for a running sketch, or
`machine.bootloader()` when the board is running MicroPython.

Physical alternative: unplug, hold **BOOTSEL**, plug in, release.

---

## 8. Current Work: Graphic Monitor (potentiometer → PWM LED)

**Chapter:** Graphic Monitor. Reads the potentiometer on **GP26** and writes it
as a PWM duty cycle to the red LED on **GP7**, printing each value over serial.
Vendor reference: `Software/Activities/Graphic Monitor/`.

Two implementations, both matching the vendor code, **mutually exclusive on the
board** (they share flash — flashing one erases the other):

| File | Language | Prints | Range |
|---|---|---|---|
| `main.py` | MicroPython | `Potentiometer value: 41234` | 0–65535 (`read_u16`) |
| `PicoBricks.ino` | Arduino C++ | `162` (bare) | 0–255 (`map` to `analogWrite`) |

Full step-by-step for both: **`Graphic_Monitor_Project.md`**. Short version below.

> The DHT11 → SHTC3 thermometer migration is **parked** — `PicoBricks.ino` was
> replaced by this chapter's sketch before that work was flashed. The board
> revision facts in §6 remain valid for whenever it resumes.

Run from `/home/arepa/PicoBricks`, inside `nix develop`.

**1. Confirm the board enumerated, and see which runtime is on it.**
```bash
for d in /sys/bus/usb/devices/*/; do v=$(cat $d/idVendor 2>/dev/null); \
  [ "$v" = "2e8a" ] && echo "$(basename $d) pid=[$(cat $d/idProduct)] \
conf=[$(cat $d/bConfigurationValue)] numif=[$(cat $d/bNumInterfaces)]"; done
```
`conf=[1]` is healthy; `conf=[]` means the xHCI problem is back — reboot.
`pid=[0005]` = MicroPython, `pid=[f00a]` = Arduino sketch, `pid=[0003]` = BOOTSEL.
See the §7 triage table.

**2. Enter BOOTSEL** — method depends on what is *currently* running (§4):
```bash
# from an Arduino sketch:
python -c "
import serial, time
s = serial.Serial('/dev/ttyACM0', 1200); s.dtr = False; time.sleep(0.3); s.close()"

# from MicroPython (the serial traceback it prints is success, not failure):
mpremote connect /dev/ttyACM0 exec "import machine; machine.bootloader()"
```
Confirm `pid=[0003]` before continuing. **Do not wait for a drive in `lsblk`** —
the `picotool` uploader writes over raw USB and never mounts one.

**3a. Flash MicroPython + `main.py`:**
```bash
picotool load RPI_PICO_W-20260824-v1.29.0.uf2 -x
sleep 3
mpremote connect /dev/ttyACM0 fs cp main.py :main.py
mpremote connect /dev/ttyACM0 reset
```

**3b. …or flash the Arduino sketch** (FQBN and upload method from `sketch.yaml`):
```bash
arduino-cli compile . && arduino-cli upload .
```

**4. Confirm readings on serial.**
```bash
sleep 3 && timeout 8 python -c "
import serial, time
s = serial.Serial('/dev/ttyACM0', 9600, timeout=2); s.dtr = True; time.sleep(1)
[print(s.readline().decode(errors='replace').strip()) for _ in range(8)]"
```
Values must **change as the potentiometer turns**. A constant value means the
knob is at an end stop or the pot is not seated.

**5. Plot it** — see "Watching the graph in the terminal" in
`Graphic_Monitor_Project.md`. Both sketches sample at **10 Hz**
(`sleep(0.1)` / `delay(100)`), verified at 10.0 Hz on the wire:

```bash
feed | ttyplot -s 65535 -t "Potentiometer" -u raw   # main.py; use -s 255 for the .ino
```

### Notes for the agent
- Tools are **not** on `PATH` outside the Nix shell. Always prefix with
  `nix develop --command ...` (or `nix develop /home/arepa/PicoBricks --command ...`
  when the working directory is elsewhere).
- The `flake.nix` `shellHook` creates an `env/` venv in the **current working
  directory**, so running `nix develop` from a subfolder litters it. Harmless.
- `lsusb` is not installed; enumerate USB via `/sys/bus/usb/devices/` instead.
- `dmesg`/`journalctl -k` are restricted for this user — rely on sysfs for
  USB diagnosis.
- `/dev/ttyACM0` is claimed **exclusively**. Only one reader at a time — a
  second one fails with `Resource busy`. Close the plotter before flashing.
- `ttyplot` and `gnuplot` are in `flake.nix` for terminal graphing. The vendor
  chapter's graph monitor is MicroBlocks-only; there is no CLI plotter in
  `arduino-cli`, and Thonny's plotter is GUI-only.

---

## 9. PicoBricks Pinout Reference

Every value below is **verified against source in this repo**, not from memory.
Primary source: `Software/Arduino Test Code/V2/Picobricks.ino` (the vendor's own
V2 board test), cross-checked against the vendor MicroPython in
`Software/Pre-Installed Code/PicoBricks_V2/Pico/main.py` and the installed
`PicoBricks-for-RPico` library.

### On-board peripherals

| Peripheral | GPIO | Direction | Vendor `#define` | Notes |
|---|---|---|---|---|
| IR receiver | **GP0** | in | `IR_PIN 0` | `IRPico ir(IR_PIN)` |
| WS2812 RGB LED | **GP6** | out | `RGB_PIN 6` | **Only 1 pixel** (`RGB_COUNT 1`) |
| Red LED | **GP7** | out | `LED_PIN 7` | PWM-capable — used by Graphic Monitor |
| Button | **GP10** | in | `BUTTON_PIN 10` | Reads `HIGH` when pressed |
| Relay | **GP12** | out | `RELAY_PIN 12` | |
| Buzzer | **GP20** | out | `BUZZER_PIN 20` | Passive — drive with `tone()` |
| Potentiometer | **GP26** | analog in | `POT_PIN 26` | ADC0 |
| LDR (light sensor) | **GP27** | analog in | `LDR_PIN 27` | ADC1 |

### I²C bus (I²C0 — SDA `GP4`, SCL `GP5`)

Confirmed two ways: `variants/rpipicow/pins_arduino.h` has
`PIN_WIRE0_SDA (4u)` / `PIN_WIRE0_SCL (5u)`, and the vendor MicroPython opens
`I2C(0, scl=Pin(5), sda=Pin(4))`. So plain `Wire.begin()` is already correct —
no pin arguments needed.

| Device | Address | Notes |
|---|---|---|
| SSD1306 OLED, 128×64 | `0x3C` | |
| SHTC3 temp/humidity | `0x70` | **V2 boards only** — see §6 |
| Motor driver (DC + servo) | `0x22` | `picobricks.cpp:524`; command `0x26` = DC |

### Pins that are *not* what you would guess

- **`D0`–`D29` and `A0`–`A3` are already taken.** The rp2040 core defines them as
  pin-number constants. A bare `D5` in a sketch is digital pin 5, not the note —
  this breaks musical code with `conflicting declaration`. Prefix note constants
  (`NOTE_D5`), as `PicoBricks.ino` does.
- **`LED_BUILTIN` is not GP25** on this board. It is on the CYW43 WiFi chip
  (§3). GP25 is the built-in LED on a *plain* Pico only.
- **GP11 was the DHT11** on V1 boards. On this V2 board it is unused — the sensor
  moved to I²C (§6).
- ADC mapping: GP26 = ADC0, GP27 = ADC1, GP28 = ADC2.

### Currently in use by `PicoBricks.ino` (Mario chapter)

`GP6` (RGB), `GP10` (button), `GP20` (buzzer), `GP26` (potentiometer), plus
`GP4`/`GP5` for the OLED.
