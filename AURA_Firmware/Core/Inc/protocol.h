/* =============================================================================
 * protocol.h  -  what the data bytes of each CAN message mean
 * =============================================================================
 *
 * This header file defines the data layout & bytes of each CAN message 
 *
 * The CAN IDs themselves are settings: see config.can_id in configuration.c.
 *
 *   Part 1  command codes and error codes (sent back in the 0x400 / 0x404 replies)
 *   Part 2  one struct per CAN message, one named field per data byte
 *
 * Key terms for this header file:
 *   PWM output 1 to 32 one relay-control output, numbered the way the PC sees it
 *   PWM board 1/2   the PCA9685 on I2C1 (outputs 1..16) / I2C2 (outputs 17..32)
 *   channel 0 to 15   one output of ONE PCA9685 chip, numbered the way the chip sees it
 *   DLC             "data length code" = number of data bytes in a CAN frame (0..8)
 *   Start State     normal operation: every command is handled
 *   Stop State      every PWM output is OFF and only Start/Stop is handled
 * ========================================================================== */
#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>

/* -----------------------------------------------------------------------------
 * Part 1. Codes
 * -------------------------------------------------------------------------- */

/* Command codes: data[0] of every reply says which command it answers. */
#define PROTOCOL_COMMAND_PWM_STATE     0x00u   /* reply to PWM State  (0x200) */
#define PROTOCOL_COMMAND_DUTY_CYCLE    0x01u   /* reply to Duty Cycle (0x300) */
#define PROTOCOL_COMMAND_START_STOP    0x02u   /* reply to Start/Stop (0x100) */

/* Error codes: data[1] of a Status Error (0x404) reply says why it failed. */
#define PROTOCOL_ERROR_NONE            0x00u   /* no error: used inside the code only, never sent */
#define PROTOCOL_ERROR_BAD_FRAME       0x01u   /* wrong number of data bytes, or a value that is not allowed */
#define PROTOCOL_ERROR_BOARD_1_FAILED  0x02u   /* PWM board 1 (I2C1) did not answer */
#define PROTOCOL_ERROR_BOARD_2_FAILED  0x03u   /* PWM board 2 (I2C2) did not answer */
#define PROTOCOL_ERROR_BOTH_FAILED     0x04u   /* neither PWM board answered        */
/* 0x05 is retired (it used to mean "unknown ID"). Do not reuse it.
 * A CAN ID we do not use is ignored with no reply, because other devices share the bus. */
#define PROTOCOL_ERROR_STOP_STATE      0x06u   /* in the Stop State: only Start/Stop is accepted */

/* The only two allowed values of the Start/Stop data byte. */
#define PROTOCOL_START_VALUE           0xFFu   /* all ones : go to the Start State */
#define PROTOCOL_STOP_VALUE            0x00u   /* all zeros: go to the Stop State  */

/* -----------------------------------------------------------------------------
 * Part 2. Message layouts: the data bytes of each CAN frame
 * Every field is one byte, so the compiler adds no padding and a struct can be
 * copied straight from or to the frame's data bytes.
 * -------------------------------------------------------------------------- */

/* Start/Stop (0x100): 1 data byte. */
typedef struct {
    uint8_t start;         /* data[0]  FF = go to the Start State, 00 = go to the Stop State */
} ProtocolStartStopMessage;

/* PWM State (0x200): 4 data bytes = ONE 32-bit number, lowest byte on the RIGHT.
 *   PWM pin n is bit (n-1) of the number. 1 = on, 0 = off.
 *   Example: PWM pin 3 only = 0x00000004 = data 00 00 00 04 */
typedef struct {
    uint8_t pins_25_32;    /* data[0]  highest byte: PWM pins 25..32 (bit 0 = pin 25) */
    uint8_t pins_17_24;    /* data[1]  PWM pins 17..24 (bit 0 = pin 17)                */
    uint8_t pins_9_16;     /* data[2]  PWM pins  9..16 (bit 0 = pin 9)                 */
    uint8_t pins_1_8;      /* data[3]  lowest byte: PWM pins 1..8 (bit 0 = pin 1)      */
} ProtocolPwmStateMessage;

/* Duty Cycle (0x300): 1 data byte. */
typedef struct {
    uint8_t duty_cycle;    /* data[0]  00 = 0%, 80 = about 50%, FF = 100% */
} ProtocolDutyCycleMessage;

/* Status OK (0x400): 1 data byte. */
typedef struct {
    uint8_t command;       /* data[0]  PROTOCOL_COMMAND_* that worked */
} ProtocolStatusOkMessage;

/* Status Error (0x404): 2 data bytes. */
typedef struct {
    uint8_t command;       /* data[0]  PROTOCOL_COMMAND_* that failed */
    uint8_t error;         /* data[1]  PROTOCOL_ERROR_* saying why    */
} ProtocolStatusErrorMessage;

/* Expected number of data bytes (DLC) of each command, taken from its struct,
 * so the two can never disagree. */
#define PROTOCOL_DLC_START_STOP  ((uint8_t)sizeof(ProtocolStartStopMessage))
#define PROTOCOL_DLC_PWM_STATE   ((uint8_t)sizeof(ProtocolPwmStateMessage))
#define PROTOCOL_DLC_DUTY_CYCLE  ((uint8_t)sizeof(ProtocolDutyCycleMessage))

/* Build-time checks: the build stops if a struct is not the size the protocol says. */
_Static_assert(sizeof(ProtocolStartStopMessage)   == 1, "Start/Stop must be 1 byte");
_Static_assert(sizeof(ProtocolPwmStateMessage)    == 4, "PWM State must be 4 bytes");
_Static_assert(sizeof(ProtocolDutyCycleMessage)   == 1, "Duty Cycle must be 1 byte");
_Static_assert(sizeof(ProtocolStatusOkMessage)    == 1, "Status OK must be 1 byte");
_Static_assert(sizeof(ProtocolStatusErrorMessage) == 2, "Status Error must be 2 bytes");

#endif /* PROTOCOL_H */
