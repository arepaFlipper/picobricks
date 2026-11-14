#include <Wire.h>
#include <Adafruit_NeoPixel.h>
#include "ACROBOTIC_SSD1306.h"

// 🔢 The longest tune here is the 12-note death jingle. The header defaults to
//    64 and every Ringtone carries a full array of that size, so trimming it
//    hands back ~3 KB of RAM across the four. Embedding mario_bros.json (38)
//    later would need this raised - begin() says so plainly if it happens.
#define RINGTONE_MAX_NOTES 16
#include "ringtones/ringtone.h"

// 🎵 The four tunes, embedded verbatim at compile time and parsed at boot.
//    ringtones/*.json is the only place these melodies are written down -
//    main.py reads those same files at runtime. Edit the .json, recompile, done.
//
// ⚠️ #embed is a preprocessor directive, so these cannot be macros. The paths
//    are relative to the *sketch* folder; "../" does NOT work under arduino-cli,
//    which compiles from a copied build directory. That is why this sketch
//    lives beside ringtones/ rather than in a chapter subfolder. arduino-cli
//    also prepends a `#line` directive to every file it stages, including these
//    .json - Ringtone::begin() strips that, see skipEmbedDirectives().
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

const int POT_PIN = 26;     // 🎛️ Speed knob, ADC0
const int BUTTON_PIN = 10;  // 🔘 Reads HIGH when pressed
const int BUZZER_PIN = 20;  // 📢 Passive buzzer
const int LED_PIN = 7;      // 💡 Red LED, PWM-capable
const int RGB_PIN = 6;      // 🌈 The single WS2812

Adafruit_NeoPixel neo(1, RGB_PIN, NEO_GRB + NEO_KHZ800);

Ringtone correctTune, wrongTune, oneUpTune, loseALifeTune;

// 🌈 The six colours, name and RGB together in ONE table. The word on screen
//    and the colour in the LED are both indexes into this, so they can never
//    fall out of step about what "ORANGE" means - which is the whole game.
struct Colour {
  const char* name;
  uint8_t r, g, b;
};

static const Colour COLOURS[] = {
  {"GREEN",    0, 255,   0},  // 🟢
  {"RED",    255,   0,   0},  // 🔴
  {"BLUE",     0,   0, 255},  // 🔵
  {"PURPLE", 160,   0, 255},  // 🟣
  {"ORANGE", 255,  90,   0},  // 🟠
  {"YELLOW", 255, 200,   0},  // 🟡
};
const int COLOUR_COUNT = sizeof(COLOURS) / sizeof(COLOURS[0]);

const int HEARTS = 6;  // ❤️ How many are drawn on screen

// 💔 Game over on the 5th heart lost, so the last one is still showing when the
//    jingle plays. Set this to HEARTS to play all six out instead.
const int LIVES = 5;

const unsigned long ROUND_MS = 1500;  // ⏱️ A moderate opening pace
const int SPEEDUP_EVERY = 6;          // 🏃 Right choices between speed increases

// 🎛️ The knob picks how hard each level-up bites: step 1 takes 10% off the
//    round length, step 10 asks for the whole 100%. Ten steps because a
//    0-65535 ADC on a thumb-sized dial cannot be aimed any finer than that.
const int SPEED_STEPS = 10;

const int POINTS_START = 10;  // 🏆 What a hit pays on level 1, before compounding
const unsigned long MIN_ROUND_MS = 450;  // 🛡️ Floor: the button cannot beat this
const unsigned long GAP_MS = 220;        // 🌑 Dark pause between rounds
const unsigned long INTRO_MS = 2500;     // 🎬 Rules and knob readout linger
const int MATCH_IN_TEN = 4;              // 🎲 Roughly 4 rounds in 10 are a match

const int OLED_COLS = 16;  // 🖨️ 128 px / 8 px per character

// ❤️ The hearts, as custom 8x8 glyphs.
//
//    This driver is character-based - setTextXY() addresses 8x8 cells and there
//    is no framebuffer to poke pixels into, so main.py's oled.pixel() loop has
//    no equivalent. What it does expose is sendData(), one raw column byte at
//    the cursor, which is exactly enough to push a glyph the font does not
//    have. Eight bytes, one per pixel column, LSB at the TOP - verified by
//    decoding the library's own font8x8 'L' and '!'.
//
//    A lost heart becomes an outline rather than vanishing, so the six slots
//    stay visible and you can see how close the end is.
static const uint8_t HEART_FULL[8] = {0x06, 0x0F, 0x1F, 0x3E, 0x1F, 0x0F, 0x06, 0x00};
static const uint8_t HEART_LOST[8] = {0x06, 0x09, 0x11, 0x22, 0x11, 0x09, 0x06, 0x00};

