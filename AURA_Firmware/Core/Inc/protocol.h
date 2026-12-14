/* protocol.h
 * The ONE place where the CAN protocol lives.
 * Everything here matches the "Protocol" tab of the spreadsheet, row for row:
 *   1. the CAN IDs
 *   2. the command and error codes
 *   3. one struct per message, one named field per data byte
 *
 * Words used in this project:
 *   PWM pin 1..32   one output of the two boards (what the PC talks about)
 *   channel 0..15   one output of ONE PCA9685 chip (what the chip talks about)
 *   PWM pin n  =  board (n-1)/16, channel (n-1)%16
 *   LED1 / LED3     the two status LEDs on the PCB (CAN RX / CAN TX)
 */
#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>

/* ------------------------------------------------------------------ */
/* 1. CAN IDs (standard 11-bit)                                       */
/* ------------------------------------------------------------------ */
#define PROTO_ID_START_STOP   0x100u   /* PC -> STM32 : go to Start State / Stop State */
#define PROTO_ID_PWM_STATE    0x200u   /* PC -> STM32 : 32 PWM pin bits     */
#define PROTO_ID_DUTY_CYCLE   0x300u   /* PC -> STM32 : Duty Cycle          */
#define PROTO_ID_STATUS_OK    0x400u   /* STM32 -> PC : command worked      */
#define PROTO_ID_STATUS_ERR   0x404u   /* STM32 -> PC : command failed      */

/* ------------------------------------------------------------------ */
/* 2. Codes                                                           */
/* ------------------------------------------------------------------ */
/* Command codes: first byte of a status frame says which command it answers */
#define PROTO_CMD_PWM_STATE   0x00u
#define PROTO_CMD_DUTY_CYCLE  0x01u
#define PROTO_CMD_START_STOP  0x02u

/* Error codes: second byte of a 0x404 frame says why it failed */
#define PROTO_ERR_NONE        0x00u    /* internal only, never sent on the bus */
#define PROTO_ERR_BAD_FRAME   0x01u    /* wrong number of data bytes (DLC), or a bad value */
#define PROTO_ERR_I2C1        0x02u    /* I2C1 PCA9685 did not answer          */
#define PROTO_ERR_I2C2        0x03u    /* I2C2 PCA9685 did not answer          */
#define PROTO_ERR_BOTH        0x04u    /* neither PCA9685 answered             */
/* 0x05 is retired: it used to mean "unknown ID". An ID we do not use is now
 * ignored (no reply), because other devices share the bus. Do not reuse 0x05. */
#define PROTO_ERR_STOP_STATE  0x06u    /* in the Stop State: only 0x100 is accepted */

/* Values of the 0x100 Start/Stop byte */
#define PROTO_START_VALUE     0xFFu    /* all ones : go to the Start State (normal operation) */
#define PROTO_STOP_VALUE      0x00u    /* all zeros: go to the Stop State                    */

/* Hardware sizes */
#define PROTO_NUM_BOARDS      2u       /* board 0 = I2C1, board 1 = I2C2 */
#define PROTO_PINS_PER_BOARD  16u      /* PWM pins 1..16 on I2C1, 17..32 on I2C2 */

/* Power-up state */
#define PROTO_DEFAULT_DUTY    0x80u    /* 0x80 = 128 = about 50% */
#define PROTO_POWER_UP_IN_START_STATE 0u   /* 0 = power up in the Stop State (send 0x100 FF to start), 1 = power up in the Start State */

/* ------------------------------------------------------------------ */
/* 3. Message layouts (the data bytes of each frame)                  */
/*    Every field is one byte, so there is no padding to worry about. */
/* ------------------------------------------------------------------ */

/* 0x100 Start/Stop, 1 byte. */
typedef struct {
    uint8_t start;         /* data[0]  FF = Start State, 00 = Stop State */
} ProtoStartStopMsg;

/* 0x200 PWM State, 4 bytes = one 32-bit number sent LITTLE-ENDIAN:
 * data[0] is the lowest byte. Within a byte, bit 0 is the lowest pin.
 * PWM pin n is bit (n-1) of the 32-bit number. 1 = on, 0 = off.
 *   pin 3 only  ->  0x00000004  ->  data = 04 00 00 00 */
typedef struct {
    uint8_t pins_1_8;      /* data[0]  PWM pins  1..8   -> I2C1 channels 0..7  (bit 0 = pin 1)  */
    uint8_t pins_9_16;     /* data[1]  PWM pins  9..16  -> I2C1 channels 8..15 (bit 0 = pin 9)  */
    uint8_t pins_17_24;    /* data[2]  PWM pins 17..24  -> I2C2 channels 0..7  (bit 0 = pin 17) */
    uint8_t pins_25_32;    /* data[3]  PWM pins 25..32  -> I2C2 channels 8..15 (bit 0 = pin 25) */
} ProtoPwmStateMsg;

/* 0x300 Set Duty Cycle, 1 byte: 0x00 = 0%, 0xFF = 100%. */
typedef struct {
    uint8_t duty;          /* data[0] */
} ProtoDutyCycleMsg;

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
#define PROTO_DLC_START_STOP  ((uint8_t)sizeof(ProtoStartStopMsg))
#define PROTO_DLC_PWM_STATE   ((uint8_t)sizeof(ProtoPwmStateMsg))
#define PROTO_DLC_DUTY_CYCLE  ((uint8_t)sizeof(ProtoDutyCycleMsg))

_Static_assert(sizeof(ProtoStartStopMsg) == 1, "0x100 must be 1 byte");
_Static_assert(sizeof(ProtoPwmStateMsg)  == 4, "0x200 must be 4 bytes");
_Static_assert(sizeof(ProtoDutyCycleMsg) == 1, "0x300 must be 1 byte");
_Static_assert(sizeof(ProtoStatusOkMsg)  == 1, "0x400 must be 1 byte");
_Static_assert(sizeof(ProtoStatusErrMsg) == 2, "0x404 must be 2 bytes");

#endif /* PROTOCOL_H */
