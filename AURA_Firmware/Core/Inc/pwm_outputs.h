/* =============================================================================
 * pwm_outputs.h  -  the 32 PWM pins on the two PCA9685 boards
 * =============================================================================
 * This file turns "which relay-control PWM outputs 1 to 32 are on, and at what
 * duty" into I2C writes to the two boards. The PCA9685 signals drive the
 * external relay circuitry; this layer knows nothing about CAN.
 *
 *   PWM board 1 = PCA9685 on I2C1 = relay-control outputs  1 to 16 (channels 0 to 15)
 *   PWM board 2 = PCA9685 on I2C2 = relay-control outputs 17 to 32 (channels 0 to 15)
 *   Output n    ->  board 1 channel n-1 (n = 1 to 16), board 2 channel n-17 (n = 17 to 32)
 *
 * Every function returns a PROTOCOL_ERROR_* code, ready to put in a CAN reply:
 *   PROTOCOL_ERROR_NONE            both boards answered
 *   PROTOCOL_ERROR_BOARD_1_FAILED  only board 1 (I2C1) failed
 *   PROTOCOL_ERROR_BOARD_2_FAILED  only board 2 (I2C2) failed
 *   PROTOCOL_ERROR_BOTH_FAILED     both failed
 * A board that works is always updated, even when the other one fails.
 * ========================================================================== */
#ifndef PWM_OUTPUTS_H
#define PWM_OUTPUTS_H

#include <stdint.h>

/*
 * PwmOutputs_Init - set up both boards with every relay-control output off.
 *   What it does: reads the board settings from configuration.c, sets the
 *                 Duty Cycle to config.power_up_duty_cycle, turns all 32 outputs
 *                 off and sets up both PCA9685 chips. If a board does not
 *                 answer, prints an I2C scan on COM4 to help find the problem.
 *   Returns:      PROTOCOL_ERROR_* (see the top of this file).
 *   Call once at start-up, after MX_I2C1_Init() and MX_I2C2_Init().
 */
uint8_t PwmOutputs_Init(void);

/*
 * PwmOutputs_SetPins - choose which of the 32 relay-control outputs are on.
 *   pins_on: one bit per output. Bit 0 = output 1 ... bit 31 = output 32.
 *            1 = on, 0 = off. ALL 32 outputs are set: a 0 bit turns that output off.
 *   Returns: PROTOCOL_ERROR_* (see the top of this file).
 */
uint8_t PwmOutputs_SetPins(uint32_t pins_on);

/*
 * PwmOutputs_TurnAllOff - turn every relay-control output off (all solenoids closed).
 *   Used when the device enters the Stop State. The Duty Cycle is kept, so the
 *   pins come back at the same duty cycle when the PC turns them on again.
 *   Returns: PROTOCOL_ERROR_* (see the top of this file). If a board does not
 *            answer, its outputs may still be on: the error says which board.
 */
uint8_t PwmOutputs_TurnAllOff(void);

/*
 * PwmOutputs_SetDutyCycle - change the PWM duty of every selected output.
 *   duty_cycle: 0x00 = 0% ... 0xFF = 100%. Outputs that are off stay off.
 *   Returns:    PROTOCOL_ERROR_* (see the top of this file).
 */
uint8_t PwmOutputs_SetDutyCycle(uint8_t duty_cycle);

#endif /* PWM_OUTPUTS_H */
