#include <Wire.h>
#include <Adafruit_NeoPixel.h>
#include "ACROBOTIC_SSD1306.h"

// 🔢 The longest tune here is the 12-note death jingle, and every Ringtone
//    carries a full array of RINGTONE_MAX_NOTES - which the header defaults to
//    64. Sizing it to the longest tune actually used hands most of that back.
//    If a longer .json is ever embedded, begin() says so in as many words
//    rather than silently truncating it.
#define RINGTONE_MAX_NOTES 12
#include "ringtones/ringtone.h"

// 🎵 The four tunes, embedded verbatim at compile time and parsed at boot - the
//    same shared ringtones/ that chapter 10 reads, through the same symlink.
//    The .json files are the only place these melodies are written down.
//
// ⚠️ #embed is a preprocessor directive, so these cannot be macros, and the
//    paths are relative to the *sketch* folder - "../" does NOT work under
//    arduino-cli, which compiles from a copied build directory. That is what
//    the `ringtones` symlink beside this file is for, and why the staging step
//    in README.md must keep `cp -rL`: without -L the symlink is copied as a
//    symlink, dangles one directory deeper, and the embed cannot resolve.
static const char WRONG_JSON[] = {
#embed "ringtones/wrong.json"
  , '\0'
};

static const char LOSE_A_LIFE_JSON[] = {
#embed "ringtones/mario_lose_a_life.json"
  , '\0'
};

static const char CORRECT_JSON[] = {
#embed "ringtones/correct.json"
  , '\0'
};

static const char ONE_UP_JSON[] = {
#embed "ringtones/one_up.json"
  , '\0'
};

Ringtone wrongTune, loseALifeTune, correctTune, oneUpTune;

// 🪡 THE THREE CONTACT PINS, and the one place the physical build changed.
//
//    The vendor course is a single bent wire on GP1: touch it anywhere and you
//    lose. There is no way to ask "did the ring reach the END of it", because
//    the whole length is one conductor at one potential - a pad spliced onto
//    either end would just be more GP1.
//
//    So the goal pads have to be their OWN conductors, electrically isolated
//    from the course. Three wires into three pulled-up inputs, one shared
//    ground through the player's ring:
//
//      GP1  - the course wire. LOW = you are touching it. Costs a heart.
//      GP14 - goal pad at end A. LOW = the ring is parked on A.
//      GP15 - goal pad at end B. LOW = the ring is parked on B.
//
//    See README.md for the build. The short version: leave a 2-3 mm air gap
//    between each end of the course wire and its pad, so the ring can slide off
//    the course onto the pad without the two ever conducting.
//
//    GP14/GP15 rather than any other free pins: they are broken out on the
//    Picoboard header (the ebook's HC-SR04 project wires a sensor to exactly
//    these two), they are adjacent so the two jumpers land side by side, and no
//    onboard peripheral wants them. GP21/GP22 are the motor driver's servo
//    pins and GP16-GP19 are the RFID SPI block, so both of those stay clear.
const int WIRE_PIN  = 1;   // 🪡 The course. LOW = touching = a heart gone
const int END_A_PIN = 14;  // 🏁 Goal pad, end A
const int END_B_PIN = 15;  // 🏁 Goal pad, end B

const int RGB_PIN    = 6;   // 🌈 The single WS2812
const int LED_PIN    = 7;   // 💡 Red LED
const int BUTTON_PIN = 10;  // 🔘 Reads HIGH when pressed
const int BUZZER_PIN = 20;  // 📢 Passive buzzer
const int POT_PIN    = 26;  // 🎛️ Speed/score knob, ADC0

Adafruit_NeoPixel neo(1, RGB_PIN, NEO_GRB + NEO_KHZ800);

// 🔌 All three contact pins are PULLED-UP INPUTS, not driven outputs.
//
//    The vendor sketch does `pinMode(1, OUTPUT); digitalWrite(1, HIGH);` and
//    then digitalRead()s that same pin. It does work on an RP2040 - the pad's
//    input synchroniser stays live in output mode, so GPIO_IN reports the
//    voltage actually on the pad - but what it reports is a driven pin losing a
//    fight against a dead short to ground, with the current limited by nothing
//    except the pad's own output transistor. Three of those would be three
//    shorts.
//
//    INPUT_PULLUP asks the same question through the internal ~50-80 kOhm
//    pull-up: touching ground costs tens of microamps, and LOW still means
//    "touching". The price is a high-impedance node on the end of bare wire,
//    which is an antenna - that is what CONTACT_MS is for, and if a board in a
//    noisy room still fires at nothing, a 10k from the pin to 3V3 stiffens the
//    node without changing a line of this sketch.

const int HEARTS = 6;  // ❤️ How many are drawn on screen

