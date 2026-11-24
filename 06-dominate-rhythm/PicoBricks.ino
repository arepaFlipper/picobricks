#include <Wire.h>
#include <Adafruit_NeoPixel.h>
#include "ACROBOTIC_SSD1306.h"
#include "ringtones/ringtone.h"

// 🎵 The song, embedded verbatim at compile time and parsed at boot.
//    ringtones/mario_bros.json is the only place the melody is written down —
//    MicroPython reads that same file. Edit the .json, recompile, done.
//
// ⚠️ The path is relative to the *sketch* folder, and a sketch can only reach
//    its own folder and subfolders. "../ringtones/..." does NOT work under
//    arduino-cli, which compiles from a copied build directory — so this file
//    expects ringtones/ beside it, exactly as in the repo root.
static const char MARIO_JSON[] = {
#embed "ringtones/mario_bros.json"
  , '\0'
};

Ringtone song;

int buzzer = 20;         // 📢 Use the buzzer in pin 20
int potentiometer = 26;  // 🎛️ Use Potentiometer knob in Pin 26
int button = 10;         // 🔘 Use Button in Pin 10
int rgb_pin = 6;         // 🌈 The single WS2812 RGB LED lives on GP6

Adafruit_NeoPixel rgb(1, rgb_pin, NEO_GRB + NEO_KHZ800);  // 🌈 One pixel on the board

/*  🔠 Double-size text
    The ACROBOTIC library only ships font8x8 and font5x7 and has no scaling, so
    we draw the glyph ourselves at 2x. font8x8 stores each character as 8 bytes,
    one per pixel column, where bit 0 is the top pixel of the page. Doubling
    means: stretch each column byte over TWO pages vertically, and emit each
    column TWICE horizontally. Result: 16x16 px per character. */

// Stretch the low 4 bits of a column into 8 bits, duplicating each bit.
static uint8_t stretchNibble(uint8_t nibble) {
  uint8_t out = 0;
  for (uint8_t i = 0; i < 4; i++) {
    if (nibble & (1 << i)) out |= 0x03 << (i * 2);
  }
  return out;
}

// Draw one character at double size. `row` is the top page (it also uses row+1);
// `col` is in 8-pixel units, so a 16 px wide character advances col by 2.
static void drawBigChar(uint8_t row, uint8_t col, char c) {
  if (c < 32 || c > 127) c = ' ';
  const uint8_t* glyph = &font8x8[(c - 32) * 8 + 2];  // 2 = width/height metadata bytes
  for (uint8_t half = 0; half < 2; half++) {          // 0 = top page, 1 = bottom page
    oled.setTextXY(row + half, col);
    for (uint8_t i = 0; i < 8; i++) {
      uint8_t column = pgm_read_byte(&glyph[i]);
      uint8_t stretched = stretchNibble(half ? (column >> 4) : (column & 0x0F));
      oled.sendData(stretched);  // 🔠 …emitted twice to double the width
      oled.sendData(stretched);
    }
  }
}

static void drawBigString(uint8_t row, uint8_t col, const char* text) {
  for (uint8_t i = 0; text[i]; i++) {
    drawBigChar(row, col + (i * 2), text[i]);
  }
}

void setup() {
  Wire.begin();
  oled.init();          // 📺 Initialize the OLED
  oled.clearDisplay();  // 📺 Clear the display

  rgb.begin();            // 🌈 Wake up the WS2812
  rgb.setBrightness(60);  // 🌈 Full 255 is uncomfortably bright at arm's length
  rgb.clear();
  rgb.show();

  pinMode(buzzer, OUTPUT);        // 📢 Set the buzzer as output
  pinMode(potentiometer, INPUT);  // 🎛️ Set the potentiometer as input
  pinMode(button, INPUT);         // 🔘 Set the button as input

  // 🛡️ Parse once, here — a malformed .json should surface at boot, not on
  //    the first button press with the screen already cleared.
  if (!song.begin(MARIO_JSON)) {
    oled.setTextXY(0, 0);
    oled.putString("Ringtone error:");
    oled.setTextXY(2, 0);
    oled.putString(song.error());
    while (true) delay(1000);  // ⛔ Nothing else will work; stop here
  }
}

void loop() {
  int rithm = (analogRead(potentiometer)) / 146;  // 🎼 Knob → 0-7 (must match live_speed below)
  String char_rithm = String(rithm);              // 🎼 Convert the rhythm value to a string
  oled.setTextXY(0, 0);                           // 🖨️ Set the cursor position
  oled.putString("Hi arepa_flipper");             // 🖨️ Print "Speed: "
  oled.setTextXY(3, 10);                          // 🖨️ Set the cursor position
  oled.putString(char_rithm);                     // 🖨️ Print the rhythm value

  delay(10);  // 🕒 Wait for 10 milliseconds

  if (digitalRead(button) == 1) {    // 🔘 Check if the button is pressed
    oled.clearDisplay();             // 📺 Clear the display
    oled.setTextXY(1, 2);            // 🖨️ Set the cursor position
    oled.putString("Now Playing:");  // 🖨️ Print the header once, above the note

    int shown_speed = -1;  // 🖥️ Which speed value is currently on screen

    for (int i = 0; i < song.count(); i++) {  // 🎶 One tone()/delay() pair, reused for every note
      // 🎛️ Re-read the knob every note, so turning it mid-song changes the
      //    tempo as you turn. Reading it once before the loop would freeze the
      //    speed for the whole 38 notes.
      int live_speed = (analogRead(potentiometer)) / 146;

      if (live_speed != shown_speed) {  // 🎛️ Show it changing live
        oled.setTextXY(7, 0);
        oled.putString("Speed: ");
        oled.putString(String(live_speed));
        shown_speed = live_speed;
      }

      const RingtoneNote& note = song[i];

      if (note.freq == 0) {  // 🤫 A rest: go quiet and dark, keep the name on screen
        noTone(buzzer);
        rgb.clear();
        rgb.show();
      } else {
        drawBigString(4, 5, note.name);                   // 🔠 Big note name, centred
        rgb.setPixelColor(0, note.r, note.g, note.b);     // 🌈 Colour for this pitch
        rgb.show();
        tone(buzzer, note.freq);  // 📢 …and sound it
      }
      delay(note.ms / (live_speed + 1));  // ⏱️ Higher speed = shorter notes = faster song
    }

    oled.clearDisplay();  // 📺 Clear the screen
    rgb.clear();          // 🌈 Song over, LED off
    rgb.show();
  }

  noTone(buzzer);  // 🔇 Turn off the buzzer
}
