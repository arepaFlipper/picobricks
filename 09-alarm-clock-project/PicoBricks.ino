#include <Wire.h>
#include <Adafruit_NeoPixel.h>
#include "ACROBOTIC_SSD1306.h"
#include "ringtones/ringtone.h"

// 🎵 The alarm tune, embedded verbatim at compile time and parsed at boot.
//    ringtones/mario_bros.json is the only place the melody is written down —
//    main.py reads that same file at runtime. Edit the .json, recompile, done.
//
// ⚠️ #embed is a preprocessor directive, so this cannot be a macro. The path is
//    relative to the *sketch* folder; "../" does NOT work under arduino-cli,
//    which compiles from a copied build directory. arduino-cli also prepends a
//    `#line` directive to every file it stages, including this .json —
//    Ringtone::begin() strips that, see skipEmbedDirectives() in ringtone.h.
static const char MARIO_JSON[] = {
#embed "ringtones/mario_bros.json"
  , '\0'
};

const int LDR_PIN = 27;     // 🔆 Light sensor, ADC1
const int POT_PIN = 26;     // 🎛️ Calibration knob, ADC0
const int BUTTON_PIN = 10;  // 🔘 Reads HIGH when pressed
const int BUZZER_PIN = 20;  // 📢 Passive buzzer
const int LED_PIN = 7;      // 💡 Red LED, PWM-capable
const int RGB_PIN = 6;      // 🌈 The single WS2812

Adafruit_NeoPixel neo(1, RGB_PIN, NEO_GRB + NEO_KHZ800);

Ringtone alarm;

// 🎛️ The knob sets the WAKE brightness. Re-arming happens this much further
//    into darkness, so a reading hovering right at the boundary cannot flip the
//    alarm on and off repeatedly.
const long HYSTERESIS = 6000;

// 🔆 Pitch range of the tune, used to map a note to a brightness.
const int LOW_HZ = 330, HIGH_HZ = 880;

const int OLED_COLS = 16;  // 🖨️ 128 px / 8 px per character

// 🌙 false means "waiting for the light"; true means the alarm has already gone
//    off and we are on the daytime screen.
bool wakeup = false;

// 🖥️ What is currently on screen, so an unchanged frame is never redrawn.
int shownPhase = -1;  // 0 = night, 1 = day, -1 = nothing yet
long shownBright = -1, shownThreshold = -1;

// 📏 Scale a native 12-bit ADC reading to 0-65535 the way MicroPython's
//    machine.ADC.read_u16() does on the rp2 port: raw * 16 + (raw >> 8).
//
//    This matters for parity. Arduino's analogRead() defaults to 10 bits, and
//    even analogReadResolution(16) only shifts left (4095 << 4 = 65520), so it
//    never reaches full scale. MicroPython's extra `+ (raw >> 8)` term carries
//    4095 all the way to 65535. Without this the two sketches would disagree by
//    up to 15 counts and show different numbers for the same light.
//
// ⚠️ Taken from the MicroPython rp2 port's adc_config_and_read_u16(). NOT
//    verified against a live board — the Pico was running this sketch, not
//    MicroPython, when it was written. Worth confirming with:
//      mpremote connect /dev/ttyACM0 exec "from machine import Pin,ADC; \
//        v=ADC(Pin(27)).read_u16(); print(v, v&15 == v>>12)"
//    which must print True if the formula is right.
static long scaleU16(uint32_t raw12) {
  return (long)raw12 * 16 + (long)(raw12 >> 8);
}

// 🔆 Light sensor -> 0 (pitch dark) .. 65535 (bright), rising with light.
//
//    The raw ADC runs BACKWARDS. The LDR is the lower leg of a divider
//    (3V3 -> fixed R -> GP27 -> LDR -> GND), so darkness raises its resistance
//    and therefore raises the voltage at the pin. Measured on this board:
//    covering the sensor makes the raw value go UP, and at raw 37913 the pin
//    sits at 1.91 V of 3.3 V (R_ldr/R_fixed = 1.37).
//
//    Inverting here is the only place that has to know, so every comparison and
//    every label below reads the way a person expects.
long brightnessValue() {
  return 65535L - scaleU16(analogRead(LDR_PIN));
}

// 🎛️ Knob -> how much light is needed to set the alarm off.
//
//    On the same 0-65535 brightness scale as brightnessValue(), so the two
//    compare directly and sit side by side on screen — that pairing is what
//    makes the knob a calibration control instead of a guess. Turn it up to
//    demand more light before waking.
long wakeThreshold() {
  return scaleU16(analogRead(POT_PIN));
}

