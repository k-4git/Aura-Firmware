/* pca9685.c - register-level PCA9685 driver (see pca9685.h) */
#include "pca9685.h"

/* Registers */
#define REG_MODE1       0x00u
#define REG_MODE2       0x01u
#define REG_LED0_ON_L   0x06u   /* LEDn = 0x06 + 4*n : ON_L, ON_H, OFF_L, OFF_H */
#define REG_PRESCALE    0xFEu

/* MODE1 bits */
#define MODE1_SLEEP     0x10u
#define MODE1_AI        0x20u   /* register auto-increment */

/* MODE2 bits */
#define MODE2_INVRT     0x10u
#define MODE2_OUTDRV    0x04u   /* totem-pole outputs */

/* LEDn_ON_H / LEDn_OFF_H bit 4: full-on / full-off */
#define FULL_BIT        0x10u

#define OSC_HZ          25000000UL
#define I2C_TIMEOUT_MS  50u

static HAL_StatusTypeDef write_reg(PCA9685 *dev, uint8_t reg, uint8_t val)
{
    return HAL_I2C_Mem_Write(dev->bus, (uint16_t)(dev->addr << 1), reg,
                             I2C_MEMADD_SIZE_8BIT, &val, 1, I2C_TIMEOUT_MS);
}

/* Fill 4 bytes (ON_L, ON_H, OFF_L, OFF_H) for one channel. */
static void encode_channel(uint8_t out[4], uint16_t duty12)
{
    if (duty12 == 0u) {                       /* fully off (OFF bit wins) */
        out[0] = 0; out[1] = 0; out[2] = 0; out[3] = FULL_BIT;
    } else if (duty12 >= PCA9685_PWM_MAX) {   /* fully on */
        out[0] = 0; out[1] = FULL_BIT; out[2] = 0; out[3] = 0;
    } else {                                  /* on at count 0, off at count duty12 */
        out[0] = 0; out[1] = 0;
        out[2] = (uint8_t)(duty12 & 0xFFu);
        out[3] = (uint8_t)(duty12 >> 8);
    }
}

HAL_StatusTypeDef PCA9685_Init(PCA9685 *dev, uint16_t pwm_hz)
{
    HAL_StatusTypeDef st;

    /* prescale = round(25 MHz / (4096 * rate)) - 1, valid range 3..255 */
    uint32_t denom = 4096UL * (uint32_t)pwm_hz;
    uint32_t pre   = (OSC_HZ + denom / 2u) / denom;
    pre = (pre > 0u) ? (pre - 1u) : 0u;
    if (pre < 3u)   pre = 3u;
    if (pre > 255u) pre = 255u;

    /* PRE_SCALE can only be written while the chip sleeps */
    st = write_reg(dev, REG_MODE1, MODE1_SLEEP);
    if (st != HAL_OK) return st;
    st = write_reg(dev, REG_PRESCALE, (uint8_t)pre);
    if (st != HAL_OK) return st;

    st = write_reg(dev, REG_MODE2, (uint8_t)(MODE2_OUTDRV |
                   (PCA9685_INVERT_OUTPUT ? MODE2_INVRT : 0u)));
    if (st != HAL_OK) return st;

    /* wake up, auto-increment on (needed for the 16-channel burst) */
    st = write_reg(dev, REG_MODE1, MODE1_AI);
    if (st != HAL_OK) return st;
    HAL_Delay(1);                              /* oscillator needs 500 us */

    uint16_t off[16] = {0};
    return PCA9685_WriteAll(dev, off);
}

HAL_StatusTypeDef PCA9685_SetChannel(PCA9685 *dev, uint8_t channel, uint16_t duty12)
{
    if (channel > 15u) return HAL_ERROR;
    uint8_t buf[4];
    encode_channel(buf, duty12);
    return HAL_I2C_Mem_Write(dev->bus, (uint16_t)(dev->addr << 1),
                             (uint16_t)(REG_LED0_ON_L + 4u * channel),
                             I2C_MEMADD_SIZE_8BIT, buf, 4, I2C_TIMEOUT_MS);
}

HAL_StatusTypeDef PCA9685_WriteAll(PCA9685 *dev, const uint16_t duty12[16])
{
    uint8_t buf[64];
    for (uint8_t ch = 0; ch < 16u; ch++) {
        encode_channel(&buf[4u * ch], duty12[ch]);
    }
    return HAL_I2C_Mem_Write(dev->bus, (uint16_t)(dev->addr << 1), REG_LED0_ON_L,
                             I2C_MEMADD_SIZE_8BIT, buf, 64, I2C_TIMEOUT_MS);
}
