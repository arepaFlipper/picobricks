#include "pico/stdlib.h"

void setup() {
  // 👇🏻 Put your setup code here, to run once:
  pinMode(7, OUTPUT); // 👈🏻 initialize digital pin 7 as an output
}

void loop() {
  // 👇🏻 Put your main code here, to run repeatedly:
  digitalWrite(7, HIGH);   // 👈🏻 turn the LED on (HIGH is the voltage level)
  delay(500);             // 👈🏻 wait for a second
  digitalWrite(7, LOW);    // 👈🏻 turn the LED off by making the voltage LOW
  delay(1500);             // 👈🏻 wait for a second
}
