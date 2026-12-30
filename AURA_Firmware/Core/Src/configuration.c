/* =============================================================================
 * configuration.c  -  ALL THE SETTINGS YOU CAN CHANGE ARE HERE
 * =============================================================================
 * How to change a setting:
 *   1. change the value below
 *   2. build and flash
 *   3. read COM4 at start-up: any setting that cannot work is reported as
 *      "CONFIG ERROR: ..."
 *   
 *
 * What each setting means, and its allowed values, is explained next to it
 * here, and in more detail in configuration.h.
 * ========================================================================== */
#include "configuration.h"
#include <stdio.h>

const Configuration config = {
    /* Immutable, centralized firmware settings. Runtime modules share this
     * object so each setting has one authoritative value. */

    /* =========================================================================
     * 1. POWER-UP
     * ====================================================================== */

    /* Which state the device is in right after power-up or reset.
     *   false = Stop State : all PWM outputs off; 0x200 and 0x300 are refused until the PC sends 0x100 FF
     *   true  = Start State: commands work straight away                          */
    .power_up_in_start_state = false,

    /* PWM duty cycle at power-up, until the PC sends 0x300.
     *   0x00 = 0%   0x40 = 25%   0x80 = 50%   0xC0 = 75%   0xFF = 100%            */
    .power_up_duty_cycle = 0xFF,

    /* PWM frequency of both PCA9685 boards, in Hz. Allowed: 24 .. 1526.           */
    .pwm_frequency_hz = 1000,

    /* =========================================================================
     * 2. PWM BOARDS (one PCA9685 each)
     *
     * i2c_address: match the solder jumpers on the board.
     *   Start at 0x40 and add the value of every jumper that is soldered:
     *       A0 = 0x01   A1 = 0x02   A2 = 0x04   A3 = 0x08   A4 = 0x10   A5 = 0x20
     *   Examples: nothing soldered = 0x40, A0 = 0x41, A1 = 0x42, A0 + A2 = 0x45
     *   Never use 0x70 (A4 + A5): every PCA9685 answers to that address.
     *   Boards on different I2C buses may have the same address.
     *
     * invert_output: false = pin goes HIGH when on, true = pin goes LOW when on.
     *   If the relay driver is active when it should be off, change this to true.
     * ====================================================================== */
    .pwm_board_1 = {                 /* on I2C1 (PB6 = SCL, PB7 = SDA): PWM pins 1 .. 16   */
        .i2c_address   = 0x42,       /* A2 soldered */
        .invert_output = false,
    },
    .pwm_board_2 = {                 /* on I2C2 (PB10 = SCL, PB11 = SDA): PWM pins 17 .. 32 */
        .i2c_address   = 0x40,       /* nothing soldered */
        .invert_output = false,
    },

    /* =========================================================================
     * 3. CAN IDs
     * Standard 11-bit IDs (0x000 .. 0x7FF). Every ID must be different.
     * If you change one, change it in the PC software and the spreadsheet too.
     * ====================================================================== */
    .can_id = {
        .start_stop   = 0x100,       /* PC -> STM32 */
        .pwm_state    = 0x200,       /* PC -> STM32 */
        .duty_cycle   = 0x300,       /* PC -> STM32 */
        .status_ok    = 0x400,       /* STM32 -> PC */
        .status_error = 0x404,       /* STM32 -> PC */
    },

    /* =========================================================================
     * 4. STATUS LEDs  (LED1 = PB15 blinks on CAN RX, LED3 = PB13 blinks on CAN TX)
     * ====================================================================== */

    /* true = LED lights when its pin is HIGH. If the LEDs are lit while idle
     * and blink "off", change this to false.                                      */
    .status_leds_active_high = true,

    .status_led_on_ms  = 250,        /* lit time of one blink, in ms   */
    .status_led_off_ms = 250,        /* dark gap after a blink, in ms  */

    /* =========================================================================
     * 5. DEBUG PRINTING ON COM4  (USART1, 115200 baud, 8N1)
     * Printing takes time. Turn it off (false) when the system is finished.
     * ====================================================================== */
    .print_debug_messages = true,    /* every frame, every reply, the I2C scan     */
    .print_can_errors     = true,    /* CAN error counters, when they change       */

    /* =========================================================================
     * 6. CAN TIMING  (you should rarely need to change these)
     * ====================================================================== */
    .can_ack_timeout_ms = 50,        /* cancel a reply nobody acknowledged after this  */
    .can_send_wait_ms   = 10,        /* max wait for a free transmit mailbox           */
};


