#include <Wire.h>
#include <Adafruit_NeoPixel.h>
#include "ACROBOTIC_SSD1306.h"

// 🔢 The longest tune used here is the 12-note death jingle. Every Ringtone
//    carries a full array of RINGTONE_MAX_NOTES (the header defaults to 64), so
//    sizing it to the longest tune hands most of that RAM back. A longer .json
//    makes begin() fail loudly rather than truncate.
#define RINGTONE_MAX_NOTES 12
#include "ringtones/ringtone.h"

// 🎵 The four tunes, embedded verbatim at compile time and parsed at boot -
//    the same .json files chapters 10, 13 and 14 use.
//
// ⚠️ #embed is a preprocessor directive, so these cannot be macros, and the
//    paths are relative to the *sketch* folder. Stage with `cp -rL` (README.md)
//    so a `ringtones` symlink is copied as real files.
static const char CORRECT_JSON[] = {
#embed "ringtones/correct.json"
  , '\0'
};

static const char WRONG_JSON[] = {
#embed "ringtones/wrong.json"
  , '\0'
};

static const char ONE_UP_JSON[] = {
#embed "ringtones/one_up.json"
  , '\0'
};

static const char LOSE_A_LIFE_JSON[] = {
#embed "ringtones/mario_lose_a_life.json"
  , '\0'
};

Ringtone correctTune, wrongTune, oneUpTune, loseALifeTune;

const int RGB_PIN    = 6;   // 🌈 The single WS2812 - shows the lives left
const int LED_PIN    = 7;   // 💡 Red LED - flicks on a lost life
const int BUTTON_PIN = 10;  // 🔘 Reads HIGH when pressed
const int BUZZER_PIN = 20;  // 📢 Passive buzzer
const int POT_PIN    = 26;  // 🎛️ Speed/score knob, ADC0
const int LDR_PIN    = 27;  // 🌗 Light sensor, ADC1

Adafruit_NeoPixel neo(1, RGB_PIN, NEO_GRB + NEO_KHZ800);

const int HEARTS = 6;  // ❤️ How many are drawn on screen

// 💔 Game over on the 5th heart lost, so the last heart - and the red RGB
//    that goes with it - is still showing when the jingle plays. Chapters 10
//    and 13 do the same. Set this to HEARTS to play all six out instead.
const int LIVES = 5;

// 🌈 Green down to red, indexed by hearts REMAINING minus one: the colour and
//    the heart count are the same number read two ways, so the LED cannot
//    disagree with the screen. Chapter 13's exact table.
static const uint8_t LIFE_COLOURS[HEARTS][3] = {
  {255,   0, 0},  // 1 left  🔴 red
  {255,  40, 0},  // 2 left     red-orange
  {255,  90, 0},  // 3 left  🟠 orange
  {255, 200, 0},  // 4 left  🟡 yellow
  {128, 255, 0},  // 5 left     yellow-green
  {  0, 255, 0},  // 6 left  🟢 green
};

// ⏱️ The vendor game gives you 2 s per word; that is level 1 here. Every level
//    after that is shorter by whatever the knob asks for.
const unsigned long ROUND_MS = 2000;

// 🛡️ Floor: a hand has to physically move over (or off) the sensor, and below
//    ~0.6 s that stops being a reaction test and becomes a coin toss.
const unsigned long MIN_ROUND_MS = 600;

const int SPEEDUP_EVERY = 5;  // 🏃 Right answers per level

// 🎛️ The knob picks how hard each level-up bites: step 1 takes 10% off the
//    round, step 10 asks for the full 100% (which lands on the floor). Ten
//    steps, because a thumb-sized dial cannot be aimed any finer.
const int SPEED_STEPS = 10;

const long POINTS_START = 10;  // 🏆 What a right answer pays on level 1

// 🏆 Ceilings against overflow and against printing more digits than the
//    row has room for - at knob step 10 the pay doubles every level.
const long MAX_POINTS = 1000000L;
const long MAX_SCORE  = 999999999L;  // 9 digits: what row 0 leaves after the hearts

