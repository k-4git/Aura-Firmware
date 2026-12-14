/* pca9685.h
 * Register-level driver for one PCA9685 16-channel PWM board (a Pca9685Device).
 * It knows nothing about CAN. A board is described by one Pca9685Device, so the
 * same code drives I2C1, I2C2 or any other bus.
 */
#ifndef PCA9685_H
#define PCA9685_H

#include "main.h"
#include <stdint.h>

#define PCA9685_NUM_CHANNELS  16u
#define PCA9685_PWM_MAX       4095u    /* 12-bit: 0 .. 4095 */

/* Everything the driver needs to know about one board. */
typedef struct {
    I2C_HandleTypeDef *bus;            /* &hi2c1 or &hi2c2                          */
    uint8_t            addr;           /* 7-bit address, e.g. 0x41 (HAL shift is done inside) */
    uint16_t           pwm_hz;         /* PWM frequency, 24..1526 Hz, e.g. 1000     */
    uint8_t            invert_output;  /* 0 = pin drives the LED directly,
                                          1 = LED sinks current into the pin (pin goes LOW when "on") */
} Pca9685Device;

/* Wake the chip, set PWM frequency and output mode, turn all channels off. */
HAL_StatusTypeDef PCA9685_Init(const Pca9685Device *dev);

/* One channel: duty12 = 0 (off) .. 4095 (fully on). */
HAL_StatusTypeDef PCA9685_SetChannel(const Pca9685Device *dev, uint8_t channel, uint16_t duty12);

/* All 16 channels in one I2C burst: duty12[0..15]. */
HAL_StatusTypeDef PCA9685_WriteAll(const Pca9685Device *dev, const uint16_t duty12[PCA9685_NUM_CHANNELS]);

#endif /* PCA9685_H */
