#include <Wire.h>
#include <string.h>
#include <picobricks.h>
#include "ACROBOTIC_SSD1306.h"

// 🌡️ This kit is a PicoBricks **V2**, and that changes both halves of this
//    chapter. The DHT11 that used to sit on GP11 was replaced by a Sensirion
//    SHTC3 on I2C, and the fan is no longer a bare GPIO either - it hangs off
//    the I2C motor driver. Scanning GP4/GP5 on this board answers with exactly
//    three devices, which is the whole story: 0x22 (motor), 0x3c (OLED),
//    0x70 (SHTC3). GP11 and GP21 are unused.
//
//    The V1 sketch this chapter started from - `DHT11 dht(11)` plus
//    `digitalWrite(21, HIGH)` - compiles and uploads here without a murmur and
//    then does nothing at all, because neither peripheral is on those pins.
//    See README.md for how to tell the two revisions apart.

#define SHTC3_ADDR  0x70   // 🌡️ temperature / humidity, on the shared I2C bus
#define FAN_MOTOR   1      // 🪭 DC output 1 of the 0x22 motor driver
#define FAN_SPEED   255    //    0-255, fed to the driver's own PWM
#define FAN_DIR     1      //    0 and 1 are the two directions

#define LIMIT_TEMPERATURE  27.0f   // 🔥 fan comes on above this
#define FAN_HYSTERESIS      1.0f   // ❄️ ...and goes off a degree below it

// 🌡️ The SHTC3's rated range. A reading outside it is not a cold room, it is a
//    bad frame - see sensorPresent() for why that has to be caught by hand.
#define TEMP_MIN_C  -40.0f
#define TEMP_MAX_C  125.0f

// ⏱️ Each of the two measurements below carries its own delay(100) inside the
//    library, so the real loop period is this plus roughly 200 ms.
#define SAMPLE_MS   800

// 🖥️ The 128x64 panel with the default 8x8 font is 16 columns by 8 rows. Labels
//    live at column 0 and never change; values are right-aligned into the ten
//    columns to their right, so the units stay in a straight line as the digits
//    come and go.
#define VALUE_COL   6
#define VALUE_W     10
#define ROW_TITLE   0
#define ROW_TEMP    2
#define ROW_HUM     3
#define ROW_LIMIT   4
#define ROW_FAN     6

static SHTC3       shtc(SHTC3_ADDR);
static motorDriver motor;

static bool fanOn = false;

// 🖊️ What is currently on the glass. ACROBOTIC_SSD1306 has no framebuffer, so
//    every putString() is I2C traffic on the one bus the sensor and the motor
//    driver also share. Each field is therefore pushed only when its *rendered
//    text* changes, which for a room at rest is almost never.
static char shownTemp[VALUE_W + 1];
static char shownHum[VALUE_W + 1];
static char shownFan[VALUE_W + 1];

// 🔢 Right-aligned into the value field from integer tenths, so the result does
//    not depend on whether this core's printf happens to link float support.
//    The sign is carried in the scratch string rather than by `t / 10`, which
//    would render -0.5 as "0.5" - truncation towards zero drops the only place
//    the minus was recorded.
static void fmtTemp(char *out, size_t n, float celsius) {
  long t = lroundf(celsius * 10.0f);
  char num[12];
  snprintf(num, sizeof num, "%s%ld.%ld", t < 0 ? "-" : "", labs(t) / 10, labs(t) % 10);
  snprintf(out, n, "%*s%c", VALUE_W - 1, num, 'C');
}

static void fmtPercent(char *out, size_t n, float percent) {
  snprintf(out, n, "%*ld%%", VALUE_W - 1, lroundf(percent));
}

static void fmtText(char *out, size_t n, const char *text) {
  snprintf(out, n, "%*s", VALUE_W, text);
}

static void drawField(uint8_t row, char *shown, const char *text) {
  if (strcmp(shown, text) == 0) return;   // 🤫 unchanged: stay off the bus
  oled.setTextXY(row, VALUE_COL);
  oled.putString(text);
  strncpy(shown, text, VALUE_W);
  shown[VALUE_W] = '\0';
}

// 🔌 Did the sensor acknowledge its address? This has to be asked explicitly:
//    SHTC3::readTemperature() reads into an *uninitialised* stack buffer and
//    never checks how many bytes actually arrived, so a sensor that does not
//    answer yields whatever happened to be on the stack - which can easily look
//    like an ordinary room temperature. A zero-length write is the same probe
//    i2c.scan() uses, and that is what found 0x70 here in the first place.
static bool sensorPresent() {
  Wire.beginTransmission(SHTC3_ADDR);
  return Wire.endTransmission() == 0;
}

