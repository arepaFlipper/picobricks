#include <Wire.h>
#include <Adafruit_NeoPixel.h>
#include "ACROBOTIC_SSD1306.h"
#include "ringtones/ringtone.h"

// 🔢 The countdown presets the knob steps through, and the alarm tune. Both are
//    JSON, embedded verbatim at compile time and parsed once in setup() — the
//    very same files main.py reads at runtime, so the two implementations can
//    never disagree about either one.
//
// ⚠️ #embed is a preprocessor directive, so these blocks cannot be macros. The
//    paths are relative to the *sketch* folder; "../" does NOT work under
//    arduino-cli, which compiles from a copied build directory.
static const char TIMER_STEPS_JSON[] = {
#embed "timer_steps.json"
  , '\0'
};

static const char MARIO_JSON[] = {
#embed "ringtones/mario_bros.json"
  , '\0'
};

const int BUZZER_PIN = 20;  // 📢 Passive buzzer
const int BUTTON_PIN = 10;  // 🔘 Reads HIGH when pressed
const int POT_PIN = 26;     // 🎛️ Potentiometer, ADC0
const int RGB_PIN = 6;      // 🌈 The single WS2812

Adafruit_NeoPixel rgb(1, RGB_PIN, NEO_GRB + NEO_KHZ800);

Ringtone alarm;

#define MAX_TIMER_STEPS 32
long timerStepSeconds[MAX_TIMER_STEPS];
int timerStepCount = 0;
const char* timerStepsError = nullptr;

// 📂 Parse timer_steps.json into timerStepSeconds[]. False on any problem, with
//    timerStepsError set to something that names the actual fault — a bare
//    "bad json" on the OLED tells you nothing about which check tripped.
//
//    The file is in minutes and a preset may be fractional — 0.5 is a 30
//    second timer — so it is read as a double and converted to whole seconds
//    once, here. Reading it straight into an int would silently truncate 0.5
//    to 0 and reject the whole file.
bool loadTimerSteps() {
  static char detail[24];
  timerStepsError = nullptr;
  timerStepCount = 0;

  JsonDocument doc;  // 🧹 Scoped: its heap is returned before the timer runs
  DeserializationError err = deserializeJson(doc, skipEmbedDirectives(TIMER_STEPS_JSON));
  if (err) {
    timerStepsError = err.c_str();
    return false;
  }

  JsonArrayConst list = doc["steps"];
  if (list.isNull()) {
    timerStepsError = "no steps array";
    return false;
  }

  for (JsonVariantConst value : list) {
    if (timerStepCount >= MAX_TIMER_STEPS) {
      timerStepsError = "too many steps";
      return false;
    }
    // 🛡️ No type pre-check: a non-number yields 0.0 here and is caught by the
    //    guard below, which keeps this working regardless of how the JSON
    //    library classifies integers versus floats.
    long seconds = lround(value.as<double>() * 60.0);
    if (seconds <= 0) {
      sprintf(detail, "step %d <= 0s", timerStepCount);
      timerStepsError = detail;
      return false;
    }
    timerStepSeconds[timerStepCount++] = seconds;
  }

  if (timerStepCount == 0) {
    timerStepsError = "steps array empty";
    return false;
  }
  return true;
}

// 🖨️ Name a preset the way a person would say it.
//
//    "30 sec" reads better than "0.5 min" for a sub-minute preset, and a preset
//    that is neither whole minutes nor under a minute still gets one decimal.
void formatStepLabel(char* out, long seconds) {
  if (seconds < 60) {
    sprintf(out, "%ld sec", seconds);
  } else if (seconds % 60 == 0) {
    sprintf(out, "%ld min", seconds / 60);
  } else {
    sprintf(out, "%.1f min", seconds / 60.0);
  }
}

// 🖨️ Write one 16-column row, centred and space-padded.
//
//    Padding to the full width means a single write fully overwrites whatever
//    was there. Clearing first would blank the row for a few milliseconds every
//    second of the countdown — a visible flicker for no benefit.
void centredRow(uint8_t row, const char* text) {
  char buf[17];
  int len = strlen(text);
  if (len > 16) len = 16;
  memset(buf, ' ', 16);
  memcpy(buf + (16 - len) / 2, text, len);
  buf[16] = '\0';
  oled.setTextXY(row, 0);
  oled.putString(buf);
}

// 🎛️ Potentiometer → one of the presets, in seconds.
long secondsFromKnob() {
  // analogRead is 10-bit on this core, so 1023 is full scale.
  int index = (analogRead(POT_PIN) * timerStepCount) / 1024;
  if (index >= timerStepCount) index = timerStepCount - 1;  // 🛡️ Guard the top
  return timerStepSeconds[index];
}

// 🔘 Block until the button comes back up.
//
//    Without this a single press leaks into the *next* state — hold it a moment
//    too long when starting the countdown and the countdown would immediately
//    read it again as a cancel.
void waitForRelease() {
  while (digitalRead(BUTTON_PIN) == HIGH) delay(10);
  delay(30);  // 🕒 Let the contact settle
}

// 🔘 True on a press, and only after the button is released again.
bool pressed() {
  if (digitalRead(BUTTON_PIN) == HIGH) {
    waitForRelease();
    return true;
  }
  return false;
}

// 🕒 Wait `ms`, but bail out early if the button is pressed.
//
//    A plain delay() here would make the alarm deaf to the button for the whole
//    note — up to 450 ms of "why won't it stop".
bool sleepOrPress(unsigned long ms) {
  unsigned long deadline = millis() + ms;
  while ((long)(deadline - millis()) > 0) {  // 🕒 Cast keeps this wrap-safe
    if (digitalRead(BUTTON_PIN) == HIGH) {
      waitForRelease();
      return true;
    }
    delay(2);
  }
  return false;
}

