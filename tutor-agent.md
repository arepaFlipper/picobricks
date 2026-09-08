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
- **Core / FQBN**: `rp2040:rp2040:rpipico` (Earle Philhower's `arduino-pico` core).
- **Board Index URL**: `https://github.com/earlephilhower/arduino-pico/releases/download/global/package_rp2040_index.json`.

---

## 4. Standard Project Conventions & Workflow Commands

### Project Structure
- Main sketch file matches parent directory name: `PicoBricks.ino` inside `/home/arepa/PicoBricks/` (or subfolder `sketch_name/sketch_name.ino`).
- Build output directory is explicitly set to `./build/`.

### Preferred Build & Flash Command (1-Liner)
```bash
arduino-cli compile --fqbn rp2040:rp2040:rpipico --output-dir build . && picotool load -f build/PicoBricks.ino.uf2 -x
```

### Direct Flashing via `picotool`
```bash
picotool load -f build/PicoBricks.ino.uf2 -x
```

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

## 7. Known Environment Issue: RP2040 Fails to Enter BOOTSEL (xHCI Exhaustion)

### Symptom
`picotool` reports `No accessible RP-series devices in BOOTSEL mode were found`
even though the board is plugged in and physically in BOOTSEL. Diagnosis shows:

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
**Reboot the host machine.** This resets the xHCI controller. Nothing needs to be
done to the board — it is not bricked. BOOTSEL lives in the RP2040's mask ROM and
cannot be overwritten by any sketch.

### Related, already-fixed issue: udev permissions
`/etc/udev/rules.d/99-picotool.rules` is **already installed** (persists across
reboots; a copy lives at `tools/99-picotool.rules`). Without it, `picotool load -f`
on a *running* board fails with `unable to connect. Maybe try 'sudo'`, because the
USB node is `root:root` with no write access for the user.

### Manual BOOTSEL entry (when `picotool load -f` won't reset a running board)
A 1200-baud touch on the serial port reboots the RP2040 into BOOTSEL:

```bash
nix develop --command python -c "
import serial, time
s = serial.Serial('/dev/ttyACM0', 1200); s.dtr = False; time.sleep(0.3); s.close()"
```

Physical alternative: unplug, hold **BOOTSEL**, plug in, release.

---

## 8. Resume Checklist (after a reboot)

Work in progress: migrating the thermometer chapter from DHT11 to SHTC3.
`PicoBricks.ino` has **already been rewritten and compiles clean** — it just has
not been flashed yet.

Run these in order from `/home/arepa/PicoBricks`:

**1. Confirm the board enumerated properly this time.**
```bash
ls /dev/ttyACM*   # expect /dev/ttyACM0 (board running its last sketch)
for d in /sys/bus/usb/devices/*/; do v=$(cat $d/idVendor 2>/dev/null); \
  [ "$v" = "2e8a" ] && echo "$(basename $d) conf=[$(cat $d/bConfigurationValue)] numif=[$(cat $d/bNumInterfaces)]"; done
```
`conf=[1]` means healthy. `conf=[]` means the xHCI problem is back — reboot again.

**2. Verify the sensor is really an SHTC3 before trusting any reading.**
Flash the I2C scanner kept at `tools/i2c_scan/`:
```bash
cd tools/i2c_scan
nix develop /home/arepa/PicoBricks --command arduino-cli compile --fqbn rp2040:rp2040:rpipico --output-dir build .
nix develop /home/arepa/PicoBricks --command picotool load -f build/i2c_scan.ino.uf2 -x
sleep 3 && timeout 8 cat /dev/ttyACM0
```
**Expect `0x3C` (OLED) and `0x70` (SHTC3).** If `0x70` is absent, the board is an
older DHT11 revision and section 6 does not apply — stop and re-diagnose.

**3. Flash the real sketch.**
```bash
cd /home/arepa/PicoBricks
nix develop --command arduino-cli compile --fqbn rp2040:rp2040:rpipico --output-dir build . \
  && nix develop --command picotool load -f build/PicoBricks.ino.uf2 -x
```

**4. Confirm real readings on serial.**
```bash
sleep 3 && timeout 8 cat /dev/ttyACM0
```
Expect e.g. `Temp: 24.31 C  Humidity: 41.85 %` — **not** `inf` or `nan`.

### Notes for the agent
- Tools are **not** on `PATH` outside the Nix shell. Always prefix with
  `nix develop --command ...` (or `nix develop /home/arepa/PicoBricks --command ...`
  when the working directory is elsewhere).
- The `flake.nix` `shellHook` creates an `env/` venv in the **current working
  directory**, so running `nix develop` from a subfolder litters it. Harmless.
- `lsusb` is not installed; enumerate USB via `/sys/bus/usb/devices/` instead.
- `dmesg`/`journalctl -k` are restricted for this user — rely on sysfs for
  USB diagnosis.