// 💔 Game over on the 5th heart lost, so the last heart - and the red LED that
//    goes with it - is what the game-over screen is showing. Set this to HEARTS
//    for six chances and an empty row at the end instead.
const int LIVES = 5;

// 🌈 Green down to red, indexed by hearts REMAINING minus one: the colour and
//    the heart count are the same number read two ways, so the LED cannot
//    disagree with the screen about how much trouble you are in.
//
//    Six hand-picked stops rather than a computed ramp, because an even
//    green->red interpolation spends its middle on a muddy olive. The green,
//    yellow, orange and red here are chapter 10's exact values; the 5-left and
//    2-left entries are the steps between.
static const uint8_t LIFE_COLOURS[HEARTS][3] = {
  {255,   0, 0},  // 1 left  🔴 red
  {255,  40, 0},  // 2 left     red-orange
  {255,  90, 0},  // 3 left  🟠 orange
  {255, 200, 0},  // 4 left  🟡 yellow
  {128, 255, 0},  // 5 left     yellow-green
  {  0, 255, 0},  // 6 left  🟢 green
};

// ⏱️ One minute to cross, on level 1. Every level after that is shorter by
//    whatever the knob asks for.
const unsigned long LEVEL_MS = 60000;

// 🛡️ Floor: the clock cannot be squeezed below this. Crossing a bent wire in
//    ten seconds is already a dare.
const unsigned long MIN_LEVEL_MS = 10000;

// 🎛️ The knob picks how hard each level-up bites: step 1 takes 10% off the
//    clock, step 10 asks for the whole 100%. Ten steps because a 0-65535 ADC on
//    a thumb-sized dial cannot be aimed any finer than that.
const int SPEED_STEPS = 10;

const long POINTS_START = 100;  // 🏆 What level 1 is worth, before compounding

// 🏆 Ceilings, both of them about not printing nonsense rather than about game
//    balance. At knob step 10 a level's worth DOUBLES every level-up, so a long
//    run compounds past a signed long in about twenty-four levels and wraps
//    negative; and the score field on row 0 is seven cells wide, because that
//    is what the hearts leave. Both saturate instead.
const long MAX_POINTS = 1000000L;
const long MAX_SHOWN_SCORE = 9999999L;

const int BUZZ_HZ = 220;  // 📢 Low and ugly on purpose - this is the punishment

// 🪡 How long a contact must hold, continuously, before it counts.
//
//    Pure noise rejection would want this long - induced mains hum on a
//    high-impedance node has a 16-20 ms period, so a 3 ms window could be
//    fooled by half a cycle of it. A feather-light brush would want it short.
//    6 ms sits where a real touch (a hand on a thick wire, tens of ms at least)
//    always clears it and a single glitch does not, and it errs towards letting
//    a brush go rather than taking a heart for nothing.
const unsigned long CONTACT_MS = 6;

// 🪡 ...and how long the course must be CLEAR again before the next touch can
//    cost a second heart. Without this, one slow drag along the wire is a dozen
//    contacts as the loop chatters, and five hearts vanish in a second.
const unsigned long RELEASE_MS = 80;

const unsigned long POLL_MS = 1;      // 🪡 Contact sampling period
const unsigned long SCREEN_MS = 100;  // ⏱️ Clock/knob redraw period

const int OLED_COLS = 16;  // 🖨️ 128 px / 8 px per character

// 🖥️ Rows, not pixels: this driver addresses 8-pixel pages. The level and score
//    share row 0 with the hearts, in the ten cells the hearts leave free.
const uint8_t ROW_HEARTS = 0;
const uint8_t ROW_CLOCK  = 2;
const uint8_t ROW_TARGET = 3;
const uint8_t ROW_STATUS = 5;
const uint8_t ROW_KNOB   = 7;

// ❤️ The hearts, as custom 8x8 glyphs - the same trick chapter 10 uses, and for
//    the same reason: this driver is character-based, with no framebuffer to
//    poke pixels into, but sendData() pushes one raw column byte at the cursor,
//    which is exactly enough for a glyph the font does not carry. Eight bytes,
//    one per pixel column, LSB at the TOP.
//
//    A spent heart becomes an outline rather than vanishing, so all six slots
//    stay on screen and the gap between where you started and where you are is
//    the thing you read.
static const uint8_t HEART_FULL[8] = {0x06, 0x0F, 0x1F, 0x3E, 0x1F, 0x0F, 0x06, 0x00};
static const uint8_t HEART_LOST[8] = {0x06, 0x09, 0x11, 0x22, 0x11, 0x09, 0x06, 0x00};

// 🎮 One run's whole state, in one place so playLevel() and levelUp() cannot
//    hold different opinions about it.
struct Game {
  int  lost;              // 💔 Hearts spent, to LIVES
  long score;             // 🏆 Running total
  int  level;             // 🪜 1-based
  unsigned long limit;    // ⏱️ This level's budget, in ms
  long points;            // 🏆 What THIS level pays at full speed
  int  target;            // 🏁 END_A_PIN or END_B_PIN - the end to reach
};

