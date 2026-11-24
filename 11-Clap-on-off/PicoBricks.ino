#include <Wire.h>
#include "ACROBOTIC_SSD1306.h"

const int SENSOR_PIN = 1;  // 🎙️ DO from the sound module
const int LED_PIN = 7;     // 🚥 The onboard red LED

// 🎙️ Which way round the module's DO sits.
//
//    The LM393 on these boards takes the microphone on its INVERTING input, so
//    DO idles HIGH and snaps LOW the moment sound crosses the trimmer's
//    threshold - the opposite of what the tutorial code assumed. Everything
//    below is written in terms of "triggered" rather than HIGH or LOW, so this
//    single line is the whole difference between the two kinds of module. Set
//    it to false if yours reads LOW at rest and HIGH on a clap.
const bool ACTIVE_LOW = true;

// ⏱️ One clap is not one pulse. The comparator chatters for as long as the
//    sound stays above threshold, and a hand clap rings for tens of
//    milliseconds - so without a lockout the toggle below fires a dozen times
//    and lands on whichever state the noise happened to stop on. 300 ms
//    swallows the whole burst, plus the echo off a hard wall, and still lets
//    two deliberate claps count as two.
const unsigned long DEBOUNCE_MS = 300;

// 🖥️ How long the screen holds its last message before blanking. Long enough
//    to read across the room, short enough that a dark screen reliably means
//    "nothing has happened for a while" rather than "the board died".
const unsigned long IDLE_CLEAR_MS = 3000;

const int OLED_COLS = 16;  // 🖨️ 128 px / 8 px per character

// 💡 The lamp, and the lockout around it.
//
//    main.py keeps these at module scope to line up with this file, where
//    loop() returns between polls and they have no choice.
bool lamp = false;            // 💡 What the LED is showing right now
bool armed = true;            // 🔒 False while the lockout runs
unsigned long lastClap = 0;

// 🖥️ The two rows currently on screen, and whether it is blank.
//
//    main.py gets to say `shown is None` for both questions; a char buffer has
//    no such empty state that strcmp() could not also match, so the flag is
//    separate here.
char shownTop[OLED_COLS + 1] = "";
char shownBottom[OLED_COLS + 1] = "";
bool screenBlank = true;
unsigned long lastEvent = 0;

// 🔍 The resting level, captured once in setup() - see reportIdle().
int idleLevel = -1;

// 🎙️ True while the sensor reports sound, whichever polarity it uses.
bool triggered() {
  return digitalRead(SENSOR_PIN) == (ACTIVE_LOW ? LOW : HIGH);
}

// 🖨️ Write one full 16-column row, with `text` starting at `col`.
//
//    Padding to the full width means a single write fully overwrites whatever
//    was there. Calling clearDisplay() first would blank the row for a few
//    milliseconds on every update - a visible flicker for no benefit.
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

// 🖨️ One row, centred.
//
//    Centred to the nearest whole CELL, where main.py centres to the pixel. An
//    odd-length string therefore sits up to 4 px further left here - the same
//    harmless divergence chapter 10 documented, and invisible unless you put
//    the two screens side by side.
void centreRow(uint8_t row, const char* text) {
  uint8_t len = strlen(text);
  writeRow(row, len >= OLED_COLS ? 0 : (OLED_COLS - len) / 2, text);
}

// 🖥️ Put two centred rows up. True if the screen actually changed.
//
//    lastEvent is stamped on every call, including the ones that change
//    nothing. That is what keeps the screen lit through a long noise: the echo
//    reports the same pair over and over, which must not redraw (I2C traffic
//    for no new information) but must still count as activity, or the blanking
//    timer would fire while the room is still ringing.
//
//    Rows 2 and 4 are main.py's y=16 and y=32: this driver addresses 8-pixel
//    pages, so the two versions land on exactly the same scanlines.
bool display(const char* top, const char* bottom) {
  lastEvent = millis();

  if (!screenBlank && strcmp(shownTop, top) == 0 && strcmp(shownBottom, bottom) == 0) {
    return false;
  }

  strncpy(shownTop, top, OLED_COLS);
  shownTop[OLED_COLS] = '\0';
  strncpy(shownBottom, bottom, OLED_COLS);
  shownBottom[OLED_COLS] = '\0';
  screenBlank = false;

  centreRow(2, top);
  centreRow(4, bottom);
  return true;
}

// 🖥️ One detected case: what was heard up top, what the lamp is doing below.
//
//    Pairing them is what makes an ignored echo harmless to look at. The echo
//    overwrites the word CLAP milliseconds after you read it, so if the top row
//    were all there was, the thing you actually wanted - which way the lamp
//    went - would be the thing you never got to see.
void report(const char* event) {
  const char* state = lamp ? "LAMP ON" : "LAMP OFF";
  if (display(event, state)) {
    Serial.print(event);
    Serial.print(" -> ");
    Serial.println(state);
  }
}

