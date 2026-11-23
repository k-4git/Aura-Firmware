#include <Wire.h>

#define SLAVE_ADDR 0x42

volatile uint8_t rxBuf[32];
volatile uint8_t rxLen = 0;
volatile bool newData = false;
volatile uint32_t rxCount = 0;

void onReceive(int n) {
  rxLen = 0;
  while (Wire.available() && rxLen < sizeof(rxBuf)) {
    rxBuf[rxLen++] = Wire.read();
  }
  // drain anything that didn't fit
  while (Wire.available()) Wire.read();

  if (rxLen > 0) {
    digitalWrite(LED_BUILTIN, rxBuf[0] ? HIGH : LOW);
  }
  rxCount++;
  newData = true;
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_BUILTIN, OUTPUT);

  Wire.begin(SLAVE_ADDR);
  digitalWrite(SDA, LOW);   // disable internal pull-ups (board provides 3.3V pull-ups)
  digitalWrite(SCL, LOW);
  Wire.onReceive(onReceive);

  Serial.print("I2C slave ready at 0x");
  Serial.println(SLAVE_ADDR, HEX);
}

void loop() {
  static uint32_t lastReport = 0;

  if (newData) {
    // copy with interrupts off so the callback can't change it mid-read
    uint8_t buf[32];
    uint8_t len;
    uint32_t count;
    noInterrupts();
    len = rxLen;
    count = rxCount;
    for (uint8_t i = 0; i < len; i++) buf[i] = rxBuf[i];
    newData = false;
    interrupts();

    Serial.print("[");
    Serial.print(millis());
    Serial.print(" ms] RX #");
    Serial.print(count);
    Serial.print(": ");
    for (uint8_t i = 0; i < len; i++) {
      Serial.print("0x");
      if (buf[i] < 0x10) Serial.print('0');
      Serial.print(buf[i], HEX);
      Serial.print(' ');
    }
    Serial.print("-> LED ");
    Serial.println(buf[0] ? "ON" : "OFF");
  }

  // every 5 s, say whether anything has arrived
  if (millis() - lastReport > 5000) {
    lastReport = millis();
    noInterrupts();
    uint32_t c = rxCount;
    interrupts();
    if (c == 0) {
      Serial.println("No data received yet. Check wiring, GND, address and pull-ups.");
    }
  }
}