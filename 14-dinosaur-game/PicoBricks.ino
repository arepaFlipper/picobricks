#include <Wire.h>
#include <picobricks.h>
#include "ACROBOTIC_SSD1306.h"

// 🔢 correct.json is two notes. Sizing the array to it hands back the 62 notes
//    the header's default would otherwise reserve. begin() says so in as many
//    words if a longer .json is ever embedded here.
#define RINGTONE_MAX_NOTES 2
#include "ringtones/ringtone.h"

// 🎵 The tap alert, embedded verbatim at compile time and parsed at boot - the
//    same shared ringtones/ chapters 10 and 13 read, through the same symlink.
//
// ⚠️ #embed is a preprocessor directive, so this cannot be a macro, and the
//    path is relative to the *sketch* folder - "../" does NOT work under
//    arduino-cli, which compiles from a copied build directory. That is what
//    the `ringtones` symlink beside this file is for, and why the staging step
//    in README.md must keep `cp -rL`: without -L the symlink is copied as a
//    symlink, dangles one directory deeper, and the embed cannot resolve.
static const char CORRECT_JSON[] = {
#embed "ringtones/correct.json"
  , '\0'
};

Ringtone tapTune;

// 🩺 WHY THE TUTORIAL SKETCH MOVES NOTHING ON THIS BOARD.
//
//    The chapter's code is `ServoSimple Servo(22)` - a PWM waveform on GP22.
//    That is V1 wiring. On a V1 PicoBricks the two motor headers are GP21
//    (MOTOR_1) and GP22 (MOTOR_2) straight off the RP2040, and `ServoSimple`
//    drives them directly.
//
//    This is a V2 board (tutor-agent.md §6 - SHTC3 instead of DHT11), and on V2
//    the motor headers moved behind an I2C motor-driver MCU at address 0x22.
//    GP22 is no longer connected to anything that turns, so the PWM is perfect
//    and goes nowhere. Exactly the same shape of bug as running DHT11 code on
//    this board and reading `inf` forever.
//
//    The vendor's own source says both things, in two different files:
//
//      Software/Arduino Test Code/V1/Picobricks.ino:51  ServoSimple Servo(MOTOR_1)
//      Software/Arduino Test Code/V2/Picobricks.ino:191 motor.servo(1, 0)
//      Software/Activities/Dinosaur Game/dinosaur-game-micropython/
//        dinosaur_game_v2.py:15                         motor.servo(1, 180)
//
//    ...and the chapter handout picked the V1 one. The MicroPython version of
//    this very activity is on the I2C path, which is why that one works.
//
// 🔀 So the board gets asked at boot which it is, rather than guessed at. If
//    0x22 answers, the servo is driven over I2C; if it does not, this is a V1
//    board and SERVO_GPIO is driven directly. Either way the choice is on the
//    screen and on the wire, because "nothing happens in the motor" with no
//    further detail is the one failure this chapter must never repeat.
const uint8_t MOTOR_I2C_ADDR = 0x22;  // 🔌 V2 motor driver
const int SERVO_CHANNEL      = 1;     // 🔌 Servo 1 header on the driver
const uint8_t SERVO_GPIO     = 22;    // 🔌 V1 fallback: MOTOR_2 direct PWM

const int LDR_PIN    = 27;  // 💡 Light sensor, ADC1
const int LED_PIN    = 7;   // 🔴 Red LED - lit while the servo is moving
const int BUTTON_PIN = 10;  // 🔘 Reads HIGH when pressed
const int BUZZER_PIN = 20;  // 📢 Passive buzzer

motorDriver motor;
ServoSimple servoDirect(SERVO_GPIO);

// 🔀 Which path setup() settled on. Not a #define: the answer comes from the
//    bus at boot, so the same binary runs on either board revision.
static bool useI2CServo = true;

// 🦖 The two angles the original sketch calls x and y. x is the tap that
//    presses the key; y is where the arm rests between taps.
const int TAP_X  = 45;
const int REST_Y = 20;

