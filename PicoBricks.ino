#include <Wire.h>
#include "ACROBOTIC_SSD1306.h"

int buzzer = 20;         // 📢 Use the buzzer in pin 20
int potentiometer = 26;  // 🎛️ Use Potentiometer knob in Pin 26
int button = 10;         // 🔘 Use Button in Pin 10

// 🎵 A note is its name and its frequency, kept together so they can never
//    drift apart. Adding a note here is the only place a note is defined.
struct Note {
  const char* name;
  int freq;
};

const Note Re = { "Re", 294 };  // 🎵 Re (D4)
const Note Mi = { "Mi", 330 };  // 🎵 Mi (E4)
const Note Fa = { "Fa", 349 };  // 🎵 Fa (F4)
const Note La = { "La", 440 };  // 🎵 La (A4)

// 🎼 The song, as data instead of repeated code.
// Each note in melody[] pairs index-for-index with its length in note_lengths[].
const Note melody[] = { La, Mi, Mi, Mi, Mi, Mi, Mi, Fa, Mi, Re, Fa, Mi };
const int note_lengths[] = { 1000, 500, 500, 500, 500, 500, 500, 500, 500, 500, 500, 1000 };
const int note_count = sizeof(melody) / sizeof(melody[0]);  // 🔢 Stays correct if you edit the song

void setup() {
  Wire.begin();
  oled.init();          // 📺 Initialize the OLED
  oled.clearDisplay();  // 📺 Clear the display

  pinMode(buzzer, OUTPUT);        // 📢 Set the buzzer as output
  pinMode(potentiometer, INPUT);  // 🎛️ Set the potentiometer as input
  pinMode(button, INPUT);         // 🔘 Set the button as input
}

void loop() {
  int rithm = (analogRead(potentiometer)) / 146;  // 🎼 Read potentiometer value and scale it for rhythm
  String char_rithm = String(rithm);              // 🎼 Convert the rhythm value to a string
  oled.setTextXY(3, 4);                           // 🖨️ Set the cursor position
  oled.putString("Speed: ");                      // 🖨️ Print "Speed: "
  oled.setTextXY(3, 10);                          // 🖨️ Set the cursor position
  oled.putString(char_rithm);                     // 🖨️ Print the rhythm value

  delay(10);  // 🕒 Wait for 10 milliseconds

  if (digitalRead(button) == 1) {      // 🔘 Check if the button is pressed
    oled.clearDisplay();               // 📺 Clear the display
    oled.setTextXY(3, 2);              // 🖨️ Set the cursor position
    oled.putString(" Now Playing: ");  // 🖨️ Print the header once, above the note

    for (int i = 0; i < note_count; i++) {   // 🎶 One tone()/delay() pair, reused for every note
      oled.setTextXY(5, 7);                  // 🖨️ Park the cursor under the header
      oled.putString(melody[i].name);        // 🎵 Show the note that is sounding right now
      tone(buzzer, melody[i].freq);          // 📢 …and sound it
      delay(note_lengths[i] / (rithm + 1));  // ⏱️ Higher rithm = shorter notes = faster song
    }

    oled.clearDisplay();  // 📺 Clear the screen
  }

  noTone(buzzer);  // 🔇 Turn off the buzzer
}