// 🎯 What one round came to.
enum Result { HIT, WRONG, MISS, PASS };

struct Round {
  Result result;
  const char* word;
};

// 📏 Scale a native 12-bit ADC reading to 0-65535 the way MicroPython's
//    machine.ADC.read_u16() does on the rp2 port: raw * 16 + (raw >> 8).
//
//    This matters for parity. Arduino's analogRead() defaults to 10 bits, and
//    even analogReadResolution(16) only shifts left (4095 << 4 = 65520), so it
//    never reaches full scale. MicroPython's extra `+ (raw >> 8)` term carries
//    4095 all the way to 65535 - and without that, knob step 10 would be
//    unreachable here while main.py reached it fine.
static long scaleU16(uint32_t raw12) {
  return (long)raw12 * 16 + (long)(raw12 >> 8);
}

// 🎛️ Knob -> 1..10, how much a level-up takes off the round length.
//
//    Step n takes n tenths off, so step 1 is a 10% jump and step 10 asks for
//    the full 100%. The /65536 is deliberate rather than /65535: it divides the
//    dial into ten equal bands, where 65535 would make step 10 a single raw
//    value wide and effectively unreachable.
//
//    Read fresh at every level-up and every redraw, so turning the dial
//    mid-game takes effect on the next level instead of at the next reset.
int speedStep() {
  return (int)(scaleU16(analogRead(POT_PIN)) * SPEED_STEPS / 65536L) + 1;
}

// 🎛️ The knob as the percentage a level-up takes off: 10, 20 ... 100.
int speedBoostPct() {
  return speedStep() * (100 / SPEED_STEPS);
}

// 🏆 Level 1 for the first SPEEDUP_EVERY right choices, 2 for the next...
//
//    One number doing two jobs: it is both the pace being played at and what a
//    hit is worth, so the two can never drift apart.
int levelOf(int hits) {
  return hits / SPEEDUP_EVERY + 1;
}