// 🏁 How a level ended.
enum LevelResult { CLEARED, TIMED_OUT, OUT_OF_HEARTS };

// 🖊️ What is currently on the glass. ACROBOTIC_SSD1306 has no framebuffer, so
//    every putString() is I2C traffic - and this sketch polls three pins every
//    millisecond. Each field is pushed only when its rendered text changes.
static char shownHud[OLED_COLS + 1];
static char shownClock[OLED_COLS + 1];
static char shownTarget[OLED_COLS + 1];
static char shownStatus[OLED_COLS + 1];
static char shownKnob[OLED_COLS + 1];
static int  shownHearts = -1;

// 🖊️ Drop the cache, so the next draw of each field is unconditional. Called
//    after every clearDisplay() - the glass is blank but the cache would still
//    claim the old text is up there, and any field that happened to be
//    unchanged would never be redrawn.
//
//    The empty string is the sentinel: every field below is at least one
//    character wide, so a cleared cache can never match what comes next.
void forgetScreen() {
  shownHud[0] = '\0';
  shownClock[0] = '\0';
  shownTarget[0] = '\0';
  shownStatus[0] = '\0';
  shownKnob[0] = '\0';
  shownHearts = -1;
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

// 🖨️ One cached row, centred - skipped entirely if the text has not changed.
void centreCached(uint8_t row, char* cache, const char* text) {
  if (strcmp(text, cache) == 0) return;  // 🤫 unchanged: stay off the bus
  centreRow(row, text);
  strncpy(cache, text, OLED_COLS);
  cache[OLED_COLS] = '\0';
}

// ❤️ Blit one heart into cell (row, col) - filled if full, outlined if spent.
void drawHeart(uint8_t row, uint8_t col, bool full) {
  const uint8_t* glyph = full ? HEART_FULL : HEART_LOST;
  oled.setTextXY(row, col);
  for (uint8_t i = 0; i < 8; i++) {
    oled.sendData(glyph[i]);
  }
}

// ❤️ The heart row, cells 0..5.
void drawHearts(int hearts) {
  if (hearts == shownHearts) return;
  for (int i = 0; i < HEARTS; i++) {
    drawHeart(ROW_HEARTS, i, i < hearts);
  }
  shownHearts = hearts;
}

// 🖥️ Row 0: the hearts, then level and score right of them.
//
//    The level/score block is written at (0,6) directly rather than through
//    writeRow(), which pads the whole row and would wipe the hearts sitting to
//    its left. Ten cells, so "L" + 2 + 7 digits exactly fills it.
void drawHud(const Game& g) {
  drawHearts(HEARTS - g.lost);

  char line[OLED_COLS + 1];
  sprintf(line, "L%-2d%7ld", g.level,
          g.score > MAX_SHOWN_SCORE ? MAX_SHOWN_SCORE : g.score);
  if (strcmp(line, shownHud) == 0) return;

  oled.setTextXY(ROW_HEARTS, 6);
  oled.putString(line);
  strcpy(shownHud, line);
}

// ⏱️ The countdown, to a tenth. Never below zero: `remaining` is computed from
//    unsigned subtraction by the caller, which would wrap rather than go
//    negative if the budget were already spent.
void drawClock(unsigned long remaining) {
  char line[OLED_COLS + 1];
  sprintf(line, "%2lu.%1lu s left", remaining / 1000, (remaining % 1000) / 100);
  centreCached(ROW_CLOCK, shownClock, line);
}

// 🏁 Which end to head for. The whole point of the two goal pins: the target
//    alternates every level, so a cleared level leaves you standing at the
//    start of the next one and there is no walking back.
void drawTarget(int target) {
  centreCached(ROW_TARGET, shownTarget, target == END_A_PIN ? "--> END A" : "--> END B");
}

void drawStatus(const char* text) {
  centreCached(ROW_STATUS, shownStatus, text);
}

// 📏 Scale a native 12-bit ADC reading to 0-65535 the way MicroPython's
//    machine.ADC.read_u16() does on the rp2 port: raw * 16 + (raw >> 8).
//
//    This matters for parity. Arduino's analogRead() defaults to 10 bits, and
//    even analogReadResolution(16) only shifts left (4095 << 4 = 65520), so it
//    never reaches full scale. MicroPython's extra `+ (raw >> 8)` term carries
//    4095 all the way to 65535 - and without that, knob step 10 would be
//    unreachable here while a MicroPython port reached it fine.
static long scaleU16(uint32_t raw12) {
  return (long)raw12 * 16 + (long)(raw12 >> 8);
}

// 🎛️ Knob -> 1..10, how much a level-up takes off the clock.
//
//    The /65536 is deliberate rather than /65535: it divides the dial into ten
//    equal bands, where 65535 would make step 10 a single raw value wide and
//    effectively unreachable.
//
//    Read fresh at every level-up and every redraw, so turning the dial
//    mid-level takes effect on the next level instead of at the next reset.
int speedStep() {
  return (int)(scaleU16(analogRead(POT_PIN)) * SPEED_STEPS / 65536L) + 1;
}

// 🎛️ The knob as the percentage a level-up takes off the clock - and adds to
//    the pay: 10, 20 ... 100.
int speedBoostPct() {
  return speedStep() * (100 / SPEED_STEPS);
}

// 🎛️ The knob on screen beside what it changes, so turning the dial mid-level
//    is something you can see rather than a hidden setting.
void drawKnob() {
  char line[OLED_COLS + 1];
  sprintf(line, "Next +%d%%", speedBoostPct());
  centreCached(ROW_KNOB, shownKnob, line);
}

// 🌈 The RGB to match the hearts left. Clamped rather than trusted: this is
//    indexed arithmetic feeding a fixed table, and the one place it could go
//    out of range (hearts 0, if LIVES is ever raised to HEARTS) would read off
//    the end of LIFE_COLOURS.
void setLifeColour(int hearts) {
  int i = hearts - 1;
  if (i < 0) i = 0;
  if (i >= HEARTS) i = HEARTS - 1;
  neo.setPixelColor(0, LIFE_COLOURS[i][0], LIFE_COLOURS[i][1], LIFE_COLOURS[i][2]);
  neo.show();
}

// 🔇 Buzzer off, both LEDs off.
void lightsOff() {
  noTone(BUZZER_PIN);
  digitalWrite(LED_PIN, LOW);
  neo.setPixelColor(0, 0, 0, 0);
  neo.show();
}

// 🪡 Is this pin grounded right now?
bool grounded(int pin) {
  return digitalRead(pin) == LOW;
}

// 🪡 Does this pin HOLD low for CONTACT_MS? Continuous, not a majority: a real
//    contact is a hard short to ground that stays shorted, so demanding every
//    sample throws out single glitches without ever rejecting a genuine hold.
bool groundedHolds(int pin) {
  unsigned long start = millis();
  while (millis() - start < CONTACT_MS) {  // ⏱️ Unsigned subtraction is wrap-safe
    if (!grounded(pin)) return false;
    delay(POLL_MS);
  }
  return true;
}

// 🎵 Sound a tune straight through. Chapter 10's signature, flag for flag, and
//    the two flags are mutually exclusive in practice for a reason.
//
//    flickLed blinks the RED LED once per NOTE, which is why wrong.json is
//    written as two notes around a rest: the note count IS the flick count, so
//    the "flicks twice" lives in the tune rather than in a magic 2 down here.
//
//    useColour drives the WS2812 from each note's palette colour instead - the
//    game-over light show, exactly as chapter 10 plays it.
//
// ⚠️ Do NOT set both. A full-brightness red LED 10 mm from a WS2812 running at
//    brightness 77 simply drowns it: the colours are still being written, but
//    all anyone sees is the red one blinking. That is why chapter 10 passes
//    flickLed=false for the death jingle, and why this chapter has to as well.
void play(const Ringtone& tune, bool flickLed = false, bool useColour = false) {
  for (int i = 0; i < tune.count(); i++) {
    const RingtoneNote& note = tune[i];

    if (note.freq == 0) {  // 🤫 A rest: silent, and both lights down
      noTone(BUZZER_PIN);
      digitalWrite(LED_PIN, LOW);
      if (useColour) {
        neo.setPixelColor(0, 0, 0, 0);
        neo.show();
      }
    } else {
      tone(BUZZER_PIN, note.freq);
      if (flickLed) {
        digitalWrite(LED_PIN, HIGH);
      }
      if (useColour) {
        neo.setPixelColor(0, note.r, note.g, note.b);
        neo.show();
      }
    }
    delay(note.ms);
  }
  noTone(BUZZER_PIN);
  digitalWrite(LED_PIN, LOW);
}

// 🔘 Block until the button goes down and comes back up.
//
//    The first loop throws away a press that is already down. That is what
//    makes the retry deliberate: a button held through the death jingle cannot
//    roll straight into a new game before you have read your score.
void waitForPress() {
  while (digitalRead(BUTTON_PIN) == HIGH) {
    delay(10);
  }
  while (digitalRead(BUTTON_PIN) == LOW) {
    delay(10);
  }
  while (digitalRead(BUTTON_PIN) == HIGH) {
    delay(10);
  }
  delay(30);  // let the contact settle
}

// 🪡 Hold until the ring is off the COURSE wire.
//
//    Only needed after a timeout: a player who has run out of clock often just
//    leaves the ring resting on the wire, and restarting the level there would
//    spend the next heart on a touch that happened before the new clock
//    existed - and then the one after that, and so on.
void waitForClear() {
  if (!grounded(WIRE_PIN)) return;

  oled.clearDisplay();
  forgetScreen();
  centreRow(2, "RING IS ON");
  centreRow(3, "THE WIRE");
  centreRow(5, "Lift it off");

  // 🔴 Blinks at 240 ms but POLLS every millisecond, so lifting off is
  //    answered at once rather than at the end of whichever half-blink is
  //    running.
  bool on = false;
  unsigned long lastFlip = 0;
  while (grounded(WIRE_PIN)) {
    if (millis() - lastFlip >= 240) {
      lastFlip = millis();
      on = !on;
      neo.setPixelColor(0, on ? 255 : 0, 0, 0);
      neo.show();
    }
    delay(POLL_MS);
  }

  oled.clearDisplay();
  forgetScreen();
}

// 🏁 Park the ring on end A to arm the run.
//
//    Level 1 could just as well have been declared to start at A and trusted to
//    - but then a player holding the ring at the wrong end would find level 1
//    already complete the moment the clock started. Asking the pad itself means
//    the game KNOWS where the ring is before it starts counting, and it doubles
//    as a wiring check: if GP14 is not connected, this screen never clears.
void armAtStart() {
  oled.clearDisplay();
  forgetScreen();
  centreRow(1, "PUT THE RING");
  centreRow(2, "ON END A");
  centreRow(5, "...to start");

  // 🟢 Ready, waiting for you - blinking at 300 ms but polling the pad every
  //    millisecond, so parking the ring arms the run immediately.
  bool on = false;
  unsigned long lastFlip = 0;
  while (!(grounded(END_A_PIN) && groundedHolds(END_A_PIN))) {
    if (millis() - lastFlip >= 300) {
      lastFlip = millis();
      on = !on;
      neo.setPixelColor(0, 0, on ? 255 : 0, 0);
      neo.show();
    }
    delay(POLL_MS);
  }

  oled.clearDisplay();
  forgetScreen();
}

// 💥 One touch on the course. The heart and the LIFE COLOUR go first, so the
//    screen is already telling the truth about how much trouble you are in
//    before wrong.json starts - then the two low beats, and then, if the ring
//    is STILL on the wire, a flat buzz for as long as that lasts.
//
//    That ordering is the whole feel of the chapter: the jingle is the penalty,
//    fixed and unmissable, and the flat tone afterwards is the live state of the
//    wire. Running the jingle only while contact happened to last would cut it
//    off on a quick brush.
//
//    The level clock keeps running throughout, jingle included - a touch costs
//    a heart AND the seconds it takes to recover from it.
//
//    holdWhileTouching is false for the touch that ends the game: there is no
//    second touch left to debounce against, so gameOver() takes the screen as
//    soon as the beats finish rather than waiting for a player who has already
//    lost to lift off.
void zap(const Game& g, bool holdWhileTouching) {
  drawHud(g);
  setLifeColour(HEARTS - g.lost);
  drawStatus("TOUCH!");

  // 💡 flickLed, not useColour: the red LED carries the penalty here, and the
  //    WS2812 is left holding the lives gauge the line above just set.
  play(wrongTune, true);

  if (!holdWhileTouching) return;

  // 🪡 Hold here until the course has been clear for RELEASE_MS, so the next
  //    touch is a new mistake rather than the tail of this one.
  bool clear = false;
  bool buzzing = false;
  unsigned long clearSince = 0;

  for (;;) {
    if (grounded(WIRE_PIN)) {
      clear = false;  // 🪡 Chatter restarts the clear window
      if (!buzzing) {
        buzzing = true;
        tone(BUZZER_PIN, BUZZ_HZ);
        digitalWrite(LED_PIN, HIGH);
      }
    } else {
      if (buzzing) {
        buzzing = false;
        noTone(BUZZER_PIN);
        digitalWrite(LED_PIN, LOW);
      }
      if (!clear) {
        clear = true;
        clearSince = millis();
      } else if (millis() - clearSince >= RELEASE_MS) {
        break;
      }
    }
    delay(POLL_MS);
  }

  noTone(BUZZER_PIN);
  digitalWrite(LED_PIN, LOW);
  drawStatus("GO!");
}

// 🏆 What a cleared level pays: half for finishing it at all, half for the
//    clock you left on the table. So a level cleared with 90% of the minute
//    still showing pays 95% of its worth, and one scraped in on the buzzer pays
//    half - never nothing, because getting across at all is the hard part.
//
//    The +199 rounds up, so a fast clear can never be quietly truncated into
//    the same figure as a slow one.
long award(long points, unsigned long remaining, unsigned long limit) {
  if (limit == 0) return points;  // 🛡️ Cannot happen: MIN_LEVEL_MS is the floor
  if (remaining > limit) remaining = limit;
  long pct = (long)(remaining * 100UL / limit);
  return (points * (100 + pct) + 199) / 200;
}

// 🎮 One level: cross to g.target before the clock runs out.
//
//    On CLEARED, *remaining is the clock left at the moment the pad answered -
//    which is what the award is paid on, so it has to be read here rather than
//    recomputed after the fanfare.
LevelResult playLevel(Game& g, unsigned long* remaining) {
  oled.clearDisplay();
  forgetScreen();
  drawHud(g);
  drawTarget(g.target);
  drawStatus("GO!");
  drawKnob();
  setLifeColour(HEARTS - g.lost);

  unsigned long start = millis();
  unsigned long lastDraw = 0;

  for (;;) {
    // ⏱️ One millis() for both the budget check and the redraw throttle. Two
    //    reads could straddle a tick and hand drawClock() a `used` the check
    //    above had already cleared.
    unsigned long now = millis();
    unsigned long used = now - start;

    if (used >= g.limit) {
      *remaining = 0;
      return TIMED_OUT;
    }

    if (now - lastDraw >= SCREEN_MS) {
      lastDraw = now;
      drawClock(g.limit - used);
      drawKnob();  // 🎛️ Live, so the dial can be set during a level
    }

    // 🏁 The GOAL is checked before the course, and that order is load-bearing.
    //    The pad sits millimetres from the end of the wire, so a ring arriving
    //    at it very often bridges both at once - and arriving must beat
    //    touching, or finishing a level would cost a heart more often than not.
    if (grounded(g.target) && groundedHolds(g.target)) {
      // ⏱️ Re-read rather than reuse `used`: groundedHolds() just blocked for 6 ms,
      //    and a pad confirmed in the last few milliseconds of the budget would
      //    otherwise wrap this unsigned subtraction into a vast "spare".
      unsigned long spent = millis() - start;
      *remaining = spent >= g.limit ? 0 : g.limit - spent;
      return CLEARED;
    }

    // 🪡 grounded() first, so the common case - nothing happening - costs one
    //    digitalRead and never the 6 ms that groundedHolds() blocks for.
    if (grounded(WIRE_PIN) && groundedHolds(WIRE_PIN)) {
      g.lost++;

      Serial.print("touch ");
      Serial.print(g.lost);
      Serial.print(" of ");
      Serial.print(LIVES);
      Serial.print(" on level ");
      Serial.println(g.level);

      bool dead = g.lost >= LIVES;
      zap(g, !dead);
      if (dead) {
        *remaining = 0;
        return OUT_OF_HEARTS;
      }
    }

    delay(POLL_MS);
  }
}

// 🪜 Pay for the level just cleared, then make the next one harder.
void levelUp(Game& g, unsigned long remaining) {
  long paid = award(g.points, remaining, g.limit);
  g.score += paid;

  oled.clearDisplay();
  forgetScreen();
  centreRow(1, "END REACHED!");

  char line[OLED_COLS + 1];
  sprintf(line, "+%ld", paid);
  centreRow(3, line);
  sprintf(line, "%lu.%lu s spare", remaining / 1000, (remaining % 1000) / 100);
  centreRow(4, line);

  drawHud(g);  // 🏆 the new score, before the chime
  play(correctTune);

  // 🎛️ ONE knob reading, driving both the pace and the pay. Read twice and a
  //    dial moving between the two calls could shorten the clock by 20% while
  //    paying for 30%.
  int boost = speedBoostPct();

  // 🏃 The clock shortens by what the knob asks, compounding - so the game
  //    keeps leaning on you instead of settling at one harder speed. The 1-UP
  //    marks it because it CLIMBS: a falling number reads as losing something,
  //    which is the wrong thing to hear for a reward. Gated on being above the
  //    floor, since once there nothing changes and a sound meaning "that got
  //    faster" should stay honest.
  //
  //    At step 10 the arithmetic is `limit * 0 / 100` - a 100% cut straight to
  //    the floor on the first level-up. That is the top of the dial doing
  //    exactly what it says.
  if (g.limit > MIN_LEVEL_MS) {
    g.limit = g.limit * (100 - boost) / 100;
    if (g.limit < MIN_LEVEL_MS) {
      g.limit = MIN_LEVEL_MS;
    }
    play(oneUpTune);
  }

  // 🏆 ...and the pay climbs by that SAME ratio, so a level that demanded twice
  //    the speed is worth twice as much. Compounds off the previous level
  //    rather than off level 1. The +99 rounds UP, so a small boost can never
  //    be swallowed: 100 at +10% must become 110.
  //
  //    NOT gated on the floor above. At knob steps 7-10 the clock is pinned
  //    from the first level-up onwards, and freezing the pay there too would
  //    turn the whole top of the dial into one level-up followed by a flat
  //    grind.
  g.points = (g.points * (100 + boost) + 99) / 100;
  if (g.points > MAX_POINTS) {
    g.points = MAX_POINTS;  // 🛡️ See MAX_POINTS: a doubling run would wrap
  }

  g.level++;

  // 🏁 ...and the far end becomes the near one. This is why there are two pins:
  //    you finish every level standing where the next one starts.
  g.target = (g.target == END_A_PIN) ? END_B_PIN : END_A_PIN;

  Serial.print("level cleared, +");
  Serial.print(paid);
  Serial.print(" -> score ");
  Serial.print(g.score);
  Serial.print(" | next: level ");
  Serial.print(g.level);
  Serial.print(", ");
  Serial.print(g.limit);
  Serial.print(" ms, worth ");
  Serial.print(g.points);
  Serial.print(", to ");
  Serial.println(g.target == END_A_PIN ? "END A" : "END B");

  delay(900);  // 🎬 Long enough to read the payout
}

// ⌛ The clock beat you. Costs a heart exactly like a touch does - letting a
//    stalled level cost nothing would make the timer decoration - and then the
//    SAME level starts over, same target, from wherever you got stuck.
void timedOut(Game& g) {
  g.lost++;

  drawHud(g);
  setLifeColour(HEARTS - g.lost);
  drawStatus("TIME UP!");
  drawClock(0);

  Serial.print("timed out on level ");
  Serial.print(g.level);
  Serial.print(" - heart ");
  Serial.print(g.lost);
  Serial.print(" of ");
  Serial.println(LIVES);

  play(wrongTune, true);  // 💡 Same red-LED penalty a touch gets
  delay(600);
}

// 💀 The final score, the death jingle with the light show, then wait for a
//    press to play again.
//
//    mario_lose_a_life.json runs on plain delays rather than anything the wire
//    can interrupt, so it always plays out whole - and it drives the WS2812
//    from its own palette, the way chapter 10's game-over does. The lives gauge
//    has nothing left to report, so the LED is free to put on a show. It
//    settles back to red afterwards, under the one heart left on screen.
void gameOver(const Game& g) {
  oled.clearDisplay();
  forgetScreen();

  drawHearts(HEARTS - g.lost);
  centreRow(2, "GAME OVER");

  char line[OLED_COLS + 1];
  sprintf(line, "Score %ld", g.score);
  centreRow(4, line);
  sprintf(line, "Level %d", g.level);
  centreRow(5, line);
  centreRow(7, "Press to retry");

  Serial.print("GAME OVER - score ");
  Serial.print(g.score);
  Serial.print(" on level ");
  Serial.println(g.level);

  // 🌈 The light show: red LED dark, WS2812 taking its colour from every note
  //    of mario_lose_a_life.json's palette. Chapter 10's call, argument for
  //    argument - see the warning on play() for why the red LED must stay out
  //    of it.
  play(loseALifeTune, false, true);
  setLifeColour(HEARTS - g.lost);  // 🔴 ...then settle on red under the last heart
  waitForPress();
  lightsOff();
}

// 🎬 Title screen, the rules, and a live readout of the knob.
//
//    The knob line is polled rather than drawn once, so the dial can be set
//    while this is up and the first level-up is not a surprise. Redrawn only
//    when the step actually changes - every write here is I2C traffic, and
//    redrawing every poll would flicker.
void intro() {
  oled.clearDisplay();
  forgetScreen();

  centreRow(1, "BUZZ WIRE GAME");
  centreRow(3, "Cross to the");

  char line[OLED_COLS + 1];
  sprintf(line, "far end in %lus", LEVEL_MS / 1000);
  centreRow(4, line);
  centreRow(6, "Press to start");

  drawHearts(HEARTS);
  setLifeColour(HEARTS);
  digitalWrite(LED_PIN, LOW);

  // 🔘 Throw away a press that is already down, then wait for a fresh one -
  //    the same deliberate-retry rule waitForPress() follows, with the knob
  //    readout kept live in the middle of it.
  while (digitalRead(BUTTON_PIN) == HIGH) {
    delay(10);
  }
  while (digitalRead(BUTTON_PIN) == LOW) {
    drawKnob();
    delay(30);
  }
  while (digitalRead(BUTTON_PIN) == HIGH) {
    delay(10);
  }
  delay(30);
}

// 🎮 One whole run: arm at end A, then levels until the hearts are gone.
Game playRun() {
  Game g;
  g.lost = 0;
  g.score = 0;
  g.level = 1;
  g.limit = LEVEL_MS;
  g.points = POINTS_START;
  g.target = END_B_PIN;  // 🏁 Armed at A, so the first crossing is A -> B

  armAtStart();

  while (g.lost < LIVES) {
    unsigned long remaining = 0;
    LevelResult result = playLevel(g, &remaining);

    if (result == CLEARED) {
      levelUp(g, remaining);
    } else if (result == TIMED_OUT) {
      timedOut(g);
      if (g.lost < LIVES) {
        waitForClear();  // 🪡 ...before the replacement clock starts
      }
    }
    // 🏁 OUT_OF_HEARTS falls through: the while condition ends the run.
  }

  return g;
}

// 🔍 Report the wiring the sketch is assuming, and the live state of all three
//    contact pins.
//
//    This is the only way to tell a healthy build from one where a jumper fell
//    out. An open INPUT_PULLUP reads HIGH, which is exactly what "not touching"
//    reads - so a missing GP1 looks like a flawless player, and a missing
//    GP14/GP15 looks like an unwinnable level. Touch the ring to each of the
//    three in turn and watch this flip; that is the whole acceptance test.
void printStatus() {
  Serial.print("wire GP");
  Serial.print(WIRE_PIN);
  Serial.print(": ");
  Serial.print(grounded(WIRE_PIN) ? "TOUCHING" : "clear");
  Serial.print(" | end A GP");
  Serial.print(END_A_PIN);
  Serial.print(": ");
  Serial.print(grounded(END_A_PIN) ? "TOUCHING" : "clear");
  Serial.print(" | end B GP");
  Serial.print(END_B_PIN);
  Serial.print(": ");
  Serial.println(grounded(END_B_PIN) ? "TOUCHING" : "clear");

  Serial.print("hearts ");
  Serial.print(HEARTS);
  Serial.print(", lives ");
  Serial.print(LIVES);
  Serial.print(", level 1 = ");
  Serial.print(LEVEL_MS);
  Serial.print(" ms worth ");
  Serial.println(POINTS_START);

  Serial.print("knob raw ");
  Serial.print(scaleU16(analogRead(POT_PIN)));
  Serial.print(" | step ");
  Serial.print(speedStep());
  Serial.print(" | next level +");
  Serial.print(speedBoostPct());
  Serial.println("%");

  Serial.print("tunes: wrong ");
  Serial.print(wrongTune.count());
  Serial.print(" / lose-a-life ");
  Serial.print(loseALifeTune.count());
  Serial.print(" / correct ");
  Serial.print(correctTune.count());
  Serial.print(" / 1-up ");
  Serial.print(oneUpTune.count());
  Serial.println(" notes");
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

// ⛔ Show why we cannot run, then stop. A game that silently plays no sound is
//    worse than a dead screen, and this one's whole feedback loop is the
//    buzzer. Repeated over Serial once a second so a host that attaches *after*
//    the fault still sees it.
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

  // 🔌 The three contact pins, all pulled up - see the comment at the top for
  //    why these are inputs rather than driven outputs.
  pinMode(WIRE_PIN, INPUT_PULLUP);
  pinMode(END_A_PIN, INPUT_PULLUP);
  pinMode(END_B_PIN, INPUT_PULLUP);

  pinMode(BUTTON_PIN, INPUT);
  pinMode(POT_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  // 📏 12 bits is the ADC's native width, and scaleU16() widens it from there.
  //    The core defaults to 10-bit reads, which would put the same knob
  //    position in a different step.
  analogReadResolution(12);

  // 🔌 GP4/GP5 are this core's default Wire pins and the OLED is on them, so
  //    no arguments are needed. oled.init() calls Wire.begin() itself; this
  //    line is here to keep the shared bus visible at the top of the sketch.
  Wire.begin();
  oled.init();
  oled.clearDisplay();

  neo.begin();
  neo.setBrightness(77);  // 🌈 0.3 of 255, the brightness the other chapters use
  lightsOff();
  forgetScreen();

  // 🔍 Give a host up to 1.5 s to attach before reporting. Headless this costs
  //    nothing measurable, because Serial stays false and the loop exits at
  //    once.
  unsigned long deadline = millis() + 1500;
  while (!Serial && (long)(deadline - millis()) > 0) {
    delay(10);
  }

  // 🛡️ Parse all four here, at boot - a malformed .json should surface now, not
  //    at the first touch with the player already mid-run.
  if (!wrongTune.begin(WRONG_JSON)) {
    halt("wrong.json:", wrongTune.error());
  }
  if (!loseALifeTune.begin(LOSE_A_LIFE_JSON)) {
    halt("lose_a_life:", loseALifeTune.error());
  }
  if (!correctTune.begin(CORRECT_JSON)) {
    halt("correct.json:", correctTune.error());
  }
  if (!oneUpTune.begin(ONE_UP_JSON)) {
    halt("one_up.json:", oneUpTune.error());
  }

  printStatus();
}

// 🔁 One pass of loop() is one whole run: title, levels, score, wait for the
//    button.
void loop() {
  pollHostReport();  // 🔍 Re-announce if a serial monitor just attached
  intro();
  Game g = playRun();
  gameOver(g);
}