const unsigned long GAP_MS = 300;  // 🌑 Blank pause between words, so two
                                   //    NIGHTs in a row read as two rounds

// 🌗 THE NIGHT/DAY THRESHOLD - calibrated, not hard-coded.
//
//    The vendor sketch tests `analogRead(27) > 200` on a 10-bit scale. On this
//    board the reading RISES as light falls (chapter 3 turns its lights on
//    above a threshold, and the vendor NIGHT here is the high side too), but
//    where "covered" lands depends entirely on the room: a fixed 200 is pitch
//    dark in one classroom and daylight in another.
//
//    So the title screen keeps a running average of the uncovered sensor, and
//    the moment START is pressed that becomes DAY. NIGHT is anything more than
//    NIGHT_PCT of the way from there towards full dark - and never closer than
//    MIN_NIGHT_GAP, so a dim room still needs a real hand over the sensor.
//
//    If your board reads the other way round (covering makes the number on
//    row 6 FALL), flip DARK_IS_HIGH.
const bool DARK_IS_HIGH = true;
const long NIGHT_PCT = 40;
const long MIN_NIGHT_GAP = 3000;

// 🌗 Hysteresis: a reading sitting on the threshold would otherwise rattle
//    NIGHT/DAY/NIGHT with ADC noise alone, and the verdict on screen with it.
const long LDR_HYSTERESIS = 1500;

const unsigned long POLL_MS   = 10;   // 🔁 Sensor poll during a round
const unsigned long SENSOR_MS = 120;  // 🖥️ Raw-number rows redraw period

const int OLED_COLS = 16;  // 🖨️ 128 px / 8 px per character
const int OLED_ROWS = 8;

// 🖥️ Rows, not pixels: this driver addresses 8-pixel pages.
const uint8_t ROW_TOP    = 0;  // ❤️❤️❤️❤️❤️❤️  score
const uint8_t ROW_LEVEL  = 1;  // Lvl 3  +13 pts
const uint8_t ROW_WORD   = 3;  //      NIGHT
const uint8_t ROW_BAR    = 4;  // ████████░░░░░░░░  time left
const uint8_t ROW_SENSOR = 5;  //   Sensor: DAY
const uint8_t ROW_LDR    = 6;  // LDR 12345 /23456  reading / night threshold
const uint8_t ROW_SPEED  = 7;  // 1500ms Next+30%

// ❤️ Custom 8x8 glyphs pushed through sendData(), one column byte at a time,
//    LSB at the TOP - the driver has no framebuffer, only text cells.
static const uint8_t HEART_FULL[8] = {0x06, 0x0F, 0x1F, 0x3E, 0x1F, 0x0F, 0x06, 0x00};
static const uint8_t HEART_LOST[8] = {0x06, 0x09, 0x11, 0x22, 0x11, 0x09, 0x06, 0x00};

// ⏳ The countdown bar: a solid block per cell of time left, a dot per cell
//    already spent, so the full width of the round stays visible.
static const uint8_t BAR_FULL[8]  = {0x00, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x7E, 0x00};
static const uint8_t BAR_EMPTY[8] = {0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00};

// 🎮 Everything one game carries from round to round.
struct Game {
  long score;
  long points;            // 🏆 What the next right answer pays
  int hits;
  int lost;
  unsigned long roundMs;  // ⏱️ Current time per word

  int level() const { return hits / SPEEDUP_EVERY + 1; }
  int hearts() const { return HEARTS - lost; }
};

// 🌗 The sensor's calibration and its current, hysteretic verdict.
struct Sensor {
  long dayLevel;   // ☀️ Uncovered reading captured at START
  long threshold;  // 🌙 Past this is NIGHT
  long raw;        // 🔍 Last reading
  bool night;      // 🌗 Current verdict
};

Sensor ldr = {0, 32768, 0, false};
long bestScore = 0;  // 🥇 Since power-up

// ═══════════════════════════════════════════════════════════════════════════
// 🖨️ Screen helpers
// ═══════════════════════════════════════════════════════════════════════════

