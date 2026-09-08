#include <Wire.h>
#include <picobricks.h>
#include "ACROBOTIC_SSD1306.h"

// Newer PicoBricks boards (June/July 2024 onward) replaced the DHT11 on GP11
// with a Sensirion SHTC3 on the I2C bus at address 0x70.
#define SHTC3_ADDR 0x70

SHTC3 shtc(SHTC3_ADDR);
float temperature;
float humidity;

void setup() {
  Serial.begin(115200);
  shtc.begin();  // also calls Wire.begin() and wakes the sensor
  oled.init();
  oled.clearDisplay();
}

void loop() {
  temperature = shtc.readTemperature();
  humidity = shtc.readHumidity();

  Serial.print("Temp: ");
  Serial.print(temperature);
  Serial.print(" C  ");
  Serial.print("Humidity: ");
  Serial.print(humidity);
  Serial.println(" %");

  oled.setTextXY(1, 1);
  oled.putString("Temperature: ");
  oled.setTextXY(2, 2);
  oled.putString(String(temperature) + " C  ");

  oled.setTextXY(3, 1);
  oled.putString("Humidity: ");
  oled.setTextXY(4, 2);
  oled.putString(String(humidity) + " %  ");

  delay(1000);
}
