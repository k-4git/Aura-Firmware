#include <Wire.h>

#define SLAVE_ADDR 0x42
#define LED_PIN 7          // external LED + resistor on D7

volatile uint8_t rxVal = 0;
volatile bool newData = false;
volatile uint32_t rxCount = 0;

void onReceive(int n) {
  while (Wire.available()) {
    rxVal = Wire.read();
  }
  digitalWrite(LED_PIN, rxVal ? HIGH : LOW);
  rxCount++;
  newData = true;
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);

  Wire.begin(SLAVE_ADDR);
  digitalWrite(SDA, LOW);   // internal pull-ups off, board pulls up to 3.3 V
  digitalWrite(SCL, LOW);
  Wire.onReceive(onReceive);

  Serial.print("I2C slave ready at 0x");
  Serial.println(SLAVE_ADDR, HEX);
}

void loop() {
  if (newData) {
    noInterrupts();
    uint8_t v = rxVal;
    uint32_t c = rxCount;
    newData = false;
    interrupts();

    Serial.print("RX #");
    Serial.print(c);
    Serial.print(": ");
    Serial.println(v ? "LED ON" : "LED OFF");
  }
}