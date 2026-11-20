#include <SPI.h>
#include <mcp2515.h>

struct can_frame txMsg;
MCP2515 mcp2515(10);  // Chip select device 0

uint8_t ledState = 0;

//uint16_t pwmVal = 150;
//int16_t stepDir = 15;

void setup() {
  // put your setup code here, to run once:
  Serial.begin(115200);

  mcp2515.reset();
  mcp2515.setBitrate(CAN_500KBPS, MCP_8MHZ);
  mcp2515.setNormalMode();

  txMsg.can_id = 0x100;  //ID test
  txMsg.can_dlc = 1;     // Send Default of 1 byte data
}

void loop() {
  ledState = !ledState;  // toggle LED
  txMsg.data[0] = ledState;

  MCP2515::ERROR err = mcp2515.sendMessage(&txMsg);
  if (err == MCP2515::ERROR_OK) {
    Serial.print("Sent LED3 = ");
    Serial.println(ledState);

  } else {
    Serial.print("Tx ERROR: ");
    Serial.println(err);
  }
  //Should Return Erro 4 when no CAN deivces connected.
  delay(1000);
}
