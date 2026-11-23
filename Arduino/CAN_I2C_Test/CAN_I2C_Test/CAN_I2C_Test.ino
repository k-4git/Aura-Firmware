#include <SPI.h>
#include <Wire.h>
#include <mcp2515.h>

#define DEBUG    1
#define I2C_ADDR 0x42
#define LED_PIN  7              // external LED, not D13 (SPI SCK)

MCP2515 mcp2515(10);
struct can_frame txMsg, rxMsg;

volatile uint8_t ledState = 0;

// I2C slave: STM32 writes the LED value
void onReceive(int n) {
  uint8_t v = 0;
  while (Wire.available()) v = Wire.read();
  ledState = v ? 1 : 0;
  digitalWrite(LED_PIN, ledState);
}

// I2C slave: STM32 reads the LED state back
void onRequest() {
  Wire.write(ledState);
}

void setup() {
#if DEBUG
  Serial.begin(115200);
#endif
  pinMode(LED_PIN, OUTPUT);

  Wire.begin(I2C_ADDR);
  digitalWrite(SDA, LOW);       // internal pull-ups off, board pulls up to 3.3 V
  digitalWrite(SCL, LOW);
  Wire.onReceive(onReceive);
  Wire.onRequest(onRequest);

  mcp2515.reset();
  mcp2515.setBitrate(CAN_500KBPS, MCP_8MHZ);   // MCP_16MHZ if your module has a 16 MHz crystal
  mcp2515.setNormalMode();

  txMsg.can_id  = 0x300;
  txMsg.can_dlc = 3;
  txMsg.data[0] = I2C_ADDR;
}

void loop() {
  static uint8_t  cmd = 0, seq = 0;
  static uint32_t lastTx = 0, sentAt = 0;
  static bool     waiting = false;

  // Send a command once per second
  if (millis() - lastTx >= 1000) {
    lastTx = millis();
    cmd = !cmd;
    txMsg.data[1] = cmd;
    txMsg.data[2] = ++seq;
    if (mcp2515.sendMessage(&txMsg) == MCP2515::ERROR_OK) {
      waiting = true;
      sentAt = millis();
#if DEBUG
      Serial.print("TX cmd=");  Serial.print(cmd);
      Serial.print(" seq=");    Serial.println(seq);
#endif
    }
  }

  // Check for a status frame from the STM32
  if (mcp2515.readMessage(&rxMsg) == MCP2515::ERROR_OK && rxMsg.can_id == 0x400 && rxMsg.can_dlc >= 4) {
    waiting = false;
#if DEBUG
    Serial.print("STATUS seq=");   Serial.print(rxMsg.data[3]);
    Serial.print(" code=");        Serial.print(rxMsg.data[0]);
    Serial.print(" cmd=");         Serial.print(rxMsg.data[1]);
    Serial.print(" readback=");    Serial.print(rxMsg.data[2]);
    Serial.println(rxMsg.data[0] == 0 ? "  -> LED CONFIRMED" : "  -> FAILED");
#endif
  }

  // No status within 250 ms
  if (waiting && millis() - sentAt > 250) {
    waiting = false;
#if DEBUG
    Serial.print("NO STATUS for seq="); Serial.println(seq);
#endif
  }
}