// 🎲 A random 0..n-1.
int pick(int n) {
  return (int)random(n);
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
//    odd-length string therefore sits up to 4 px further left here - the only
//    place the two screens differ, and invisible unless you compare them
//    side by side.
void centreRow(uint8_t row, const char* text) {
  uint8_t len = strlen(text);
  writeRow(row, len >= OLED_COLS ? 0 : (OLED_COLS - len) / 2, text);
}

// ❤️ Blit one heart into cell (row, col) - filled if full, outlined if lost.
void drawHeart(uint8_t row, uint8_t col, bool full) {
  const uint8_t* glyph = full ? HEART_FULL : HEART_LOST;
  oled.setTextXY(row, col);
  for (uint8_t i = 0; i < 8; i++) {
    oled.sendData(glyph[i]);
  }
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
//    The wait for the button to come back up is what keeps one long press from
//    registering as a hit in the next round too.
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

// 🔘 Block until the button goes down and comes back up.
//
//    The first loop throws away a press that is already down. That is what
//    makes the retry deliberate: the press that cost you the last heart, or an
//    impatient one held through the jingle, cannot roll straight into a new
//    game before you have read your score.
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

// 🎶 Sound a tune straight through.
//
//    flickLed blinks the red LED once per NOTE, which is why wrong.json is
//    written as two notes around a rest: the note count IS the flick count, so
//    the "flicks twice" lives in the tune rather than in a magic 2 down here.
//
//    useColour also drives the WS2812 from the note's palette colour, the way
//    chapter 9 does - saved for the death jingle, since during play the RGB
//    belongs to the game.
void play(const Ringtone& tune, bool flickLed = false, bool useColour = false) {
  for (int i = 0; i < tune.count(); i++) {
    const RingtoneNote& note = tune[i];

    if (note.freq == 0) {  // 🤫 A rest: silent, and both lights down
      noTone(BUZZER_PIN);
      analogWrite(LED_PIN, 0);
      if (useColour) {
        neo.setPixelColor(0, 0, 0, 0);
        neo.show();
      }
    } else {
      tone(BUZZER_PIN, note.freq);
      if (flickLed) {
        analogWrite(LED_PIN, 65535);
      }
      if (useColour) {
        neo.setPixelColor(0, note.r, note.g, note.b);
        neo.show();
      }
    }
    delay(note.ms);
  }
  lightsOff();
}

// 🖥️ The whole screen: hearts, level and score up top, the word in the middle,
//    the knob's setting along the bottom.
//
//    Rows, not pixels: this driver addresses 8-pixel pages, so main.py's y=28
//    and y=52 become rows 3 and 6. One redraw per change, never per poll.
void draw(const char* word, int hearts, long score, int level) {
  for (int i = 0; i < HEARTS; i++) {
    drawHeart(0, i, i < hearts);
  }

  // 🏆 Cells 6..15, the gap the hearts leave. Written as one 10-character
  //    block rather than via writeRow(), which pads the whole row and would
  //    wipe the hearts that were just drawn.
  char line[OLED_COLS + 1];
  sprintf(line, "L%-2d  %5ld", level, score);
  oled.setTextXY(0, 6);
  oled.putString(line);

  centreRow(3, word);

  // 🎛️ The knob on screen beside what it changes: this is what the NEXT
  //    level-up will take off, so turning the dial mid-game is something you
  //    can see rather than a hidden setting.
  sprintf(line, "Speed +%d%%", speedBoostPct());
  centreRow(6, line);
}

// 🎯 One prompt.
//
//    A match is decided FIRST, then the colours are chosen to suit it. Picking
//    both at random independently would only agree 1 in 6 rounds, and a game
//    where there is almost never anything to press is not a game.
Round playRound(unsigned long roundMs, int hearts, long score, int level) {
  int wordI = pick(COLOUR_COUNT);
  bool match = pick(10) < MATCH_IN_TEN;

  // 🎲 Offset by at least 1 so a mismatch is guaranteed to differ - a re-roll
  //    until different could spin for an unbounded time.
  int ledI = match ? wordI : (wordI + 1 + pick(COLOUR_COUNT - 1)) % COLOUR_COUNT;

  Round out;
  out.word = COLOURS[wordI].name;

  draw(out.word, hearts, score, level);
  neo.setPixelColor(0, COLOURS[ledI].r, COLOURS[ledI].g, COLOURS[ledI].b);
  neo.show();

  if (sleepOrPress(roundMs)) {
    out.result = match ? HIT : WRONG;
  } else {
    out.result = match ? MISS : PASS;
  }
  return out;
}

// 🌑 Dark pause between rounds.
//
//    Also where a still-held button is waited out: carried into the next round
//    it would fire the instant that round armed, scoring a hit the player never
//    aimed at.
void gap(unsigned long ms) {
  lightsOff();
  delay(ms);
  while (digitalRead(BUTTON_PIN) == HIGH) {
    delay(10);
  }
}

// 🎬 The rules, and a live readout of the knob.
//
//    Polled rather than drawn once, so the dial can be set while this is up and
//    the first level-up is not a surprise. Redrawn only when the step actually
//    changes - every write here is I2C traffic, and redrawing every poll would
//    flicker.
void intro() {
  oled.clearDisplay();

  int shown = -1;
  unsigned long start = millis();
  while (millis() - start < INTRO_MS) {
    int step = speedStep();
    if (step != shown) {
      centreRow(0, "COLOUR MATCH");
      centreRow(3, "Press when the");
      centreRow(4, "word fits!");

      char line[OLED_COLS + 1];
      sprintf(line, "Speed +%d%%", step * (100 / SPEED_STEPS));
      centreRow(6, line);

      shown = step;
    }
    delay(50);
  }
  oled.clearDisplay();
}

// 💀 Final score, the death jingle, then wait for a press to play again.
//
//    The tune runs on plain delays rather than sleepOrPress, so it always plays
//    out whole - it is the reward for dying, and cutting it off with the button
//    that killed you would be a poor trade.
void gameOver(long score) {
  lightsOff();
  oled.clearDisplay();

  centreRow(0, "GAME OVER");
  centreRow(2, "Score");

  char line[OLED_COLS + 1];
  sprintf(line, "%ld", score);
  centreRow(4, line);
  centreRow(6, "Press to retry");

  play(loseALifeTune, false, true);
  waitForPress();
}

// 🎮 One game, from six hearts down to the last one. Returns the score.
long playGame() {
  long score = 0;
  int lost = 0;
  int hits = 0;
  unsigned long roundMs = ROUND_MS;
  long points = POINTS_START;

  while (lost < LIVES) {
    int level = levelOf(hits);
    Round round = playRound(roundMs, HEARTS - lost, score, level);

    if (round.result == HIT) {
      // 🏆 Paid at the level the round was PLAYED at, before any level-up this
      //    same hit triggers.
      score += points;
      hits++;

      bool climbed = levelOf(hits) != level;
      draw(round.word, HEARTS - lost, score, levelOf(hits));  // 🔢 points, then chime
      play(correctTune);

      if (climbed) {
        // 🎛️ ONE knob reading, driving both the pace and the pay. Read twice
        //    and a dial moving between the two calls could shorten the round by
        //    20% while paying for 30%.
        int boost = speedBoostPct();

        // 🏃 The rounds shorten by what the knob asks, compounding - so the
        //    game keeps leaning on you instead of settling at one harder speed.
        //    The 1-UP marks it because it CLIMBS: a falling run reads as losing
        //    something, which is the wrong thing to hear for a reward. Gated on
        //    being above the floor, since once there nothing changes and a
        //    sound meaning "that got faster" should stay honest.
        if (roundMs > MIN_ROUND_MS) {
          roundMs = roundMs * (100 - boost) / 100;
          if (roundMs < MIN_ROUND_MS) {
            roundMs = MIN_ROUND_MS;
          }
          play(oneUpTune);
        }

        // 🏆 ...and the pay climbs by that SAME ratio, so a level that demanded
        //    twice the speed is worth twice as much: +100% doubles a hit, +50%
        //    takes it to 1.5x, +10% to 1.1x. Compounds off the previous level
        //    rather than off level 1.
        //
        //    The +99 rounds UP, so a small boost can never be swallowed: 10 at
        //    +10% must become 11, where truncation would leave it at 10 and the
        //    knob would look broken at the low end.
        //
        //    NOT gated on the floor above. At knob steps 7-10 the pace is
        //    pinned from the first level-up onwards, and freezing the pay there
        //    too would turn the whole top of the dial into one level-up
        //    followed by a flat grind.
        points = (points * (100 + boost) + 99) / 100;
      }
    } else if (round.result == WRONG || round.result == MISS) {
      // 💔 Both cost a heart and both get the same feedback: pressing on a
      //    mismatch and letting a match go are the same mistake to the score,
      //    so they should not look different on screen.
      lost++;
      draw(round.word, HEARTS - lost, score, level);  // 💔 heart goes, then buzz
      play(wrongTune, true);
    }

    gap(GAP_MS);
  }

  return score;
}

// 🔍 Report what was parsed and where the knob sits. Reading this is the only
//    way to tell a healthy board from one happily running on wrong data - the
//    sketch has no other output a host can see.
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

  Serial.print("knob raw ");
  Serial.print(scaleU16(analogRead(POT_PIN)));
  Serial.print(" | step ");
  Serial.print(speedStep());
  Serial.print(" | Speed +");
  Serial.print(speedBoostPct());
  Serial.println("%");
}

// 🔍 Print the status the moment a host attaches.
//
//    Printing only from setup() loses the report to whoever was not yet
//    listening - and that is almost always the case, since the board boots long
//    before a serial monitor opens. Checked once per game rather than per round
//    because a game blocks in playRound() for seconds at a time.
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
  pinMode(POT_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  // 📏 Match MicroPython's scales exactly. The core defaults to 10-bit reads
  //    and an 8-bit analogWrite range; both must be widened or the same knob
  //    position would pick a different step here. 12 bits is the ADC's native
  //    width - scaleU16() widens it from there.
  analogReadResolution(12);
  analogWriteFreq(1000);    // 💡 Same PWM frequency as main.py's led.freq(1000)
  analogWriteRange(65535);  // 💡 …so analogWrite() takes a duty_u16-style value
  analogWrite(LED_PIN, 0);

  // 🎲 Seed from the RP2040's ring oscillator. Without this every power-up
  //    deals the identical sequence of colours - Arduino's PRNG starts from a
  //    fixed seed, where MicroPython's rp2 port seeds itself at boot.
  randomSeed(rp2040.hwrand32());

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

  // 🛡️ Parse all four here, at boot - a malformed .json should surface now,
  //    not mid-game with the buzzer already sounding.
  if (!correctTune.begin(CORRECT_JSON)) {
    halt("correct.json:", correctTune.error());
  }
  if (!wrongTune.begin(WRONG_JSON)) {
    halt("wrong.json:", wrongTune.error());
  }
  if (!oneUpTune.begin(ONE_UP_JSON)) {
    halt("one_up.json:", oneUpTune.error());
  }
  if (!loseALifeTune.begin(LOSE_A_LIFE_JSON)) {
    halt("lose_a_life:", loseALifeTune.error());
  }

  printStatus();
}

// 🔁 One pass of loop() is one whole game: rules, play, score, wait for the
//    button. main.py spells the same shape out as `while True` in main();
//    here loop() already is that while.
void loop() {
  pollHostReport();  // 🔍 Re-announce if a serial monitor just attached
  intro();
  long score = playGame();
  gameOver(score);
}