// 🖥️ What is on each text row right now, so an unchanged row is never sent
//    again: every write is I2C traffic, and redrawing per poll would flicker.
char shownRow[OLED_ROWS][OLED_COLS + 1];
int shownHearts = -1;
long shownScore = -1;
int shownBar = -1;

// 🧹 Forget the caches - after clearDisplay(), the screen no longer matches.
void forgetScreen() {
  for (int r = 0; r < OLED_ROWS; r++) {
    shownRow[r][0] = '\1';  // never equal to a real row
    shownRow[r][1] = '\0';
  }
  shownHearts = -1;
  shownScore = -1;
  shownBar = -1;
}

void clearScreen() {
  oled.clearDisplay();
  forgetScreen();
}

// 🖨️ Write one full 16-column row, `text` starting at `col`, padded with
//    spaces so it overwrites whatever was there without a flickery clear.
void writeRow(uint8_t row, uint8_t col, const char* text) {
  char buf[OLED_COLS + 1];
  memset(buf, ' ', OLED_COLS);
  buf[OLED_COLS] = '\0';
  for (uint8_t i = 0; text[i] && (col + i) < OLED_COLS; i++) {
    buf[col + i] = text[i];
  }
  if (strcmp(buf, shownRow[row]) == 0) return;
  oled.setTextXY(row, 0);
  oled.putString(buf);
  strcpy(shownRow[row], buf);
}

// 🖨️ One row, centred to the nearest whole cell.
void centreRow(uint8_t row, const char* text) {
  uint8_t len = strlen(text);
  writeRow(row, len >= OLED_COLS ? 0 : (OLED_COLS - len) / 2, text);
}

void drawGlyph(uint8_t row, uint8_t col, const uint8_t* glyph) {
  oled.setTextXY(row, col);
  for (uint8_t i = 0; i < 8; i++) {
    oled.sendData(glyph[i]);
  }
}

// ❤️ Hearts in cells 0-5, score right-aligned in cells 6-15. Not through
//    writeRow(), which pads the whole row and would wipe one or the other.
void drawTop(const Game& g) {
  if (g.hearts() != shownHearts) {
    for (int i = 0; i < HEARTS; i++) {
      drawGlyph(ROW_TOP, i, i < g.hearts() ? HEART_FULL : HEART_LOST);
    }
    shownHearts = g.hearts();
  }
  if (g.score != shownScore) {
    char line[OLED_COLS + 1];
    snprintf(line, sizeof(line), " %9ld", g.score);
    oled.setTextXY(ROW_TOP, HEARTS);
    oled.putString(line);
    shownScore = g.score;
  }
  shownRow[ROW_TOP][0] = '\1';  // row 0 is not plain text
}

// ⏳ `cells` of OLED_COLS still full. Only the cells that changed are sent.
void drawBar(int cells) {
  if (cells == shownBar) return;
  int from = (shownBar < 0) ? 0 : min(cells, shownBar);
  int to   = (shownBar < 0) ? OLED_COLS : max(cells, shownBar);
  for (int i = from; i < to; i++) {
    drawGlyph(ROW_BAR, i, i < cells ? BAR_FULL : BAR_EMPTY);
  }
  shownBar = cells;
  shownRow[ROW_BAR][0] = '\1';
}

// ═══════════════════════════════════════════════════════════════════════════
// 🎛️🌗 Inputs
// ═══════════════════════════════════════════════════════════════════════════

// 📏 Scale a 12-bit ADC reading to 0-65535 the way MicroPython's read_u16()
//    does on the rp2 port: raw * 16 + (raw >> 8). Chapters 10/13/14's helper,
//    so the numbers on screen compare directly with a main.py version.
static long scaleU16(uint32_t raw12) {
  return (long)raw12 * 16 + (long)(raw12 >> 8);
}

// 🎛️ Knob -> 1..10. /65536 rather than /65535 gives ten equal bands.
int speedStep() {
  return (int)(scaleU16(analogRead(POT_PIN)) * SPEED_STEPS / 65536L) + 1;
}

