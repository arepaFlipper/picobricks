void setup() {
  // 👇🏻 Put your setup code here, to run once:
  pinMode(7, OUTPUT); // 👈🏻 initialize digital pin 7 as an output
  pinMode(10, INPUT); // 👈🏻 initialize digital pin 10 as an input
}

void loop() {
  // 👇🏻 Put your main code here, to run repeatedly:
  if (digitalRead(10) == 1) { // 🔦 check if the button is pressed
    digitalWrite(7, HIGH);    // 💡 turn LED on
  } else {
    digitalWrite(7, LOW);     // 😴 turn LED off
  }
  delay(40);
}
