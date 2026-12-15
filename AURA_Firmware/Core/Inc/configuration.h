/* =============================================================================
 * configuration.h  -  what each setting IS (the values are in configuration.c)
 * =============================================================================
 * TO CHANGE A SETTING, OPEN configuration.c. You should not need to edit this file.
 *
 * This file describes the settings: their names, types and allowed values.
 * Every other file reads the settings through the one global variable "config",
 * for example:   config.pwm_board_1.i2c_address
 *
 * Adding a new setting:
 *   1. add a field (with a comment) to the Configuration struct below
 *   2. give it a value in configuration.c
 *   3. if it can be wrong, add a check in Configuration_Check() in configuration.c
 *   4. add a row to the "Settings" table on the Firmware tab of the spreadsheet
 * ========================================================================== */
#ifndef CONFIGURATION_H
#define CONFIGURATION_H

#include <stdbool.h>
#include <stdint.h>

/* Firmware name and version, printed on COM4 at boot.
 * v0.x = still being tested on the bench. v1.0 = everything confirmed working.
 * Change the version here (and on the Firmware tab of the spreadsheet) for every release. */
#define FIRMWARE_NAME     "Aura Firmware"
#define FIRMWARE_VERSION  "v0.6"

/* PwmBoardSettings: the settings of one PCA9685 PWM board. */
typedef struct {
    uint8_t i2c_address;      /* 7-bit I2C address set by the solder jumpers on the board.
                                 Allowed: 0x40 .. 0x7F, but NOT 0x70 (reserved "all-call").
                                 Address = 0x40 + A0*0x01 + A1*0x02 + A2*0x04
                                                + A3*0x08 + A4*0x10 + A5*0x20         */
    bool    invert_output;    /* false = the PCA9685 pin goes HIGH when the output is on.
                                 true  = the pin goes LOW when the output is on
                                         (use this if the LED is wired from +V into the pin). */
} PwmBoardSettings;

/* CanIdSettings: the CAN ID of every message. Standard 11-bit IDs: 0x000 .. 0x7FF.
 * Every ID must be different. A lower ID wins when two nodes send at once. */
typedef struct {
    uint16_t start_stop;      /* PC -> STM32: go to the Start State or the Stop State */
    uint16_t pwm_state;       /* PC -> STM32: which of the 32 PWM pins are on          */
    uint16_t duty_cycle;      /* PC -> STM32: brightness of the pins that are on       */
    uint16_t status_ok;       /* STM32 -> PC: the last command worked                  */
    uint16_t status_error;    /* STM32 -> PC: the last command failed, and why         */
} CanIdSettings;

/* Configuration: every setting of the firmware, in one place. */
typedef struct {
    /* ---- 1. Power-up ---- */
    bool     power_up_in_start_state;  /* false = start in the Stop State (PC must send 0x100 FF first)
                                          true  = start in the Start State (commands work at once)    */
    uint8_t  power_up_duty_cycle;      /* Duty Cycle at power-up: 0x00 = 0%, 0x80 = about 50%, 0xFF = 100% */
    uint16_t pwm_frequency_hz;         /* PWM frequency of both PCA9685 boards. Allowed: 24 .. 1526 Hz */

    /* ---- 2. PWM boards ---- */
    PwmBoardSettings pwm_board_1;      /* the board on I2C1: PWM pins 1 .. 16  */
    PwmBoardSettings pwm_board_2;      /* the board on I2C2: PWM pins 17 .. 32 */

    /* ---- 3. CAN IDs ---- */
    CanIdSettings can_id;

    /* ---- 4. Status LEDs (LED1 = CAN RX, LED3 = CAN TX) ---- */
    bool     status_leds_active_high;  /* true  = the LED lights when its pin is HIGH
                                          false = the LED lights when its pin is LOW  */
    uint16_t status_led_on_ms;         /* how long one blink stays lit, in milliseconds        */
    uint16_t status_led_off_ms;        /* dark gap after each blink, so blinks can be counted  */

    /* ---- 5. Debug printing on COM4 (USART1, 115200 baud) ---- */
    bool     print_debug_messages;     /* true = print every CAN frame, every reply and the I2C scan */
    bool     print_can_errors;         /* true = print the CAN error counters when they change       */

    /* ---- 6. CAN timing ---- */
    uint16_t can_ack_timeout_ms;       /* a reply nobody acknowledges is cancelled after this long */
    uint16_t can_send_wait_ms;         /* how long to wait for a free CAN transmit mailbox          */
} Configuration;

/* The one global settings variable. Its values are in configuration.c. */
extern const Configuration config;

/*
 * Configuration_Check - look for settings that cannot work.
 *   What it does: checks every setting against its allowed values (see the
 *                 comments above) and prints a "CONFIG ERROR" line on COM4 for
 *                 each problem, e.g. two CAN IDs that are the same.
 *   Returns:      the number of problems found. 0 = all settings are fine.
 *   Call once at start-up, after DebugPrint_Init(), so the messages can be seen.
 */
uint8_t Configuration_Check(void);

#endif /* CONFIGURATION_H */