// 🎛️ The knob as the percentage the next level-up takes off: 10 ... 100.
int speedBoostPct() {
  return speedStep() * (100 / SPEED_STEPS);
}

long readLight() {
  return scaleU16(analogRead(LDR_PIN));
}

// 🌙 Is this reading on the NIGHT side of `level`? One function for both
//    polarities, so the trigger and the re-arm cannot disagree.
bool darkerThan(long reading, long level) {
  return DARK_IS_HIGH ? (reading > level) : (reading < level);
}

// 🌗 Read the sensor and update the verdict, with hysteresis either side.
void sampleSensor() {
  ldr.raw = readLight();
  long back = DARK_IS_HIGH ? -LDR_HYSTERESIS : LDR_HYSTERESIS;
  if (!ldr.night && darkerThan(ldr.raw, ldr.threshold)) {
    ldr.night = true;
  } else if (ldr.night && !darkerThan(ldr.raw, ldr.threshold + back)) {
    ldr.night = false;
  }
}

// ☀️ Make `day` the uncovered level and place the NIGHT threshold from it.
void calibrate(long day) {
  long headroom = DARK_IS_HIGH ? (65535 - day) : day;
  long gap = headroom * NIGHT_PCT / 100;
  if (gap < MIN_NIGHT_GAP) gap = MIN_NIGHT_GAP;

  ldr.dayLevel = day;
  ldr.threshold = DARK_IS_HIGH ? day + gap : day - gap;

  // 🛡️ Keep it reachable. A room already this dark cannot get much darker;
  //    the screen shows both numbers, so the problem is at least visible.
  long lo = LDR_HYSTERESIS + 1, hi = 65535 - LDR_HYSTERESIS - 1;
  if (ldr.threshold > hi) ldr.threshold = hi;
  if (ldr.threshold < lo) ldr.threshold = lo;

  ldr.night = false;
}

// ═══════════════════════════════════════════════════════════════════════════
// 🌈📢 Lights and sound
// ═══════════════════════════════════════════════════════════════════════════

