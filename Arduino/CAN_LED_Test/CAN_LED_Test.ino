#include <SPI.h>
#include <mcp2515.h>

MCP2515 mcp2515(10);
struct can_frame txMsg;
uint8_t ledState = 0;
uint8_t seq = 0;
//Send LED commands to PCB over CAN
void setup() {
  Serial.begin(115200);
  mcp2515.reset();
  if (mcp2515.setBitrate(CAN_500KBPS, MCP_8MHZ) != MCP2515::ERROR_OK) Serial.println("setBitrate FAILED");
  if (mcp2515.setNormalMode() != MCP2515::ERROR_OK) Serial.println("setNormalMode FAILED");

  txMsg.can_id = 0x100;
  txMsg.can_dlc = 2;      // data[0] = LED state, data[1] = sequence counter
}

void loop() {
  ledState = !ledState;
  txMsg.data[0] = ledState;
  txMsg.data[1] = seq++;

  MCP2515::ERROR err = mcp2515.sendMessage(&txMsg);
  Serial.print("TX seq=");
  Serial.print(txMsg.data[1]);
  Serial.print(" LED3=");
  Serial.print(ledState);
  Serial.print(err == MCP2515::ERROR_OK ? " OK" : " ERROR ");
  if (err != MCP2515::ERROR_OK) Serial.print(err);
  Serial.println();
  delay(1000);
}