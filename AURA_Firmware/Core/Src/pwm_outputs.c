/* =============================================================================
 * pwm_outputs.c  -  the 32 PWM pins on the two PCA9685 boards (see pwm_outputs.h)
 * =============================================================================
 * Reading guide, top to bottom:
 *   1. State                  what we remember: the two boards, which pins are on, the duty
 *   2. Helpers                duty conversion, writing one board, writing both boards
 *   3. Debug help             the I2C scan printed when a board does not answer
 *   4. Public functions       PwmOutputs_Init, PwmOutputs_SetPins, PwmOutputs_TurnAllOff,
 *                             PwmOutputs_SetDutyCycle
 *
 * The board settings (address, polarity, frequency) come from configuration.c.
 *
 * The PCA9685.c is the hardware driver code for writing to a PCA9685 board & handling registers based on the datasheet. This file uses that driver to setup 
 * two PCA9685 boards & control them at a higher level. The command handler & main.c files use this file to control the relays via the PCA9685 boards.   
 *
 * This file was first generated using AI then reviewed & commented by the developer.
 * ========================================================================== */
#include "pwm_outputs.h"
#include "configuration.h"
#include "pca9685.h"
#include "protocol.h"
#include <stdbool.h>
#include <stdio.h>

extern I2C_HandleTypeDef hi2c1;      /* created by CubeMX in main.c */
extern I2C_HandleTypeDef hi2c2;

#define NUMBER_OF_BOARDS  2u

/* =============================================================================
 * 1. State
 * ========================================================================== */

/* PwmBoard: one PCA9685 board that generates relay-driver signals, plus the
 * information needed to translate global output numbers to chip channels. */
typedef struct {
    Pca9685Device chip;               /* PCA9685 board struct defined in pca9685.h: I2C bus, address, frequency, polarity */
    const char   *name;               /* "PWM board 1 (I2C1)", used in COM4 messages                  */
    uint8_t       first_pwm_pin;      /* PWM pin number of channel 0: 1 for board 1, 17 for board 2  */
    bool          is_initialised;     /* true = Pca9685_Init worked and the chip is answering.
                                         false = set the chip up again before the next write.        */
} PwmBoard;

/* Persistent requested state. The mask's bit n-1 selects output n; one
 * 8-bit duty value is shared across every selected channel on both boards. */
static PwmBoard boards[NUMBER_OF_BOARDS];   /* boards[0] = PWM board 1, boards[1] = PWM board 2 */
static uint32_t pins_on;                    /* bit (n-1) = relay-control output n, 1 = on         */
static uint8_t  duty_cycle;                 /* 0x00 .. 0xFF, shared by selected outputs           */

/* =============================================================================
 * 2. Helpers
 * ========================================================================== */

/* -----------------------------------------------------------------------------
 * duty_cycle_to_12bit - convert the 8-bit Duty Cycle to the PCA9685's 12-bit scale.
 *   duty_cycle_8bit: 0..255.
 *   Returns:         0..4095 = duty_cycle_8bit * 4095 / 255, rounded to the nearest
 *                    whole number (same as the Reference tab of the spreadsheet).
 * -------------------------------------------------------------------------- */
static uint16_t duty_cycle_to_12bit(uint8_t duty_cycle_8bit) {
    return (uint16_t)(((uint32_t)duty_cycle_8bit * 8190u + 255u) / 510u);
}

/* -----------------------------------------------------------------------------
 * is_pwm_pin_on - is PWM pin number pwm_pin (1..32) on in pins_on?
 * -------------------------------------------------------------------------- */
static bool is_pwm_pin_on(uint8_t pwm_pin) {
    return ((pins_on >> (pwm_pin - 1u)) & 1u) != 0u;
}

/* -----------------------------------------------------------------------------
 * write_one_board - send one board the value of all 16 of its channels.
 *   Returns: HAL_OK, or the I2C error.
 *   If the board is not set up yet (first use, or it failed last time), it is
 *   set up first. That is how a board plugged in late starts working.
 * -------------------------------------------------------------------------- */
static HAL_StatusTypeDef write_one_board(PwmBoard *board) {
    HAL_StatusTypeDef i2c_result;

    if (!board->is_initialised) {
        i2c_result = Pca9685_Init(&board->chip);
        if (i2c_result != HAL_OK) return i2c_result;
        board->is_initialised = true;
    }

    uint16_t duty_when_on = duty_cycle_to_12bit(duty_cycle);
    uint16_t channel_duty[PCA9685_NUM_CHANNELS];
    for (uint8_t channel = 0; channel < PCA9685_NUM_CHANNELS; channel++) {
        uint8_t pwm_pin = (uint8_t)(board->first_pwm_pin + channel);
        channel_duty[channel] = is_pwm_pin_on(pwm_pin) ? duty_when_on : 0u;
    }

    i2c_result = Pca9685_WriteAll(&board->chip, channel_duty);
    if (i2c_result != HAL_OK) board->is_initialised = false;    /* set it up again next time */
    return i2c_result;
}