// 🌈 The RGB to match the hearts left, clamped so it can never index off the
//    end of LIFE_COLOURS.
void setLifeColour(int hearts) {
  int i = constrain(hearts - 1, 0, HEARTS - 1);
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

// 🎶 Sound a tune straight through - chapter 10/13's signature.
//
//    flickLed blinks the red LED once per note; useColour drives the RGB from
//    each note's palette colour. Never both: the red LED 10 mm away drowns the
//    WS2812 completely.
void play(const Ringtone& tune, bool flickLed = false, bool useColour = false) {
  for (int i = 0; i < tune.count(); i++) {
    const RingtoneNote& note = tune[i];
    if (note.freq == 0) {  // 🤫 A rest: silent, lights down
      noTone(BUZZER_PIN);
      digitalWrite(LED_PIN, LOW);
      if (useColour) {
        neo.setPixelColor(0, 0, 0, 0);
        neo.show();
      }
    } else {
      tone(BUZZER_PIN, note.freq);
      if (flickLed) digitalWrite(LED_PIN, HIGH);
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

// 💔 Blink the NEW life colour so the step down the green->red ramp is
//    something you notice, not just something that happened.
void blinkLife(int hearts, int times) {
  for (int i = 0; i < times; i++) {
    neo.setPixelColor(0, 0, 0, 0);
    neo.show();
    delay(120);
    setLifeColour(hearts);
    delay(180);
  }
}

// 🔘 Block until the button goes down and comes back up. A press already
//    held is thrown away first, so a button held through the death jingle
//    cannot roll straight into the next game.
void waitForPress() {
  while (digitalRead(BUTTON_PIN) == HIGH) delay(10);
  while (digitalRead(BUTTON_PIN) == LOW) delay(10);
  while (digitalRead(BUTTON_PIN) == HIGH) delay(10);
  delay(30);  // let the contact settle
}

// ═══════════════════════════════════════════════════════════════════════════
// 🖥️ Screens
// ═══════════════════════════════════════════════════════════════════════════

void drawLevelRow(const Game& g) {
  char line[OLED_COLS + 1];
  snprintf(line, sizeof(line), "Lvl %d  +%ld pts", g.level(), g.points);
  writeRow(ROW_LEVEL, 0, line);
}

void drawSensorRows() {
  char line[OLED_COLS + 1];
  snprintf(line, sizeof(line), "Sensor: %s", ldr.night ? "NIGHT" : "DAY");
  centreRow(ROW_SENSOR, line);

  // 🌗 Reading / threshold - what it takes to call NIGHT is on screen.
  snprintf(line, sizeof(line), "LDR %5ld/%5ld", ldr.raw, ldr.threshold);
  writeRow(ROW_LDR, 0, line);
}

// 🎛️ This round's time, and what the NEXT level-up will take off it.
void drawSpeedRow(const Game& g) {
  char line[OLED_COLS + 1];
  snprintf(line, sizeof(line), "%4lums Next+%d%%", g.roundMs, speedBoostPct());
  writeRow(ROW_SPEED, 0, line);
}

void drawHud(const Game& g) {
  drawTop(g);
  drawLevelRow(g);
  drawSensorRows();
  drawSpeedRow(g);
}

// 🎬 Title screen: the rules, a live LDR and knob readout, and the DAY
//    calibration running in the background until START is pressed.
void intro() {
  lightsOff();
  clearScreen();
  centreRow(0, "NIGHT and DAY");
  centreRow(1, "Cover=NIGHT");
  centreRow(2, "Light=DAY");
  centreRow(7, "Uncover + START");

  // ☀️ An exponential moving average: smooth enough to ignore flicker from
  //    mains lighting, quick enough to follow you moving the board.
  long avg = readLight();
  unsigned long lastDraw = 0;

  while (digitalRead(BUTTON_PIN) == HIGH) delay(10);  // a press left over
  while (digitalRead(BUTTON_PIN) == LOW) {
    long r = readLight();
    avg += (r - avg) / 8;

    if (millis() - lastDraw >= SENSOR_MS) {
      lastDraw = millis();
      char line[OLED_COLS + 1];
      snprintf(line, sizeof(line), "LDR %5ld", avg);
      centreRow(4, line);
      snprintf(line, sizeof(line), "Speed +%d%%", speedBoostPct());
      centreRow(5, line);
    }
    delay(10);
  }
  while (digitalRead(BUTTON_PIN) == HIGH) delay(10);
  delay(30);

  calibrate(avg);

  Serial.print("calibrated: day ");
  Serial.print(ldr.dayLevel);
  Serial.print(" | night ");
  Serial.print(DARK_IS_HIGH ? ">" : "<");
  Serial.println(ldr.threshold);

  clearScreen();
}

// ═══════════════════════════════════════════════════════════════════════════
// 🎮 The game
// ═══════════════════════════════════════════════════════════════════════════

// 🎯 One word. Shows NIGHT or DAY, runs the clock with the bar and the live
//    sensor on screen, and returns whether the sensor agreed when time ran out.
//
//    Judged at the END of the window, as the vendor game does: you have the
//    whole round to get your hand into place, and DAY after DAY means keeping
//    it off rather than getting a free pass the instant the word appears.
bool playRound(Game& g, bool wantNight) {
  centreRow(ROW_WORD, wantNight ? "NIGHT" : "DAY");
  drawBar(OLED_COLS);
  drawHud(g);
  setLifeColour(g.hearts());

  unsigned long start = millis();
  unsigned long lastSensor = 0;
  unsigned long elapsed;
  while ((elapsed = millis() - start) < g.roundMs) {  // 🕒 wrap-safe
    bool was = ldr.night;
    sampleSensor();

    // ⏳ Round UP, so the last cell disappears exactly as time runs out.
    unsigned long left = g.roundMs - elapsed;
    drawBar((int)((left * OLED_COLS + g.roundMs - 1) / g.roundMs));

    // 🌗 The verdict changes the instant it flips; the raw numbers and the
    //    knob are throttled, or ADC noise would redraw them every poll.
    if (ldr.night != was || millis() - lastSensor >= SENSOR_MS) {
      lastSensor = millis();
      drawSensorRows();
      drawSpeedRow(g);
    }
    delay(POLL_MS);
  }
  sampleSensor();
  drawBar(0);
  drawSensorRows();

  bool right = (ldr.night == wantNight);

  // 🔍 One line per round: everything needed to see why it was judged so.
  Serial.print("L");
  Serial.print(g.level());
  Serial.print(" ");
  Serial.print(g.roundMs);
  Serial.print("ms want ");
  Serial.print(wantNight ? "NIGHT" : "DAY  ");
  Serial.print(" | ldr ");
  Serial.print(ldr.raw);
  Serial.print(" thr ");
  Serial.print(ldr.threshold);
  Serial.print(" -> ");
  Serial.print(ldr.night ? "NIGHT" : "DAY  ");
  Serial.print(right ? " | RIGHT" : " | WRONG");
  Serial.print(" | score ");
  Serial.println(g.score + (right ? g.points : 0));

  return right;
}

// 🏃 A level climbed: shorten the rounds and raise the pay by the SAME knob
//    reading - read once, or a dial moving between two reads could speed the
//    game up by 20% while paying for 30%.
void levelUp(Game& g) {
  int boost = speedBoostPct();

  // ⏱️ Compounding, so the game keeps leaning on you instead of settling.
  unsigned long next = g.roundMs * (100 - boost) / 100;
  g.roundMs = max(next, MIN_ROUND_MS);

  // 🏆 +100% doubles a right answer, +10% takes it to 1.1x. The +99 rounds UP
  //    so a small boost is never swallowed (10 at +10% must become 11). Not
  //    gated on the speed floor - otherwise the top of the dial would be one
  //    level-up followed by a flat grind.
  g.points = (g.points * (100 + boost) + 99) / 100;
  if (g.points > MAX_POINTS) g.points = MAX_POINTS;

  Serial.print("LEVEL ");
  Serial.print(g.level());
  Serial.print(" | +");
  Serial.print(boost);
  Serial.print("% -> ");
  Serial.print(g.roundMs);
  Serial.print("ms, ");
  Serial.print(g.points);
  Serial.println(" pts");

  // 🎉 Announce it: the 1-UP arpeggio with its colour show, then the new pace.
  char line[OLED_COLS + 1];
  snprintf(line, sizeof(line), "LEVEL %d!", g.level());
  centreRow(ROW_WORD, line);
  drawLevelRow(g);
  drawSpeedRow(g);
  play(oneUpTune, false, true);
  play(oneUpTune, false, true);
  setLifeColour(g.hearts());
  delay(500);
}

// 🌑 Blank pause between words. Without it two NIGHTs in a row would look
//    like one long round.
void gap(const Game& g) {
  centreRow(ROW_WORD, "");
  drawBar(OLED_COLS);
  setLifeColour(g.hearts());
  delay(GAP_MS);
}

// 🎮 One game, from six hearts down. Returns how it ended.
Game playGame() {
  Game g = {0, POINTS_START, 0, 0, ROUND_MS};

  drawHud(g);

  while (g.lost < LIVES) {
    int level = g.level();
    bool wantNight = random(2) == 0;

    if (playRound(g, wantNight)) {
      // 🏆 Paid at the level the round was played at, then the coin chime
      //    with its purple/yellow flash on the RGB.
      g.score = min(g.score + g.points, MAX_SCORE);
      g.hits++;
      drawTop(g);
      centreRow(ROW_WORD, "RIGHT!");
      play(correctTune, false, true);

      if (g.level() != level) {
        levelUp(g);
      }
    } else {
      // 💔 Heart goes first, then the buzz with the red LED flicking, then the
      //    RGB blinks the next colour down the ramp.
      g.lost++;
      drawTop(g);
      centreRow(ROW_WORD, "WRONG!");
      setLifeColour(g.hearts());
      play(wrongTune, true);
      blinkLife(g.hearts(), 2);
    }

    gap(g);
  }
  return g;
}

// 💀 Final score, the death jingle with its light show, then wait for a press.
//    The jingle plays out whole on plain delays - cutting it off with the
//    button would be a poor trade.
void gameOver(long score, int level) {
  bool best = score > bestScore;
  if (best) bestScore = score;

  clearScreen();
  centreRow(0, "GAME OVER");

  char line[OLED_COLS + 1];
  snprintf(line, sizeof(line), "Score %ld", score);
  centreRow(2, line);
  snprintf(line, sizeof(line), "Level %d", level);
  centreRow(3, line);
  if (best) {
    centreRow(4, "NEW BEST!");
  } else {
    snprintf(line, sizeof(line), "Best %ld", bestScore);
    centreRow(4, line);
  }
  centreRow(6, "Press to retry");

  Serial.print("GAME OVER | score ");
  Serial.print(score);
  Serial.print(" | level ");
  Serial.print(level);
  Serial.print(" | best ");
  Serial.println(bestScore);

  play(loseALifeTune, false, true);
  setLifeColour(HEARTS - LIVES);  // 🔴 Stay on the last heart's colour
  waitForPress();
  lightsOff();
}

// ═══════════════════════════════════════════════════════════════════════════
// 🔍 Diagnostics
// ═══════════════════════════════════════════════════════════════════════════

void printStatus() {
  Serial.print("tunes: correct ");
  Serial.print(correctTune.count());
  Serial.print(" / wrong ");
  Serial.print(wrongTune.count());
  Serial.print(" / 1-up ");
  Serial.print(oneUpTune.count());
  Serial.print(" / lose-a-life ");
  Serial.print(loseALifeTune.count());
  Serial.println(" notes");

  Serial.print("ldr ");
  Serial.print(readLight());
  Serial.print(" (dark is ");
  Serial.print(DARK_IS_HIGH ? "high" : "low");
  Serial.print(") | knob step ");
  Serial.print(speedStep());
  Serial.print(" -> Speed +");
  Serial.print(speedBoostPct());
  Serial.println("%");
}

// 🔍 Re-announce when a host attaches - the board boots long before a serial
//    monitor opens, so a report printed only in setup() is usually lost.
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

// ⛔ Show why we cannot run, then stop - repeated over Serial so a host that
//    attaches after the fault still sees it.
void halt(const char* what, const char* why) {
  if (!why) why = "unknown";
  clearScreen();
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
  pinMode(POT_PIN, INPUT);
  pinMode(LDR_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  // 📏 12 bits is the ADC's native width; scaleU16() widens it from there.
  analogReadResolution(12);

  // 🎲 Seed from the RP2040's ring oscillator. The vendor `randomSeed(28)`
  //    seeds with the constant 28 - the PIN NUMBER, not a reading from it -
  //    so every power-up dealt the identical word sequence.
  randomSeed(rp2040.hwrand32());

  Wire.begin();
  oled.init();
  clearScreen();

  neo.begin();
  neo.setBrightness(77);  // 🌈 0.3 of 255, as in chapters 10 and 13
  lightsOff();

  // 🔍 Give a host up to 1.5 s to attach before reporting.
  unsigned long deadline = millis() + 1500;
  while (!Serial && (long)(deadline - millis()) > 0) delay(10);

  // 🛡️ Parse all four now - a malformed .json should surface at boot, not
  //    mid-game with the buzzer already sounding.
  if (!correctTune.begin(CORRECT_JSON)) halt("correct.json:", correctTune.error());
  if (!wrongTune.begin(WRONG_JSON)) halt("wrong.json:", wrongTune.error());
  if (!oneUpTune.begin(ONE_UP_JSON)) halt("one_up.json:", oneUpTune.error());
  if (!loseALifeTune.begin(LOSE_A_LIFE_JSON)) halt("lose_a_life:", loseALifeTune.error());

  printStatus();
}

// 🔁 One pass of loop() is one whole game: title, play, score, retry.
void loop() {
  pollHostReport();
  intro();
  Game g = playGame();
  gameOver(g.score, g.level());
}