void silence() {  // 🔇 Buzzer off, LED off
  noTone(BUZZER_PIN);
  rgb.clear();
  rgb.show();
}

// ⏱️ Milliseconds remaining → "MM:SS", rounded up.
//
//    Ceiling, not floor: a 5 minute timer should read 05:00 the instant it
//    starts, not 04:59.
void formatMMSS(char* out, unsigned long ms) {
  unsigned long total = (ms + 999) / 1000;
  sprintf(out, "%02lu:%02lu", total / 60, total % 60);
}

// 🎛️ SELECT — turn the knob to pick a preset, press to start.
long selectSeconds() {
  long shown = -1;
  oled.clearDisplay();
  centredRow(0, "Set Timer");
  centredRow(6, "Press to start");

  for (;;) {
    long seconds = secondsFromKnob();

    if (seconds != shown) {  // 🖥️ Only redraw when the value actually changes
      char label[16];
      formatStepLabel(label, seconds);
      centredRow(3, label);
      shown = seconds;
    }

    if (pressed()) return seconds;

    pollHostReport();  // 🔍 Re-announce state if a serial monitor just attached
    delay(20);
  }
}

// ⏳ COUNTDOWN — returns true when it reaches zero, false if cancelled.
//
//    Timed from a single millis() reading rather than by decrementing counters,
//    so the total cannot drift by accumulating per-tick error.
bool runCountdown(long totalSeconds) {
  unsigned long total = (unsigned long)totalSeconds * 1000UL;
  unsigned long start = millis();
  char shown[8] = "";

  oled.clearDisplay();
  centredRow(0, "Counting down");
  centredRow(6, "Press to cancel");

  for (;;) {
    unsigned long elapsed = millis() - start;  // 🕒 Wrap-safe subtraction
    if (elapsed >= total) return true;

    if (pressed()) return false;  // 🔘 A 377 minute timer you cannot stop is a trap

    char text[8];
    formatMMSS(text, total - elapsed);
    if (strcmp(text, shown) != 0) {  // 🖥️ Once per second, not once per poll
      centredRow(3, text);
      strcpy(shown, text);
    }

    delay(10);  // 🕒 Poll the button far faster than the display
  }
}

// 🎶 ALARM — loop the ringtone until the button stops it.
void runAlarm() {
  oled.clearDisplay();
  centredRow(1, "Time's Up!");
  centredRow(3, alarm.title());
  centredRow(6, "Press to stop");

  for (;;) {  // ♾️ Keep repeating — an alarm that plays once is a chime
    for (int i = 0; i < alarm.count(); i++) {
      const RingtoneNote& note = alarm[i];

      if (note.freq == 0) {  // 🤫 A rest: silent, LED off
        silence();
      } else {
        rgb.setPixelColor(0, note.r, note.g, note.b);  // 🌈 Colour for this pitch
        rgb.show();
        tone(BUZZER_PIN, note.freq);  // 📢 …and sound it
      }

      if (sleepOrPress(note.ms / 2)) {  // ⏱️ Fixed tempo; the knob does not steer it
        silence();
        return;
      }
    }

    silence();
    if (sleepOrPress(600)) return;  // 🤫 A beat of quiet, so repeats are audible
  }
}

// 🔍 Report what actually got parsed. Reading this is the only way to tell a
//    healthy board from one happily running on wrong data.
void printStatus() {
  Serial.print("timer steps (");
  Serial.print(timerStepCount);
  Serial.print("): ");
  for (int i = 0; i < timerStepCount; i++) {
    Serial.print(timerStepSeconds[i]);
    Serial.print("s ");
  }
  Serial.println();

  Serial.print("ringtone: ");
  Serial.print(alarm.title());
  Serial.print(" / ");
  Serial.print(alarm.count());
  Serial.println(" notes");
}

// 🔍 Print the status the moment a host attaches.
//
//    Printing only from setup() loses the report to whoever was not yet
//    listening — which is almost always the case, since the board boots long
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
//    worse than a dead screen.
//
//    The reason is repeated over Serial once a second rather than printed once,
//    so a host that attaches *after* the fault still sees it. The OLED only has
//    room for a short phrase; Serial is where the detail goes.
void halt(const char* what, const char* why) {
  if (!why) why = "unknown";
  oled.clearDisplay();
  centredRow(1, what);
  centredRow(3, why);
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
  pinMode(POT_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  Wire.begin();
  oled.init();
  oled.clearDisplay();

  rgb.begin();
  rgb.setBrightness(60);  // 🌈 Full 255 is uncomfortably bright at arm's length
  silence();

  // 🔍 Give a host up to 1.5 s to attach before reporting. Headless this costs
  //    nothing measurable, because Serial stays false and the loop exits at
  //    once; with a host attached it makes the report below reliable instead of
  //    a race against USB enumeration.
  unsigned long deadline = millis() + 1500;
  while (!Serial && (long)(deadline - millis()) > 0) delay(10);

  // 🛡️ Parse both JSON files here, at boot — a malformed file should surface
  //    now, not an hour into a countdown when the buzzer should be sounding.
  if (!loadTimerSteps()) halt("Timer steps:", timerStepsError);
  if (!alarm.begin(MARIO_JSON)) halt("Ringtone:", alarm.error());

  printStatus();
}

void loop() {
  // 🔁 select → countdown → alarm → select. Cancelling the countdown or
  //    stopping the alarm both fall through to the next loop(), which is the
  //    select screen again.
  long seconds = selectSeconds();
  if (runCountdown(seconds)) {
    runAlarm();
  }
}