// ⏱️ The vendor's two delays, named. The arm must reach x before it is told to
//    come back, and the key must be allowed to come up before the next tap -
//    otherwise a held tap reads as one long keypress.
const unsigned long TAP_HOLD_MS    = 100;
const unsigned long TAP_RECOVER_MS = 500;

// 💡 THE TRIGGER LEVEL, and why it is not the vendor's number.
//
//    The handout fires on `analogRead(27) > 100` against a 10-bit default
//    scale, and the MicroPython on `read_u16() > 4000` of 65535. Both are
//    about 6-10% of full scale - they mean "it is not pitch dark in here".
//
//    As a LEVEL test that is survivable, because the vendor loop re-fires every
//    500 ms for as long as it holds: in any lit room the arm just flaps. As an
//    EDGE test (below) it is worse than useless - a lit room is already above
//    it at boot, so the one crossing happens before you are looking and nothing
//    ever happens again.
//
//    So the default sits at mid-scale, where putting a hand over the sensor
//    crosses it in one direction and lifting the hand crosses it back. That is
//    a trigger you can demonstrate in two seconds with no props.
//
//    Retune it from the live reading on row 0 - that is what it is on screen
//    for. Taped to a Chrome dinosaur, set it a little inside the gap between
//    the background and the cactus, and press-and-hold the button to pick the
//    polarity (a light background wants FIRE ON DARK).
const long FIRE_LEVEL = 32768;

// 💡 Hysteresis: how far back the level must fall before the trigger re-arms.
//    Without it a reading sitting on the threshold rattles across it with ADC
//    noise alone and taps dozens of times a second.
const long FIRE_HYSTERESIS = 3000;

// 🔘 Hold this long and the button inverts the trigger instead of tapping.
//    One button, two jobs: a tap is the thing you do constantly, so it gets the
//    short press, and the polarity is set once per setup, so it gets the hold.
const unsigned long LONG_PRESS_MS = 600;

const unsigned long SCREEN_MS = 80;  // 🖥️ Light level / bar redraw period

const int OLED_COLS = 16;  // 🖨️ 128 px / 8 px per character

// 🖥️ Rows, not pixels: this driver addresses 8-pixel pages.
const uint8_t ROW_LEVEL  = 0;  // 💡 Light nnnnn
const uint8_t ROW_BAR    = 1;  // 💡 the same number as a bar
const uint8_t ROW_FIRE   = 2;  // 💡 Fire >nnnnn
const uint8_t ROW_SERVO  = 4;  // 🦖 Servo X  45 deg
const uint8_t ROW_XY     = 5;  // 🦖 X  45     Y  20
const uint8_t ROW_FOOTER = 7;  // 🔢 Taps n            ARMED

// 💡 The bar glyphs, pushed a column byte at a time the way chapter 13 draws
//    its hearts: this driver is character-based with no framebuffer, but
//    sendData() writes one raw 8-pixel column at the cursor, which is all a
//    glyph the font does not carry needs. LSB at the TOP.
//
//    All eight columns of a cell carry the same byte, so filled cells run
//    together into one unbroken bar instead of a dotted line.
const uint8_t BAR_FULL  = 0x7E;  // ▮ six pixels of the eight, solid
const uint8_t BAR_EMPTY = 0x42;  // ▯ just the two rails, an empty trough

// 🎮 Everything one tap needs to know, in one place.
struct State {
  bool inverted;   // 💡 true = fire on DARK (level below the threshold)
  bool armed;      // 💡 false = still inside the region, waiting to leave it
  int  angle;      // 🦖 Where the servo was last told to go
  long taps;       // 🔢 How many times it has tapped since boot
  long level;      // 💡 Most recent light reading, 0-65535
};

static State st = {false, false, REST_Y, 0, 0};

// 🖊️ What is currently on the glass. ACROBOTIC_SSD1306 has no framebuffer, so
//    every putString() is I2C traffic on the same bus as the servo. Each field
//    is pushed only when its rendered text changes, so a still screen costs
//    nothing and the servo command never queues behind a redraw.
static char shownLevel[OLED_COLS + 1];
static char shownFire[OLED_COLS + 1];
static char shownServo[OLED_COLS + 1];
static char shownXY[OLED_COLS + 1];
static char shownFooter[OLED_COLS + 1];
static int  shownBar = -1;

