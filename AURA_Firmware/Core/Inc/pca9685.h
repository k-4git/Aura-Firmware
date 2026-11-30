/* pca9685.h
 * Register-level driver for one PCA9685 16-channel PWM board.
 * It knows nothing about CAN. Each board is described by a small struct,
 * so the same code drives I2C1 or I2C2 (or any other bus).
 */
#ifndef PCA9685_H
#define PCA9685_H

#include "main.h"
#include <stdint.h>

/* Set to 1 if your LEDs are wired to SINK current into the PCA9685
 * (LED anode to 3.3 V / 5 V, cathode to the PCA9685 pin). Then "on" must
 * pull the pin LOW, which is what the invert bit does.
 * Leave 0 if the pin drives the LED directly (pin -> LED -> resistor -> GND).
 * If every LED is the opposite of what you send, flip this value. */
#ifndef PCA9685_INVERT_OUTPUT
#define PCA9685_INVERT_OUTPUT  0
#endif

#define PCA9685_PWM_MAX        4095u    /* 12-bit: 0 .. 4095 */

typedef struct {
    I2C_HandleTypeDef *bus;   /* &hi2c1 or &hi2c2                        */
    uint8_t            addr;  /* 7-bit address, e.g. 0x41 (HAL shift is done inside) */
} PCA9685;

/* Wake the chip, set the PWM frequency, set output mode, turn all channels off. */
HAL_StatusTypeDef PCA9685_Init(PCA9685 *dev, uint16_t pwm_hz);

/* One channel: duty12 = 0 (off) .. 4095 (fully on). */
HAL_StatusTypeDef PCA9685_SetChannel(PCA9685 *dev, uint8_t channel, uint16_t duty12);

/* All 16 channels in one I2C burst: duty12[0..15]. */
HAL_StatusTypeDef PCA9685_WriteAll(PCA9685 *dev, const uint16_t duty12[16]);

#endif /* PCA9685_H */
