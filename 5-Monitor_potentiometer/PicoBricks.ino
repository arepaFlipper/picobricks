void setup() {
  // put your setup code here, to run once:
  pinMode(7, OUTPUT);  // 💡 Use LED in pin 7
  pinMode(26, INPUT);  // 🎛️ Use Potentiometer knob in Pin 26
  Serial.begin(9600);  // start serial communication
}

void loop() {
  int pot_val = analogRead(26);                 // 👓 Read the value from the potentiometer
  int led_val = map(pot_val, 0, 1023, 0, 255);  // 🗺️ map the value from 0 t
  analogWrite(7, led_val);                      // 🪛 Set the potentiometer's value on the L
  Serial.println(led_val);
  delay(100);  // ⌛ 10 Hz — fast enough for the graph to look continuous
}