/* -----------------------------------------------------------------------------
 * write_both_boards - send the current pins_on and duty_cycle to both boards.
 *   Returns: PROTOCOL_ERROR_* (see pwm_outputs.h).
 * -------------------------------------------------------------------------- */
static uint8_t write_both_boards(void) {
    bool board_1_ok = (write_one_board(&boards[0]) == HAL_OK);
    bool board_2_ok = (write_one_board(&boards[1]) == HAL_OK);

    if (board_1_ok && board_2_ok) return PROTOCOL_ERROR_NONE;
    if (board_2_ok)               return PROTOCOL_ERROR_BOARD_1_FAILED;
    if (board_1_ok)               return PROTOCOL_ERROR_BOARD_2_FAILED;
    return PROTOCOL_ERROR_BOTH_FAILED;
}

/* =============================================================================
 * 3. Debug help
 * ========================================================================== */

/* -----------------------------------------------------------------------------
 * print_i2c_scan - list every I2C address that answers on one board's bus.
 *   Tries every valid 7-bit address (0x08..0x77). Shows whether the board is
 *   at a different address than configuration.c says, or not on the bus at all.
 * -------------------------------------------------------------------------- */
static void print_i2c_scan(const PwmBoard *board) {
    uint8_t devices_found = 0;

    printf("  %s scan:", board->name);
    for (uint8_t address = 0x08; address < 0x78; address++) {
        if (HAL_I2C_IsDeviceReady(board->chip.i2c_bus, (uint16_t)(address << 1), 1, 5) == HAL_OK) {
            printf(" 0x%02X", address);
            devices_found++;
        }
    }
    if (devices_found == 0) printf(" nothing answered (check power, GND, SDA/SCL wiring, pull-ups)");
    printf("\r\n");
}

/* =============================================================================
 * 4. Public functions (described in pwm_outputs.h)
 * ========================================================================== */

uint8_t PwmOutputs_Init(void) {
    /* PWM board 1: I2C1, PWM pins 1..16 */
    boards[0].chip.i2c_bus          = &hi2c1;
    boards[0].chip.i2c_address      = config.pwm_board_1.i2c_address;
    boards[0].chip.pwm_frequency_hz = config.pwm_frequency_hz;
    boards[0].chip.invert_output    = config.pwm_board_1.invert_output;
    boards[0].name                  = "PWM board 1 (I2C1)";
    boards[0].first_pwm_pin         = 1;
    boards[0].is_initialised        = false;

    /* PWM board 2: I2C2, PWM pins 17..32 */
    boards[1].chip.i2c_bus          = &hi2c2;
    boards[1].chip.i2c_address      = config.pwm_board_2.i2c_address;
    boards[1].chip.pwm_frequency_hz = config.pwm_frequency_hz;
    boards[1].chip.invert_output    = config.pwm_board_2.invert_output;
    boards[1].name                  = "PWM board 2 (I2C2)";
    boards[1].first_pwm_pin         = 17;
    boards[1].is_initialised        = false;

    pins_on    = 0;                              /* every relay-control output off */
    duty_cycle = config.power_up_duty_cycle;

    uint8_t error_code = write_both_boards();    /* sets both chips up */

    if (config.print_debug_messages) {
        printf("PWM boards ready. Result: %02X (00 = both OK, 02 = board 1 failed, 03 = board 2 failed, 04 = both failed)\r\n",
               error_code);
        if (error_code != PROTOCOL_ERROR_NONE) {
            printf("  configuration.c says: board 1 at 0x%02X, board 2 at 0x%02X (0x70 = PCA9685 all-call, also fine)\r\n",
                   boards[0].chip.i2c_address, boards[1].chip.i2c_address);
            print_i2c_scan(&boards[0]);
            print_i2c_scan(&boards[1]);
        }
    }
    return error_code;
}

uint8_t PwmOutputs_SetPins(uint32_t new_pins_on) {
    /* Replace the complete 32-output mask. A zero bit explicitly switches
     * that relay-control channel off before both boards are refreshed. */
    pins_on = new_pins_on;
    return write_both_boards();
}

uint8_t PwmOutputs_TurnAllOff(void) {
    /* Clear only the requested channel mask. Keep duty_cycle so a later state
     * command can re-enable outputs at the same configured duty. */
    pins_on = 0;                       /* every bit 0 = every relay-control output off */
    return write_both_boards();
}

uint8_t PwmOutputs_SetDutyCycle(uint8_t new_duty_cycle) {
    /* Store the shared duty and rewrite both boards; the current mask still
     * determines which relay-control channels receive a nonzero duty. */
    duty_cycle = new_duty_cycle;
    return write_both_boards();
}