// 🖨️ Write one full 16-column row, with `text` starting at `col`.
//
//    Padding to the full width means a single write fully overwrites whatever
//    was there. Calling clearDisplay() first would blank the row for a few
//    milliseconds on every update — a visible flicker for no benefit.
void writeRow(uint8_t row, uint8_t col, const char* text) {
  char buf[OLED_COLS + 1];
  memset(buf, ' ', OLED_COLS);
  buf[OLED_COLS] = '\0';
  for (uint8_t i = 0; text[i] && (col + i) < OLED_COLS; i++) {
    buf[col + i] = text[i];
  }
  oled.setTextXY(row, 0);
  oled.putString(buf);
}

// 🔇 Buzzer off, both LEDs off.
void lightsOff() {
  noTone(BUZZER_PIN);
  analogWrite(LED_PIN, 0);
  neo.setPixelColor(0, 0, 0, 0);
  neo.show();
}

// 🕒 Wait `ms`, but bail out early if the button is pressed.
//
//    A plain delay() here would make the alarm deaf to the button for the whole
//    note — up to 450 ms of "why won't it stop".
bool sleepOrPress(unsigned long ms) {
  unsigned long start = millis();
  while (millis() - start < ms) {  // 🕒 Unsigned subtraction is wrap-safe
    if (digitalRead(BUTTON_PIN) == HIGH) {
      while (digitalRead(BUTTON_PIN) == HIGH) {  // wait for the button to come back up
        delay(10);
      }
      delay(30);  // let the contact settle
      return true;
    }
    delay(2);
  }
  return false;
}

// 🔆 Higher note -> bigger number, 13000..65535. Tracks the melody.
//
//    Floored at 1/5: a note that registers almost imperceptibly reads as a
//    fault rather than as a quiet note.
long noteBrightness(int freq) {
  if (freq <= LOW_HZ) {
    return 13000;
  }
  if (freq >= HIGH_HZ) {
    return 65535;
  }
  return 13000L + (long)(freq - LOW_HZ) * (65535L - 13000L) / (HIGH_HZ - LOW_HZ);
}

// 💡 Red LED duty, in ANTI-PHASE with the RGB.
//
//    The red LED on GP7 is the complement of the WS2812 on GP6: the LED comes
//    up as the RGB goes dark, so the two trade off instead of flashing
//    together.
//
//    freq == 0 is a rest — the RGB is black, so the LED sits at full. For a
//    note the LED takes the inverse of the pitch curve, so a high note drives
//    the RGB hard and the LED nearly off, and a low note does the reverse.
//
//    This is the only place the inversion lives; everything else just calls it.
long ledDuty(int freq) {
  if (freq == 0) {
    return 65535;
  }
  return 65535L - noteBrightness(freq);
}

// 🎶 Loop the ringtone, with both LEDs, until the button stops it.
//
//    The WS2812 on GP6 takes the note's colour from the JSON palette; the red
//    LED on GP7 runs in anti-phase to it, filling the gaps — see ledDuty().
void playAlarm() {
  oled.clearDisplay();
  writeRow(1, 2, "Good morning");
  writeRow(3, 0, alarm.title());
  writeRow(6, 1, "Press to stop");

  for (;;) {  // ♾️ Keep repeating — an alarm that plays once is a chime
    for (int i = 0; i < alarm.count(); i++) {
      const RingtoneNote& note = alarm[i];

      if (note.freq == 0) {  // 🤫 A rest: silent, RGB dark — so the red LED comes up
        noTone(BUZZER_PIN);
        neo.setPixelColor(0, 0, 0, 0);
        neo.show();
        analogWrite(LED_PIN, ledDuty(0));
      } else {
        neo.setPixelColor(0, note.r, note.g, note.b);  // 🌈 Colour for this pitch
        neo.show();
        analogWrite(LED_PIN, ledDuty(note.freq));  // 💡 …and the red LED against it
        tone(BUZZER_PIN, note.freq);
      }

      // ⏱️ Fixed tempo; the knob calibrates the sensor, not this
      if (sleepOrPress(note.ms / 2)) {
        lightsOff();
        return;
      }
    }

    // 🤫 The gap between repeats is a rest too, so the LED stays lit through
    //    it — going dark here would read as the alarm having stopped.
    noTone(BUZZER_PIN);
    neo.setPixelColor(0, 0, 0, 0);
    neo.show();
    analogWrite(LED_PIN, ledDuty(0));

    if (sleepOrPress(600)) {  // 🤫 A beat of quiet, so repeats are audible
      lightsOff();
      return;
    }
  }
}

// 🔍 Report what was parsed and what the sensors read right now. Reading this
//    is the only way to tell a healthy board from one happily running on wrong
//    data — the sketch has no other output a host can see.
void printStatus() {
  Serial.print("ringtone: ");
  Serial.print(alarm.title());
  Serial.print(" / ");
  Serial.print(alarm.count());
  Serial.println(" notes");

  long bright = brightnessValue();
  long threshold = wakeThreshold();
  Serial.print("brightness ");
  Serial.print(bright);
  Serial.print(" | wake > ");
  Serial.print(threshold);
  Serial.print(" | state ");
  Serial.println(wakeup ? "DAY" : "ARMED");
}

