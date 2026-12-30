/* =============================================================================
 * pca9685.h  -  driver for one PCA9685 16-channel PWM chip
 * =============================================================================
 * This file only knows how to talk to the chip over I2C. It knows nothing
 * about CAN or about "PWM pins 1..32"; pwm_outputs.c does that.
 *
 * One chip is described by one Pca9685Device. The same functions drive the
 * chip on I2C1 and the chip on I2C2: you just pass a different Pca9685Device.
 *
 * Duty values here are 12-bit: 0 = always off, 4095 = always on.
 * ========================================================================== */
#ifndef PCA9685_H
#define PCA9685_H

#include "main.h"
#include <stdbool.h>
#include <stdint.h>

#define PCA9685_NUM_CHANNELS  16u      /* channels 0..15 */
#define PCA9685_PWM_MAX       4095u    /* largest 12-bit duty value = fully on */

/* Pca9685Device: everything the driver needs to know about one chip.
 * pwm_outputs.c fills these in from configuration.c at start-up. */
typedef struct {
    I2C_HandleTypeDef *i2c_bus;           /* which STM32 I2C peripheral: &hi2c1 or &hi2c2         */
    uint8_t            i2c_address;       /* 7-bit address as written in the datasheet, e.g. 0x41.
                                             The driver shifts it left by one for the HAL.         */
    uint16_t           pwm_frequency_hz;  /* PWM frequency, 24..1526 Hz                           */
    bool               invert_output;     /* false = output pin goes HIGH when the channel is on
                                             true  = output pin goes LOW when the channel is on   */
} Pca9685Device;

/*
 * Pca9685_Init - set one board up so it is ready to use.
 *   What it does: puts the board to sleep, sets the PWM frequency, sets the
 *                 output mode, wakes it up, then turns all 16 channels off.
 *   device:       the board to set up.
 *   Returns:      HAL_OK if every I2C write was acknowledged, otherwise the HAL
 *                 error (usually: the board is not wired, not powered, or at a
 *                 different address).
 */
HAL_StatusTypeDef Pca9685_Init(const Pca9685Device *device);

/*
 * Pca9685_SetChannel - change the duty of ONE channel.
 *   device:       the board.
 *   channel:      0..15.
 *   duty_12bit:   0 (off) .. 4095 (fully on).
 *   Returns:      HAL_OK, or HAL_ERROR if channel is out of range, or the I2C error.
 */
HAL_StatusTypeDef Pca9685_SetChannel(const Pca9685Device *device, uint8_t channel, uint16_t duty_12bit);

/*
 * Pca9685_WriteAll - change the duty of all 16 channels in one I2C transfer.
 *   device:       the board.
 *   duty_12bit:   array of 16 values, index = channel number, each 0..4095.
 *   Returns:      HAL_OK, or the I2C error.
 *   Why one transfer: all 16 outputs change at the same moment, and it is
 *   much faster than 16 separate writes.
 */
HAL_StatusTypeDef Pca9685_WriteAll(const Pca9685Device *device, const uint16_t duty_12bit[PCA9685_NUM_CHANNELS]);

#endif /* PCA9685_H */
