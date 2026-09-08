// Diagnostic sketch: scan the PicoBricks I2C bus and report every device found.
// Expected on a newer board: 0x3C (SSD1306 OLED) and 0x70 (SHTC3 temp/humidity).

#include <Wire.h>

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 4000) { }
  Wire.begin();
}

void loop() {
  Serial.println("--- I2C scan ---");
  int found = 0;

  for (uint8_t address = 1; address < 127; address++) {
    Wire.beginTransmission(address);
    if (Wire.endTransmission() == 0) {
      Serial.print("Device at 0x");
      if (address < 16) Serial.print("0");
      Serial.println(address, HEX);
      found++;
    }
  }

  Serial.print("Total devices: ");
  Serial.println(found);
  delay(3000);
}