// 🔍 Print the status the moment a host attaches.
//
//    Printing only from setup() loses the report to whoever was not yet
//    listening — and that is almost always the case, since the board boots long
//    before a serial monitor opens. Re-reporting on connect makes the check
//    repeatable instead of a race, and stays silent otherwise.
void pollHostReport() {
  static bool hostWasUp = false;
  if (Serial) {
    if (!hostWasUp) {
      hostWasUp = true;
      printStatus();
    }
  } else {
    hostWasUp = false;
  }
}

// ⛔ Show why we cannot run, then stop. Silent failure on an alarm clock is
//    worse than a dead screen. Repeated over Serial once a second so a host
//    that attaches *after* the fault still sees it.
void halt(const char* what, const char* why) {
  if (!why) {
    why = "unknown";
  }
  oled.clearDisplay();
  writeRow(1, 0, what);
  writeRow(3, 0, why);
  for (;;) {
    Serial.print("HALT: ");
    Serial.print(what);
    Serial.print(' ');
    Serial.println(why);
    delay(1000);
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(BUTTON_PIN, INPUT);
  pinMode(LDR_PIN, INPUT);
  pinMode(POT_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  // 📏 Match MicroPython's scales exactly. The core defaults to 10-bit reads
  //    and an 8-bit analogWrite range; both must be widened or the same light
  //    level and the same note would produce different numbers here.
  //    12 bits is the ADC's native width — scaleU16() widens it from there.
  analogReadResolution(12);
  analogWriteFreq(1000);      // 💡 Same PWM frequency as main.py's led.freq(1000)
  analogWriteRange(65535);    // 💡 …so analogWrite() takes a duty_u16-style value
  analogWrite(LED_PIN, 0);

  Wire.begin();
  oled.init();
  oled.clearDisplay();

  neo.begin();
  neo.setBrightness(77);  // 🌈 0.3 of 255, matching main.py's brightness=0.3
  lightsOff();

  // 🔍 Give a host up to 1.5 s to attach before reporting. Headless this costs
  //    nothing measurable, because Serial stays false and the loop exits at
  //    once.
  unsigned long deadline = millis() + 1500;
  while (!Serial && (long)(deadline - millis()) > 0) {
    delay(10);
  }

  // 🛡️ Parse the tune here, at boot — a malformed .json should surface now,
  //    not at 6 a.m. when the buzzer is finally supposed to sound.
  if (!alarm.begin(MARIO_JSON)) {
    halt("Ringtone:", alarm.error());
  }

  wakeup = brightnessValue() > wakeThreshold();
  printStatus();
}

void loop() {
  long bright = brightnessValue();
  long threshold = wakeThreshold();
  char line[OLED_COLS + 1];

  if (!wakeup) {
    // 🖥️ Only redraw when something changes. Quantising by 512 matches
    //    main.py, so both implementations redraw on the same steps instead of
    //    one of them flickering on ADC noise.
    if (shownPhase != 0 || bright / 512 != shownBright || threshold / 512 != shownThreshold) {
      writeRow(0, 3, "Good night");
      sprintf(line, "bright:%5ld", bright);
      writeRow(3, 0, line);
      sprintf(line, "wake  >%5ld", threshold);
      writeRow(5, 0, line);
      shownPhase = 0;
      shownBright = bright / 512;
      shownThreshold = threshold / 512;
    }

    if (bright > threshold) {  // ☀️ Bright enough — sound the alarm
      playAlarm();
      wakeup = true;
      shownPhase = -1;
      oled.clearDisplay();
    }
  } else {
    // 🌙 Re-arm only once it is clearly darker than the wake point, so a
    //    reading sitting right at the boundary cannot flip the alarm on and
    //    off repeatedly. Floored at 0: with the knob near the bottom there is
    //    no darkness left below the margin, and a negative number on screen
    //    would just look broken.
    long sleepBelow = threshold - HYSTERESIS;
    if (sleepBelow < 0) {
      sleepBelow = 0;
    }

    if (shownPhase != 1 || bright / 512 != shownBright || threshold / 512 != shownThreshold) {
      writeRow(0, 0, "Have a nice day!");
      sprintf(line, "bright:%5ld", bright);
      writeRow(3, 0, line);
      sprintf(line, "sleep <%5ld", sleepBelow);
      writeRow(5, 0, line);
      shownPhase = 1;
      shownBright = bright / 512;
      shownThreshold = threshold / 512;
    }

    if (bright < sleepBelow) {  // 🌙 Dark again — arm the alarm
      wakeup = false;
      shownPhase = -1;
      oled.clearDisplay();
    }
  }

  pollHostReport();  // 🔍 Re-announce state if a serial monitor just attached
  delay(200);
}
