/* =============================================================================
 * protocol.h  -  the CAN protocol, in ONE place
 * =============================================================================
 * Everything in this file matches the "Protocol" tab of the spreadsheet:
 *   Part 1  the CAN IDs
 *   Part 2  the command codes and error codes
 *   Part 3  one struct per CAN message, with one named field per data byte
 *
 * Words used in the whole project:
 *   PWM pin 1..32   one output, numbered the way the PC sees it
 *   board 0 / 1     board 0 is the PCA9685 on I2C1, board 1 is the PCA9685 on I2C2
 *   channel 0..15   one output of ONE PCA9685 chip, numbered the way the chip sees it
 *                   PWM pin n  =  board (n-1)/16, channel (n-1)%16
 *   LED1 / LED3     the two status LEDs on the PCB (CAN RX / CAN TX)
 *   DLC             "data length code" = number of data bytes in a CAN frame (0..8)
 *   Start State     normal operation: every command is handled
 *   Stop State      only 0x100 is handled; the outputs hold their last value
 * ========================================================================== */
#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>

/* -----------------------------------------------------------------------------
 * Part 1. CAN IDs (standard 11-bit IDs)
 * -------------------------------------------------------------------------- */
#define PROTO_ID_START_STOP   0x100u   /* PC -> STM32 : go to the Start State or the Stop State */
#define PROTO_ID_PWM_STATE    0x200u   /* PC -> STM32 : which of the 32 PWM pins are on          */
#define PROTO_ID_DUTY_CYCLE   0x300u   /* PC -> STM32 : how bright the pins that are on are      */
#define PROTO_ID_STATUS_OK    0x400u   /* STM32 -> PC : the last command worked                  */
#define PROTO_ID_STATUS_ERR   0x404u   /* STM32 -> PC : the last command failed, and why         */

/* -----------------------------------------------------------------------------
 * Part 2. Codes
 * -------------------------------------------------------------------------- */

/* Command codes. The first data byte of every 0x400 / 0x404 reply is one of
 * these, so the PC knows which command the reply belongs to. */
#define PROTO_CMD_PWM_STATE   0x00u    /* reply to 0x200 */
#define PROTO_CMD_DUTY_CYCLE  0x01u    /* reply to 0x300 */
#define PROTO_CMD_START_STOP  0x02u    /* reply to 0x100 */

/* Error codes. The second data byte of a 0x404 reply is one of these. */
#define PROTO_ERR_NONE        0x00u    /* "no error": used inside the code only, never sent      */
#define PROTO_ERR_BAD_FRAME   0x01u    /* wrong number of data bytes, or a value that is not allowed */
#define PROTO_ERR_I2C1        0x02u    /* the PCA9685 on I2C1 did not answer                     */
#define PROTO_ERR_I2C2        0x03u    /* the PCA9685 on I2C2 did not answer                     */
#define PROTO_ERR_BOTH        0x04u    /* neither PCA9685 answered                               */
/* 0x05 is retired. It used to mean "unknown ID". A CAN ID we do not use is now
 * ignored with no reply, because other devices share the bus. Do not reuse 0x05. */
#define PROTO_ERR_STOP_STATE  0x06u    /* we are in the Stop State, so only 0x100 is accepted    */

/* The only two allowed values of the 0x100 data byte. */
#define PROTO_START_VALUE     0xFFu    /* all ones : go to the Start State (normal operation) */
#define PROTO_STOP_VALUE      0x00u    /* all zeros: go to the Stop State                    */

/* Hardware sizes. */
#define PROTO_NUM_BOARDS      2u       /* board 0 = I2C1 (PWM pins 1..16), board 1 = I2C2 (PWM pins 17..32) */
#define PROTO_PINS_PER_BOARD  16u      /* one PCA9685 has 16 channels */

/* What the device does right after power-up. */
#define PROTO_DEFAULT_DUTY            0x80u   /* Duty Cycle at power-up: 0x80 = 128 = about 50% */
#define PROTO_POWER_UP_IN_START_STATE 0u      /* 0 = power up in the Stop State (the PC must send 0x100 FF first)
                                                 1 = power up in the Start State */

/* -----------------------------------------------------------------------------
 * Part 3. Message layouts: the data bytes of each CAN frame
 * Every field is exactly one byte, so the compiler adds no padding and
 * the struct can be copied straight from / to the frame's data bytes.
 * -------------------------------------------------------------------------- */

/* 0x100 Start / Stop: 1 data byte. */
typedef struct {
    uint8_t start;         /* data[0]  FF = go to the Start State, 00 = go to the Stop State */
} ProtoStartStopMsg;

/* 0x200 PWM State: 4 data bytes = ONE 32-bit number, written the way you read it:
 * the LOWEST byte is on the RIGHT.
 *   PWM pin n is bit (n-1) of the 32-bit number. 1 = on, 0 = off.
 *   Inside each byte, bit 0 is the lowest pin.
 *   Example: PWM pin 3 only = 0x00000004 = data 00 00 00 04 */
typedef struct {
    uint8_t pins_25_32;    /* data[0]  PWM pins 25..32 -> I2C2 channels 8..15 (bit 0 = pin 25) */
    uint8_t pins_17_24;    /* data[1]  PWM pins 17..24 -> I2C2 channels 0..7  (bit 0 = pin 17) */
    uint8_t pins_9_16;     /* data[2]  PWM pins  9..16 -> I2C1 channels 8..15 (bit 0 = pin 9)  */
    uint8_t pins_1_8;      /* data[3]  PWM pins  1..8  -> I2C1 channels 0..7  (bit 0 = pin 1)  */
} ProtoPwmStateMsg;

/* 0x300 Set Duty Cycle: 1 data byte. */
typedef struct {
    uint8_t duty;          /* data[0]  00 = 0% (off), 80 = about 50%, FF = 100% (fully on) */
} ProtoDutyCycleMsg;

/* 0x400 Status OK: 1 data byte. */
typedef struct {
    uint8_t command;       /* data[0]  PROTO_CMD_* of the command that worked */
} ProtoStatusOkMsg;

/* 0x404 Status Error: 2 data bytes. */
typedef struct {
    uint8_t command;       /* data[0]  PROTO_CMD_* of the command that failed */
    uint8_t error;         /* data[1]  PROTO_ERR_* saying why it failed      */
} ProtoStatusErrMsg;

/* The expected number of data bytes (DLC) of each command comes straight from
 * its struct, so the two can never disagree. */
#define PROTO_DLC_START_STOP  ((uint8_t)sizeof(ProtoStartStopMsg))
#define PROTO_DLC_PWM_STATE   ((uint8_t)sizeof(ProtoPwmStateMsg))
#define PROTO_DLC_DUTY_CYCLE  ((uint8_t)sizeof(ProtoDutyCycleMsg))

/* Build-time checks: the build stops if a struct is not the size the protocol says. */
_Static_assert(sizeof(ProtoStartStopMsg) == 1, "0x100 must be 1 byte");
_Static_assert(sizeof(ProtoPwmStateMsg)  == 4, "0x200 must be 4 bytes");
_Static_assert(sizeof(ProtoDutyCycleMsg) == 1, "0x300 must be 1 byte");
_Static_assert(sizeof(ProtoStatusOkMsg)  == 1, "0x400 must be 1 byte");
_Static_assert(sizeof(ProtoStatusErrMsg) == 2, "0x404 must be 2 bytes");

#endif /* PROTOCOL_H */
