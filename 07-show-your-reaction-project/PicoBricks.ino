#include <Wire.h>
#include "ACROBOTIC_SSD1306.h"

int buzzer = 20;
int button = 10;
int led = 7;  // 💡 GP7 is the red LED. It is NOT 10 — that is the button, and
              //    sharing the pin made pinMode(button, INPUT) win, so the LED
              //    never lit at all. See tutor-agent.md §9 for the pinout.
int La = 440;

int old_time = 0;     // 🟢 Variable to store the start time
int now_time = 0;     // 🟢 Variable to store the current time
int score = 0;        // 🎰 Player's reaction time (score)
String string_score;  // 🎰 String version of score

/*  🎨 Emoji for a 1-bit screen.
    A real emoji cannot be printed: ACROBOTIC's putChar() replaces any byte
    below 32 or above 127 with a space, and '⏳' is three such bytes — so an
    emoji silently prints as three blanks. Each icon is therefore an 8x8 sprite
    drawn by hand and pushed straight to the display.

    Format note: these are COLUMN-major (one byte per pixel column, bit 0 = top
    pixel), because that is what the SSD1306 expects in page mode. The same
    icons in main.py are ROW-major, because framebuf wants MONO_HLSB. Identical
    pictures, transposed. */
const uint8_t ICON_PRESS[8] = { 0x08, 0x0C, 0x0E, 0xFF, 0xFF, 0x0E, 0x0C, 0x08 };  // 👆
const uint8_t ICON_HOURGLASS[8] = { 0x81, 0xC3, 0xE7, 0xFF, 0xFF, 0xE7, 0xC3, 0x81 };  // ⏳
const uint8_t ICON_STOPWATCH[8] = { 0x3C, 0x42, 0x81, 0x99, 0x91, 0x91, 0x42, 0x3C };  // ⏱️
const uint8_t ICON_TROPHY[8] = { 0x01, 0x87, 0xCF, 0xFF, 0xFF, 0xCF, 0x87, 0x01 };  // 🏆
const uint8_t ICON_BOLT[8] = { 0x00, 0x88, 0xCC, 0x6E, 0x3B, 0x19, 0x08, 0x00 };  // ⚡

// 🎨 Draw an 8x8 sprite at a character cell. `row` is the page (0-7) and `col`
//    is the character column (0-15), exactly like oled.setTextXY().
void drawIcon(uint8_t row, uint8_t col, const uint8_t* icon) {
  oled.setTextXY(row, col);
  for (uint8_t i = 0; i < 8; i++) {
    oled.sendData(pgm_read_byte(&icon[i]));
  }
}

void setup() {
  Wire.begin();         // 🟢 Initialize I2C communication
  oled.init();          // 🟢 Initialize OLED display
  oled.clearDisplay();  // 🧹 Clear the display from previous outputs

  pinMode(led, OUTPUT);     // 💡 Set LED pin as output
  pinMode(button, INPUT);   // 🔘 Set button pin as input
  pinMode(buzzer, OUTPUT);  // 📢 Set buzzer pin as output

  digitalWrite(led, LOW);  // 💡 Start dark

  Serial.begin(9600);  // 📡 Start serial communication
}

void loop() {
  oled.setTextXY(3, 0);
  oled.putString("Press the button");  // 16 chars = the full row, no room beside it
  drawIcon(5, 2, ICON_PRESS);          // 👆
  oled.setTextXY(5, 4);
  oled.putString("TO START");
  drawIcon(5, 13, ICON_PRESS);  // 👆

  if (digitalRead(button) == 1) {
    for (int idx = 3; idx > 0; idx--) {
      // ⌛ Countdown backwards from 3 to 1:
      String string_idx = String(idx);
      oled.clearDisplay();
      drawIcon(4, 6, ICON_HOURGLASS);  // ⏳
      oled.setTextXY(4, 8);
      oled.putString(string_idx);
      drawIcon(4, 10, ICON_HOURGLASS);  // ⏳
      delay(1000);
    }

    // 🖨️ print "GO!!" on the OLED, flanked by lightning
    oled.clearDisplay();
    drawIcon(4, 4, ICON_BOLT);  // ⚡
    oled.setTextXY(4, 6);
    oled.putString("GO!!");
    drawIcon(4, 11, ICON_BOLT);  // ⚡

    // 🕒 Wait for a random time before lighting up the LED
    int random_wait = random(1000, 5000);
    delay(random_wait);

    // 🚨 Turn on the LED:
    digitalWrite(led, HIGH);
    old_time = millis();

    while (!(digitalRead(button) == 1)) {
      // 💾 Save score as string on button press
      now_time = millis();
      score = now_time - old_time;
      string_score = String(score);
    }

    // 🔉 Sound the buzzer to confirm the press
    tone(buzzer, La);
    delay(200);
    noTone(buzzer);
    digitalWrite(led, LOW);  // 💡 Round over, LED off

    oled.clearDisplay();
    drawIcon(0, 7, ICON_TROPHY);  // 🏆
    oled.setTextXY(1, 4);
    oled.putString("Press the");

    oled.setTextXY(2, 3);
    oled.putString("RESET BUTTON");

    oled.setTextXY(3, 3);
    oled.putString("To Repeat!");

    // 🎰 Print the score
    drawIcon(6, 1, ICON_STOPWATCH);  // ⏱️
    oled.setTextXY(6, 3);
    oled.putString("Score: ");
    oled.setTextXY(6, 9);
    oled.putString(string_score);
    oled.setTextXY(6, 13);
    oled.putString(" ms");
    Serial.println(score);

    // 🕒 Wait for 10 seconds before clearing the display
    delay(10000);  // NB: C++ digit separator is ' not _ — 10_000 does not compile
    oled.clearDisplay();
  }
}