static bool plausible(float celsius, float humidity) {
  return !isnan(celsius) && celsius >= TEMP_MIN_C && celsius <= TEMP_MAX_C
      && !isnan(humidity) && humidity >= 0.0f && humidity <= 100.0f;
}

void setup() {
  Serial.begin(115200);

  // 🔌 GP4/GP5 are this core's default Wire pins, and all three devices sit on
  //    them. SHTC3::begin() and motorDriver::dc() each call Wire.begin()
  //    themselves, so this line is strictly redundant - it is here to make the
  //    shared bus visible at the top of the sketch rather than buried in a
  //    constructor.
  Wire.begin();

  oled.init();
  oled.clearDisplay();

  // 🖥️ The chrome is drawn once. "SMART COOLER" is 12 characters, so column 2
  //    centres it across the 16.
  oled.setTextXY(ROW_TITLE, 2);
  oled.putString("SMART COOLER");
  oled.setTextXY(ROW_TEMP,  0); oled.putString("Temp");
  oled.setTextXY(ROW_HUM,   0); oled.putString("Humid");
  oled.setTextXY(ROW_LIMIT, 0); oled.putString("Limit");
  oled.setTextXY(ROW_FAN,   0); oled.putString("Fan");

  char buf[VALUE_W + 1];
  fmtTemp(buf, sizeof buf, LIMIT_TEMPERATURE);
  oled.setTextXY(ROW_LIMIT, VALUE_COL);
  oled.putString(buf);                    // 🎯 a constant: drawn once, never again

  shtc.begin();                           // 🌡️ wakes the sensor, costs ~500 ms
  motor.dc(FAN_MOTOR, 0, FAN_DIR);        // 🪭 start from a known-stopped fan
}

void loop() {
  float celsius = 0.0f, humidity = 0.0f;
  bool  ok = sensorPresent();

  if (ok) {
    // 🌡️ Two separate measurements, because the library issues a fresh 0x7866
    //    for each getter even though one of them returns both values. Costs an
    //    extra 100 ms per loop and buys readable call sites.
    celsius  = shtc.readTemperature();
    humidity = shtc.readHumidity();
    ok = plausible(celsius, humidity);
  }

  char buf[VALUE_W + 1];

  if (!ok) {
    fmtText(buf, sizeof buf, "ERR");
    drawField(ROW_TEMP, shownTemp, buf);
    drawField(ROW_HUM,  shownHum,  buf);
    Serial.println("SHTC3 did not answer on 0x70");

    // 🪭 The fan is deliberately left exactly as it is, and the Fan row keeps
    //    showing that state because it is still true. Cutting the fan on one
    //    dropped frame would be the worse lie: the last temperature we actually
    //    know about still justifies the current state, and the next good
    //    reading is under a second away.
    delay(SAMPLE_MS);
    return;
  }

  // 🔥❄️ One threshold with no deadband makes a room sitting at the limit
  //      chatter the fan on and off every single loop - the sensor reports to
  //      0.01 °C and the last digits wander on their own. So the fan holds
  //      until the temperature has come a whole degree back down.
  bool want = fanOn ? (celsius > LIMIT_TEMPERATURE - FAN_HYSTERESIS)
                    : (celsius > LIMIT_TEMPERATURE);

  if (want != fanOn) {
    fanOn = want;
    // 🪭 Sent only on a change. The driver latches the last command, so
    //    re-sending it every loop would add bus traffic and change nothing.
    motor.dc(FAN_MOTOR, fanOn ? FAN_SPEED : 0, FAN_DIR);
  }

  fmtTemp(buf, sizeof buf, celsius);                drawField(ROW_TEMP, shownTemp, buf);
  fmtPercent(buf, sizeof buf, humidity);            drawField(ROW_HUM,  shownHum,  buf);
  fmtText(buf, sizeof buf, fanOn ? "ON" : "OFF");   drawField(ROW_FAN,  shownFan,  buf);

  // 📻 Serial.print(value, digits) rather than printf("%f"), for the same
  //    reason fmtTemp() counts in tenths.
  Serial.print("Temp: ");    Serial.print(celsius, 1);
  Serial.print(" C  Hum: "); Serial.print(humidity, 0);
  Serial.print(" %  Fan: "); Serial.println(fanOn ? "ON" : "OFF");

  delay(SAMPLE_MS);
}