// 🔍 Say what the line was doing at rest, so a wrong ACTIVE_LOW or an
//    over-sensitive trimmer shows up on the serial monitor and on the screen
//    instead of as a lamp that mysteriously will not behave.
//
//    The level is read ONCE at boot and only reprinted here. main.py gets this
//    for free - the REPL is already attached when you run it - but a sketch
//    boots long before a monitor opens, and re-reading the pin when the host
//    finally arrives would sample a room that is no longer quiet and a lamp
//    that is already in use. The snapshot is the honest answer to "what did
//    this look like before anyone clapped".
//
//    ACTIVE_LOW is spelled out rather than passed to Serial.print(bool), which
//    would render it 1/0 - this way the two versions print the same words.
void reportIdle() {
  Serial.print("DO idles at ");
  Serial.print(idleLevel);
  Serial.print(" | ACTIVE_LOW = ");
  Serial.println(ACTIVE_LOW ? "True" : "False");

  char line[OLED_COLS + 1];
  sprintf(line, "DO idle: %d", idleLevel);

  if (idleLevel == (ACTIVE_LOW ? LOW : HIGH)) {
    Serial.println("⚠️ reads TRIGGERED in silence - turn the trimmer down,");
    Serial.println("   or if it is already at the edge, flip ACTIVE_LOW.");
    display("CHECK TRIMMER", line);
  } else {
    display("CLAP LAMP", line);
  }
}

// 🔍 Reprint the boot report the moment a host attaches.
//
//    Printing only from setup() loses it to whoever was not yet listening, and
//    that is almost always the case. Same pattern as chapter 10.
void pollHostReport() {
  static bool hostWasUp = false;
  if (Serial) {
    if (!hostWasUp) {
      hostWasUp = true;
      reportIdle();
    }
  } else {
    hostWasUp = false;
  }
}

void setup() {
  Serial.begin(115200);

  // 🎙️ Plain INPUT: the module carries its own pull-up on DO. If the idle
  //    reading comes back jittery, yours does not - use INPUT_PULLUP instead.
  pinMode(SENSOR_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  Wire.begin();
  oled.init();
  oled.clearDisplay();

  // 🔍 Settle before sampling - the comparator output can bounce for a few
  //    milliseconds at power-on, and this one reading is what every later
  //    report quotes.
  delay(50);
  idleLevel = digitalRead(SENSOR_PIN);

  // 🔍 Give a host up to 1.5 s to attach before the first report. Headless this
  //    costs nothing measurable: Serial stays false and the loop exits at once.
  unsigned long deadline = millis() + 1500;
  while (!Serial && (long)(deadline - millis()) > 0) {
    delay(10);
  }

  reportIdle();
}

// 💡 Clap on, clap off.
//
//    The lamp is latched in `lamp` rather than following the sensor, because DO
//    is only asserted for the few milliseconds the clap is loud - wired
//    straight through, the LED would flick too briefly to see. The toggle
//    happens on the EDGE into sound, not on the level, so holding a noise
//    cannot ratchet through states.
void loop() {
  pollHostReport();  // 🔍 Re-announce if a serial monitor just attached

  unsigned long now = millis();

  if (armed) {
    if (triggered()) {
      lamp = !lamp;
      digitalWrite(LED_PIN, lamp ? HIGH : LOW);
      report("CLAP");
      lastClap = now;
      armed = false;
    }
  } else if (triggered()) {
    // 🔒 Still hearing something, so the re-arm below stays out of reach and
    //    this trigger changes nothing. Which of the two it is is worth seeing
    //    though: ECHO means the lockout did its job and swallowed the tail of
    //    your clap, NOISE HELD means the window is long over and the room
    //    simply has not gone quiet yet. A screen stuck on NOISE HELD is the
    //    honest sign of a trimmer set too sensitive for the room.
    if (now - lastClap >= DEBOUNCE_MS) {
      report("NOISE HELD");
    } else {
      report("ECHO IGNORED");
    }
  } else if (now - lastClap >= DEBOUNCE_MS) {
    // 🔒 Re-arm only once the window is up AND the line has gone quiet again.
    //    Waiting on the window alone would let one long noise - a shout,
    //    applause - toggle a second time simply by outlasting it. Unsigned
    //    subtraction because millis() wraps, the same reason main.py reaches
    //    for ticks_diff().
    armed = true;
  }

  // 🖥️ Blank after a spell with nothing detected. Guarded on screenBlank
  //    rather than run unconditionally, or this would push a fresh clear down
  //    the I2C bus every 2 ms for as long as the room stays quiet.
  if (!screenBlank && now - lastEvent >= IDLE_CLEAR_MS) {
    oled.clearDisplay();
    screenBlank = true;
  }

  delay(2);
}
