/* protocol.h
 * The ONE place where the CAN protocol lives.
 * Everything here matches the "Protocol" tab of the spreadsheet, row for row:
 *   1. the CAN IDs
 *   2. the command and error codes
 *   3. one struct per message, one named field per data byte
 */
#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>

/* ------------------------------------------------------------------ */
/* 1. CAN IDs (standard 11-bit)                                       */
/* ------------------------------------------------------------------ */
#define PROTO_ID_LED_STATE    0x200u   /* PC -> STM32 : 32 LED bits         */
#define PROTO_ID_DUTY         0x300u   /* PC -> STM32 : Duty Cycle          */
#define PROTO_ID_STATUS_OK    0x400u   /* STM32 -> PC : command worked      */
#define PROTO_ID_STATUS_ERR   0x404u   /* STM32 -> PC : command failed      */

/* ------------------------------------------------------------------ */
/* 2. Codes                                                           */
/* ------------------------------------------------------------------ */
/* Command codes: first byte of a status frame says which command it answers */
#define PROTO_CMD_LED_STATE   0x00u
#define PROTO_CMD_DUTY        0x01u
#define PROTO_CMD_UNKNOWN     0xFFu    /* the ID was not a command we know (no command code exists) */

/* Error codes: second byte of a 0x404 frame says why it failed */
#define PROTO_ERR_NONE        0x00u    /* internal only, never sent on the bus */
#define PROTO_ERR_BAD_FRAME   0x01u    /* wrong number of data bytes (DLC)     */
#define PROTO_ERR_I2C1        0x02u    /* I2C1 PCA9685 did not answer          */
#define PROTO_ERR_I2C2        0x03u    /* I2C2 PCA9685 did not answer          */
#define PROTO_ERR_BOTH        0x04u    /* neither PCA9685 answered             */
#define PROTO_ERR_UNKNOWN_ID  0x05u    /* no command exists for that CAN ID    */

/* Hardware sizes */
#define PROTO_NUM_BOARDS      2u       /* board 0 = I2C1, board 1 = I2C2 */
#define PROTO_LEDS_PER_BOARD  16u      /* LEDs 1..16 on I2C1, 17..32 on I2C2 */

/* Power-up Duty Cycle: 0x80 = 128 = about 50% */
#define PROTO_DEFAULT_DUTY    0x80u

/* ------------------------------------------------------------------ */
/* 3. Message layouts (the data bytes of each frame)                  */
/*    Every field is one byte, so there is no padding to worry about. */
/* ------------------------------------------------------------------ */

/* 0x200 LED State, 4 bytes. One bit per LED, MSB first:
 * bit 7 of a byte is the lowest LED number that byte controls. 1 = on. */
typedef struct {
    uint8_t leds_1_8;      /* data[0]  LEDs  1..8   -> I2C1 pins 0..7  */
    uint8_t leds_9_16;     /* data[1]  LEDs  9..16  -> I2C1 pins 8..15 */
    uint8_t leds_17_24;    /* data[2]  LEDs 17..24  -> I2C2 pins 0..7  */
    uint8_t leds_25_32;    /* data[3]  LEDs 25..32  -> I2C2 pins 8..15 */
} ProtoLedStateMsg;

/* 0x300 Set Duty Cycle, 1 byte: 0x00 = 0%, 0xFF = 100%. */
typedef struct {
    uint8_t duty;          /* data[0] */
} ProtoDutyMsg;

/* 0x400 Status OK, 1 byte. */
typedef struct {
    uint8_t command;       /* data[0]  PROTO_CMD_* that just worked */
} ProtoStatusOkMsg;

/* 0x404 Status Error, 2 bytes. */
typedef struct {
    uint8_t command;       /* data[0]  PROTO_CMD_* that just failed */
    uint8_t error;         /* data[1]  PROTO_ERR_* reason           */
} ProtoStatusErrMsg;

/* Data lengths (DLC) come straight from the structs, so they cannot drift. */
#define PROTO_DLC_LED_STATE   ((uint8_t)sizeof(ProtoLedStateMsg))
#define PROTO_DLC_DUTY        ((uint8_t)sizeof(ProtoDutyMsg))

_Static_assert(sizeof(ProtoLedStateMsg)  == 4, "0x200 must be 4 bytes");
_Static_assert(sizeof(ProtoDutyMsg)      == 1, "0x300 must be 1 byte");
_Static_assert(sizeof(ProtoStatusOkMsg)  == 1, "0x400 must be 1 byte");
_Static_assert(sizeof(ProtoStatusErrMsg) == 2, "0x404 must be 2 bytes");

#endif /* PROTOCOL_H */
