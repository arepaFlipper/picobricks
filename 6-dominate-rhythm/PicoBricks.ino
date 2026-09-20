#include <Wire.h>
#include <Adafruit_NeoPixel.h>
#include "ACROBOTIC_SSD1306.h"

int buzzer = 20;         // 📢 Use the buzzer in pin 20
int potentiometer = 26;  // 🎛️ Use Potentiometer knob in Pin 26
int button = 10;         // 🔘 Use Button in Pin 10
int rgb_pin = 6;         // 🌈 The single WS2812 RGB LED lives on GP6

Adafruit_NeoPixel rgb(1, rgb_pin, NEO_GRB + NEO_KHZ800);  // 🌈 One pixel on the board

// 🎵 A note is its name, its frequency, and the colour it lights up, kept
//    together so they can never drift apart. Adding a note here is the only
//    place a note is defined.
//    Names are padded to 3 characters so a short name always fully overwrites
//    the previous one on the OLED — no leftover pixels, no clearing needed.
struct Note {
  const char* name;
  int freq;
  uint8_t r, g, b;
};

// ⚠️ These MUST be prefixed. The rp2040 core already defines D0..D29 (and A0..A3)
//    as pin numbers, so a bare `D5` here is the digital-pin constant, not a note.
//    Colour follows the pitch letter, so the same note is always the same colour.
const Note NOTE_REST = { "-- ", 0, 0, 0, 0 };       // 🤫 Silence, LED off
const Note NOTE_E4 = { "E4 ", 330, 255, 200, 0 };   // 🎵 Mi  — yellow
const Note NOTE_G4 = { "G4 ", 392, 0, 180, 255 };   // 🎵 Sol — cyan
const Note NOTE_A4 = { "A4 ", 440, 0, 40, 255 };    // 🎵 La  — blue
const Note NOTE_AS4 = { "A#4", 466, 255, 0, 180 };  // 🎵 La# — magenta
const Note NOTE_B4 = { "B4 ", 494, 150, 0, 255 };   // 🎵 Si  — violet
const Note NOTE_C5 = { "C5 ", 523, 255, 0, 0 };     // 🎵 Do  — red
const Note NOTE_D5 = { "D5 ", 587, 255, 90, 0 };    // 🎵 Re  — orange
const Note NOTE_E5 = { "E5 ", 659, 255, 200, 0 };   // 🎵 Mi  — yellow
const Note NOTE_F5 = { "F5 ", 698, 0, 255, 0 };     // 🎵 Fa  — green
const Note NOTE_G5 = { "G5 ", 784, 0, 180, 255 };   // 🎵 Sol — cyan
const Note NOTE_A5 = { "A5 ", 880, 0, 40, 255 };    // 🎵 La  — blue

// 🍄 Super Mario Bros. — opening phrase of the overworld theme.
// Each note in melody[] pairs index-for-index with its length in note_lengths[].
const Note melody[] = {
  NOTE_E5, NOTE_E5, NOTE_REST, NOTE_E5, NOTE_REST, NOTE_C5, NOTE_E5, NOTE_REST,  // 🎼 bar 1
  NOTE_G5, NOTE_REST, NOTE_G4, NOTE_REST,                                        // 🎼 bar 2
  NOTE_C5, NOTE_REST, NOTE_G4, NOTE_REST, NOTE_E4, NOTE_REST,                    // 🎼 bar 3
  NOTE_A4, NOTE_REST, NOTE_B4, NOTE_REST, NOTE_AS4, NOTE_A4,                     // 🎼 bar 4
  NOTE_G4, NOTE_E5, NOTE_G5, NOTE_A5, NOTE_REST, NOTE_F5, NOTE_G5, NOTE_REST,    // 🎼 bar 5
  NOTE_E5, NOTE_REST, NOTE_C5, NOTE_D5, NOTE_B4, NOTE_REST                       // 🎼 bar 6
};

// ⏱️ Half speed: every value is double the original transcription, so the song
//    plays twice as slow at every one of the knob's 8 positions. The knob still
//    divides these, so the steps are unchanged — only the base tempo moved.
const int note_lengths[] = {
  300, 300, 300, 300, 300, 300, 300, 300,  // 🎼 bar 1
  300, 900, 300, 900,                      // 🎼 bar 2
  600, 300, 600, 300, 600, 300,            // 🎼 bar 3
  300, 300, 300, 300, 300, 600,            // 🎼 bar 4
  200, 200, 200, 300, 300, 200, 300, 300,  // 🎼 bar 5
  300, 300, 200, 200, 300, 600             // 🎼 bar 6
};

const int note_count = sizeof(melody) / sizeof(melody[0]);  // 🔢 Stays correct if you edit the song

// 🛡️ Catch a mismatched edit at compile time instead of running off the end
//    of note_lengths[] at 2 a.m. wondering why the song got weird.
static_assert(sizeof(melody) / sizeof(melody[0]) == sizeof(note_lengths) / sizeof(note_lengths[0]),
              "melody[] and note_lengths[] must have the same number of entries");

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

    for (int i = 0; i < note_count; i++) {  // 🎶 One tone()/delay() pair, reused for every note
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

      if (melody[i].freq == 0) {  // 🤫 A rest: go quiet and dark, keep the name on screen
        noTone(buzzer);
        rgb.clear();
        rgb.show();
      } else {
        drawBigString(4, 5, melody[i].name);                          // 🔠 Big note name, centred
        rgb.setPixelColor(0, melody[i].r, melody[i].g, melody[i].b);  // 🌈 Colour for this pitch
        rgb.show();
        tone(buzzer, melody[i].freq);  // 📢 …and sound it
      }
      delay(note_lengths[i] / (live_speed + 1));  // ⏱️ Higher speed = shorter notes = faster song
    }

    oled.clearDisplay();  // 📺 Clear the screen
    rgb.clear();          // 🌈 Song over, LED off
    rgb.show();
  }

  noTone(buzzer);  // 🔇 Turn off the buzzer
}