// 🖊️ Drop the cache, so the next draw of each field is unconditional. Called
//    after every clearDisplay() - the glass is blank but the cache would still
//    claim the old text is up there, and any field that happened to be
//    unchanged would never be redrawn.
void forgetScreen() {
  shownLevel[0] = '\0';
  shownFire[0] = '\0';
  shownServo[0] = '\0';
  shownXY[0] = '\0';
  shownFooter[0] = '\0';
  shownBar = -1;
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

// 🖨️ One row, centred to the nearest whole CELL.
void centreRow(uint8_t row, const char* text) {
  uint8_t len = strlen(text);
  writeRow(row, len >= OLED_COLS ? 0 : (OLED_COLS - len) / 2, text);
}

// 🖨️ One cached row - skipped entirely if the text has not changed.
void cachedRow(uint8_t row, char* cache, const char* text) {
  if (strcmp(text, cache) == 0) return;  // 🤫 unchanged: stay off the bus
  writeRow(row, 0, text);
  strncpy(cache, text, OLED_COLS);
  cache[OLED_COLS] = '\0';
}

// 🖨️ One cached row, centred.
void cachedCentre(uint8_t row, char* cache, const char* text) {
  if (strcmp(text, cache) == 0) return;
  centreRow(row, text);
  strncpy(cache, text, OLED_COLS);
  cache[OLED_COLS] = '\0';
}

// 📏 Scale a native 12-bit ADC reading to 0-65535 the way MicroPython's
//    machine.ADC.read_u16() does on the rp2 port: raw * 16 + (raw >> 8).
//
//    Chapter 13's helper, here for the same reason: it is what makes the
//    numbers on this screen directly comparable with the `ldr.read_u16() >
//    4000` in the MicroPython version of this activity. Arduino's analogRead()
//    defaults to 10 bits, and even analogReadResolution(16) only shifts left
//    (4095 << 4 = 65520), so it never reaches full scale. The extra `+ (raw >>
//    8)` term carries 4095 all the way to 65535.
static long scaleU16(uint32_t raw12) {
  return (long)raw12 * 16 + (long)(raw12 >> 8);
}

// 💡 Read the light sensor on the same scale the screen and the threshold use.
long readLight() {
  return scaleU16(analogRead(LDR_PIN));
}

// 💡 Is the level inside the region that fires a tap?
//
//    One function for both polarities, so inverting cannot leave the trigger
//    and the re-arm disagreeing about which way round the test goes.
bool inFireRegion(long level) {
  return st.inverted ? (level < FIRE_LEVEL) : (level > FIRE_LEVEL);
}

// 💡 Has the level fallen far enough OUT of the fire region to re-arm?
bool clearOfFireRegion(long level) {
  return st.inverted ? (level > FIRE_LEVEL + FIRE_HYSTERESIS)
                     : (level < FIRE_LEVEL - FIRE_HYSTERESIS);
}

// 💡 Row 0: the live reading. Five digits, right-aligned, so the column does
//    not jump about as the number changes width.
void drawLevel(long level) {
  char line[OLED_COLS + 1];
  sprintf(line, "Light%11ld", level);
  cachedRow(ROW_LEVEL, shownLevel, line);
}

// 💡 Row 1: the same number as a 16-cell bar, because a bar answers "is the
//    threshold anywhere near the swing of this sensor" at a glance and five
//    digits do not.
void drawBar(long level) {
  int filled = (int)((level * OLED_COLS) / 65536L);
  if (filled < 0) filled = 0;
  if (filled > OLED_COLS) filled = OLED_COLS;
  if (filled == shownBar) return;

  oled.setTextXY(ROW_BAR, 0);
  for (int cell = 0; cell < OLED_COLS; cell++) {
    uint8_t column = (cell < filled) ? BAR_FULL : BAR_EMPTY;
    for (int i = 0; i < 8; i++) {
      oled.sendData(column);
    }
  }
  shownBar = filled;
}

// 💡 Row 2: which side of the threshold fires, and at what. The `<` or `>` IS
//    the inversion - press and hold the button and this character flips.
void drawFire() {
  char line[OLED_COLS + 1];
  sprintf(line, "Fire %c%10ld", st.inverted ? '<' : '>', FIRE_LEVEL);
  cachedRow(ROW_FIRE, shownFire, line);
}

// 🦖 Row 4: where the servo is. The letter is the x/y the sketch asks for, the
//    number is the angle that letter stands for.
void drawServo() {
  char line[OLED_COLS + 1];
  sprintf(line, "Servo %c %3d deg", st.angle == TAP_X ? 'X' : 'Y', st.angle);
  cachedCentre(ROW_SERVO, shownServo, line);
}

// 🦖 Row 5: both endpoints, always, so the moving number on row 4 has the two
//    numbers it is moving between sitting underneath it.
void drawXY() {
  char line[OLED_COLS + 1];
  sprintf(line, "X %3d    Y %3d", TAP_X, REST_Y);
  cachedCentre(ROW_XY, shownXY, line);
}

// 🔢 Row 7: the tap count, and whether the trigger is ready.
//
//    ARMED means a crossing will fire. WAIT means the level is still inside the
//    fire region from the last tap and has to leave it first - which is the
//    difference between this sketch and the vendor's flapping arm, so it earns
//    its five cells.
void drawFooter() {
  char line[OLED_COLS + 1];
  sprintf(line, "Taps %-6ld%5s", st.taps, st.armed ? "ARMED" : "WAIT");
  cachedRow(ROW_FOOTER, shownFooter, line);
}

// 🖥️ Everything that changes on its own.
void drawLive() {
  drawLevel(st.level);
  drawBar(st.level);
  drawFire();
  drawServo();
  drawXY();
  drawFooter();
}

// 🦖 Point the servo, by whichever path setup() found.
//
//    Every angle the sketch commands goes through here, so the V1/V2 question
//    is answered in exactly one place and the rest of the sketch is written as
//    if the board had only ever had one kind of servo.
void servoTo(int angle) {
  if (useI2CServo) {
    motor.servo(SERVO_CHANNEL, angle);
  } else {
    servoDirect.setAngle(angle);
  }
  st.angle = angle;
}

// 🎵 Sound the tune straight through, red LED lit for the notes.
//
//    This is also the tap's dwell: correct.json is 350 ms of blip, comfortably
//    longer than the 100 ms the arm needs to reach x, so the alert and the hold
//    are the same wait rather than two waits stacked. tapOnce() tops it up to
//    TAP_HOLD_MS anyway, so shortening the .json cannot quietly shorten the
//    travel time.
void playTapAlert() {
  for (int i = 0; i < tapTune.count(); i++) {
    const RingtoneNote& note = tapTune[i];
    if (note.freq == 0) {  // 🤫 A rest: silent, LED down
      noTone(BUZZER_PIN);
      digitalWrite(LED_PIN, LOW);
    } else {
      tone(BUZZER_PIN, note.freq);
      digitalWrite(LED_PIN, HIGH);
    }
    delay(note.ms);
  }
  noTone(BUZZER_PIN);
}

// 🦖 One tap: out to x, alert, back to y.
//
//    The red LED is on for the whole stroke rather than just the notes, so it
//    reads as "the arm is moving" - which is what GP7 is being asked to show.
//    playTapAlert() drops it between notes and this puts it back.
void tapOnce() {
  unsigned long start = millis();

  digitalWrite(LED_PIN, HIGH);
  servoTo(TAP_X);
  drawServo();

  playTapAlert();
  digitalWrite(LED_PIN, HIGH);

  // ⏱️ Unsigned subtraction is wrap-safe. Only waits if the tune came in under
  //    the travel time.
  while (millis() - start < TAP_HOLD_MS) {
    delay(1);
  }

  servoTo(REST_Y);
  digitalWrite(LED_PIN, LOW);

  st.taps++;
  drawServo();
  drawFooter();

  // ⏱️ Let the key come up. Two taps run together read as one long keypress,
  //    and the dinosaur does not jump twice.
  delay(TAP_RECOVER_MS);
}

// 🔘 Three short LED flashes and a rising blip: the polarity just changed.
//
//    Distinct from a tap on purpose - a tap is one blip and one stroke of the
//    arm, this is three flashes and no movement at all, so you never have to
//    wonder which of the button's two jobs you just did.
void confirmInvert() {
  for (int i = 0; i < 3; i++) {
    digitalWrite(LED_PIN, HIGH);
    tone(BUZZER_PIN, st.inverted ? 1319 : 988);
    delay(60);
    digitalWrite(LED_PIN, LOW);
    noTone(BUZZER_PIN);
    delay(60);
  }
}

// 🔘 THE BUTTON'S TWO JOBS.
//
//    Short press  - tap now, whatever the light is doing. Manual override.
//    Press & hold - invert the trigger: fire on dark instead of on light.
//
//    The hold fires the moment LONG_PRESS_MS is up rather than on release, so
//    the confirmation arrives while your finger is still down and you are not
//    holding a button wondering whether it registered. The release is then
//    swallowed, which is what stops one hold from also counting as a tap.
//
//    Returns with the button up either way.
void serviceButton() {
  if (digitalRead(BUTTON_PIN) != HIGH) return;  // 🔘 HIGH = pressed on this board

  delay(20);  // let the contact settle
  if (digitalRead(BUTTON_PIN) != HIGH) return;  // 🔘 a bounce, not a press

  unsigned long down = millis();
  bool inverted = false;

  while (digitalRead(BUTTON_PIN) == HIGH) {
    if (!inverted && millis() - down >= LONG_PRESS_MS) {
      inverted = true;
      st.inverted = !st.inverted;

      // 💡 Re-arm against the NEW polarity before anything can fire. A
      //    threshold that was just crossed one way is, by definition, on the
      //    wrong side of the other way round - without this, inverting would
      //    always throw a tap the instant the button came up.
      st.level = readLight();
      st.armed = clearOfFireRegion(st.level);

      drawFire();
      drawFooter();
      confirmInvert();
    }
    delay(10);
  }

  delay(30);  // let the contact settle

  if (!inverted) {
    tapOnce();  // 🔘 a short press: the manual tap
  }
}

// 💡 The light trigger, on the EDGE rather than the level.
//
//    The vendor loop tests the level and taps for as long as it holds, which in
//    a lit room is forever. A cactus is an EVENT: one crossing, one tap. So the
//    trigger disarms itself on firing and only re-arms once the level has come
//    back out of the region by FIRE_HYSTERESIS.
//
//    It also boots disarmed (setup() arms from the first reading), so a board
//    switched on in a bright room does not tap once before anyone is looking
//    and then sit there apparently dead.
void serviceLight() {
  if (st.armed) {
    if (inFireRegion(st.level)) {
      st.armed = false;
      drawFooter();
      tapOnce();
    }
  } else if (clearOfFireRegion(st.level)) {
    st.armed = true;
    drawFooter();
  }
}

// 🔍 Does anything answer at `addr`? A zero-length write is the cheapest
//    question on the bus: endTransmission() returns 0 only if a device ACKed
//    its address.
bool i2cPresent(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

void printStatus() {
  Serial.print("servo path: ");
  if (useI2CServo) {
    Serial.print("I2C motor driver 0x22, channel ");
    Serial.println(SERVO_CHANNEL);
  } else {
    Serial.print("direct PWM on GP");
    Serial.print(SERVO_GPIO);
    Serial.println(" (0x22 did not answer - V1 board?)");
  }

  Serial.print("servo x=");
  Serial.print(TAP_X);
  Serial.print(" y=");
  Serial.print(REST_Y);
  Serial.print(" | now ");
  Serial.print(st.angle);
  Serial.println(" deg");

  Serial.print("light ");
  Serial.print(st.level);
  Serial.print(" / 65535 | fire ");
  Serial.print(st.inverted ? "on DARK  <" : "on LIGHT >");
  Serial.print(FIRE_LEVEL);
  Serial.print(" | hysteresis ");
  Serial.print(FIRE_HYSTERESIS);
  Serial.print(" | ");
  Serial.println(st.armed ? "ARMED" : "waiting to re-arm");

  Serial.print("taps ");
  Serial.print(st.taps);
  Serial.print(" | alert: ");
  Serial.print(tapTune.title());
  Serial.print(", ");
  Serial.print(tapTune.count());
  Serial.println(" notes");

  Serial.print("button: short press = tap, hold ");
  Serial.print(LONG_PRESS_MS);
  Serial.println(" ms = invert");
}

// 🔍 Print the status the moment a host attaches.
//
//    Printing only from setup() loses the report to whoever was not yet
//    listening - and that is almost always the case, since the board boots long
//    before a serial monitor opens.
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

// ⛔ Show why we cannot run, then stop. Repeated over Serial once a second so a
//    host that attaches *after* the fault still sees it.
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

  pinMode(LDR_PIN, INPUT);
  pinMode(BUTTON_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  // 📏 12 bits is the ADC's native width, and scaleU16() widens it from there.
  //    The core defaults to 10-bit reads, which would put the same light level
  //    at a sixty-fourth of the number on screen.
  analogReadResolution(12);

  // 🔌 GP4/GP5 are this core's default Wire pins and both the OLED and the
  //    motor driver are on them, so no pin arguments are needed. oled.init()
  //    and motor.servo() each call Wire.begin() themselves; this line is here
  //    to keep the shared bus visible at the top of the sketch.
  Wire.begin();
  oled.init();
  oled.clearDisplay();
  forgetScreen();

  // 🔀 Ask the board which revision it is - see the comment at the top.
  useI2CServo = i2cPresent(MOTOR_I2C_ADDR);

  // 🛡️ Parse here, at boot - a malformed .json should surface now, not at the
  //    first tap with the arm already swinging.
  if (!tapTune.begin(CORRECT_JSON)) {
    halt("correct.json:", tapTune.error());
  }

  if (!useI2CServo) {
    servoDirect.begin();  // 🔀 V1 path only: claim GP22 for PWM
  }

  servoTo(REST_Y);

  // 💡 Arm from the FIRST reading rather than from a bare `true`. Booting armed
  //    in a room that is already inside the fire region would spend the first
  //    tap at power-on, before anyone is watching, and then sit there looking
  //    broken until the light changed twice.
  st.level = readLight();
  st.armed = clearOfFireRegion(st.level);

  centreRow(ROW_SERVO, useI2CServo ? "servo: I2C 0x22" : "servo: GP22 PWM");
  delay(1200);
  oled.clearDisplay();
  forgetScreen();
  drawLive();

  // 🔍 Give a host up to 1.5 s to attach before reporting. Headless this costs
  //    nothing measurable, because Serial stays false and the loop exits at
  //    once.
  unsigned long deadline = millis() + 1500;
  while (!Serial && (long)(deadline - millis()) > 0) {
    delay(10);
  }

  printStatus();
}

void loop() {
  pollHostReport();  // 🔍 Re-announce if a serial monitor just attached

  st.level = readLight();

  // 🔘 The button first, so a manual tap or an inversion is never queued behind
  //    a light trigger that is about to fire anyway.
  serviceButton();
  serviceLight();

  // 🖥️ Rate-limited: the screen and the servo share one I2C bus, and redrawing
  //    a five-digit number as fast as the ADC can produce it would put the
  //    servo command behind a queue of its own digits.
  static unsigned long lastDraw = 0;
  if (millis() - lastDraw >= SCREEN_MS) {  // ⏱️ wrap-safe
    lastDraw = millis();
    drawLive();
  }
}