/* =============================================================================
 * You do not need to edit anything below this line.
 * ========================================================================== */

/* -----------------------------------------------------------------------------
 * report_problem - print one CONFIG ERROR line and count it.
 * -------------------------------------------------------------------------- */
static void report_problem(uint8_t *problem_count, const char *message) {
    /* Use one reporting path for validation failures: print the explanation
     * and increment the total returned to the caller. */
    printf("CONFIG ERROR: %s\r\n", message);
    (*problem_count)++;
}

/* -----------------------------------------------------------------------------
 * check_board - check the settings of one PWM board.
 * -------------------------------------------------------------------------- */
static void check_board(uint8_t *problem_count, const PwmBoardSettings *board, const char *board_name) {
    /* Check each board's 7-bit PCA9685 address independently. The general
     * range is valid, except 0x70 is reserved for the all-call address. */
    if (board->i2c_address < 0x40u || board->i2c_address > 0x7Fu) {
        printf("CONFIG ERROR: %s i2c_address 0x%02X is outside 0x40..0x7F\r\n", board_name, board->i2c_address);
        (*problem_count)++;
    }
    if (board->i2c_address == 0x70u) {
        printf("CONFIG ERROR: %s i2c_address 0x70 is the reserved all-call address\r\n", board_name);
        (*problem_count)++;
    }
}

/* -----------------------------------------------------------------------------
 * Configuration_Check - see configuration.h
 * -------------------------------------------------------------------------- */
uint8_t Configuration_Check(void) {
    /* Validate configured hardware limits and CAN identifiers before startup.
     * Every issue is counted and printed; zero means all checked values passed. */
    uint8_t problem_count = 0;

    if (config.pwm_frequency_hz < 24u || config.pwm_frequency_hz > 1526u) {
        report_problem(&problem_count, "pwm_frequency_hz must be 24 .. 1526");
    }

    check_board(&problem_count, &config.pwm_board_1, "pwm_board_1");
    check_board(&problem_count, &config.pwm_board_2, "pwm_board_2");

    /* every CAN ID must fit in 11 bits, and no two may be the same */
    const uint16_t all_ids[] = {
        config.can_id.start_stop, config.can_id.pwm_state, config.can_id.duty_cycle,
        config.can_id.status_ok,  config.can_id.status_error,
    };
    const uint8_t id_count = (uint8_t)(sizeof all_ids / sizeof all_ids[0]);
    for (uint8_t first = 0; first < id_count; first++) {
        if (all_ids[first] > 0x7FFu) {
            printf("CONFIG ERROR: CAN ID 0x%03X is more than 11 bits (max 0x7FF)\r\n", all_ids[first]);
            problem_count++;
        }
        for (uint8_t second = (uint8_t)(first + 1u); second < id_count; second++) {
            if (all_ids[first] == all_ids[second]) {
                printf("CONFIG ERROR: CAN ID 0x%03X is used twice\r\n", all_ids[first]);
                problem_count++;
            }
        }
    }

    if (config.status_led_on_ms == 0u)   report_problem(&problem_count, "status_led_on_ms must be more than 0");
    if (config.can_ack_timeout_ms == 0u) report_problem(&problem_count, "can_ack_timeout_ms must be more than 0");

    if (problem_count == 0u) printf("Configuration OK\r\n");
    return problem_count;
}
