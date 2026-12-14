/* pca9685.c - register-level PCA9685 driver (see pca9685.h) */
#include "pca9685.h"

/* ---- Registers ---- */
#define REG_MODE1       0x00u
#define REG_MODE2       0x01u
#define REG_LED0_ON_L   0x06u   /* LEDn = 0x06 + 4*n : ON_L, ON_H, OFF_L, OFF_H */
#define REG_PRESCALE    0xFEu

/* ---- MODE1 bits ---- */
#define MODE1_SLEEP     0x10u
#define MODE1_AI        0x20u   /* register auto-increment (needed for the 16-channel burst) */

/* ---- MODE2 bits ---- */
#define MODE2_INVRT     0x10u
#define MODE2_OUTDRV    0x04u   /* totem-pole outputs */

/* ---- LEDn_ON_H / LEDn_OFF_H bit 4: full-on / full-off ---- */
#define FULL_BIT        0x10u

#define OSC_HZ          25000000u
#define I2C_TIMEOUT_MS  50u

/* Pca9685ChannelRegs: the 4 register bytes of one channel, in the order the chip wants them. */
typedef struct {
    uint8_t on_l;
    uint8_t on_h;
    uint8_t off_l;
    uint8_t off_h;
} Pca9685ChannelRegs;

static HAL_StatusTypeDef write_reg(const Pca9685Device *dev, uint8_t reg, uint8_t val)
{
    return HAL_I2C_Mem_Write(dev->bus, (uint16_t)(dev->addr << 1), reg,
                             I2C_MEMADD_SIZE_8BIT, &val, 1, I2C_TIMEOUT_MS);
}

/* Turn a 12-bit duty into the channel's register bytes. */
static Pca9685ChannelRegs encode_channel(uint16_t duty12)
{
    Pca9685ChannelRegs r = {0, 0, 0, 0};

    if (duty12 == 0u) {                        /* fully off (the OFF bit wins) */
        r.off_h = FULL_BIT;
    } else if (duty12 >= PCA9685_PWM_MAX) {    /* fully on */
        r.on_h = FULL_BIT;
    } else {                                   /* on at count 0, off at count duty12 */
        r.off_l = (uint8_t)(duty12 & 0xFFu);
        r.off_h = (uint8_t)(duty12 >> 8);
    }
    return r;
}

/* prescale = round(25 MHz / (4096 * rate)) - 1, valid range 3..255 */
static uint8_t prescale_for(uint16_t pwm_hz)
{
    uint32_t denom = 4096u * (uint32_t)pwm_hz;
    uint32_t pre   = (OSC_HZ + denom / 2u) / denom;
    pre = (pre > 0u) ? (pre - 1u) : 0u;
    if (pre < 3u)   pre = 3u;
    if (pre > 255u) pre = 255u;
    return (uint8_t)pre;
}

HAL_StatusTypeDef PCA9685_Init(const Pca9685Device *dev)
{
    HAL_StatusTypeDef st;

    /* PRE_SCALE can only be written while the chip sleeps */
    st = write_reg(dev, REG_MODE1, MODE1_SLEEP);
    if (st != HAL_OK) return st;
    st = write_reg(dev, REG_PRESCALE, prescale_for(dev->pwm_hz));
    if (st != HAL_OK) return st;

    uint8_t mode2 = MODE2_OUTDRV;
    if (dev->invert_output) mode2 |= MODE2_INVRT;
    st = write_reg(dev, REG_MODE2, mode2);
    if (st != HAL_OK) return st;

    /* wake up with auto-increment on */
    st = write_reg(dev, REG_MODE1, MODE1_AI);
    if (st != HAL_OK) return st;
    HAL_Delay(1);                              /* oscillator needs 500 us */

    uint16_t all_off[PCA9685_NUM_CHANNELS] = {0};
    return PCA9685_WriteAll(dev, all_off);
}

HAL_StatusTypeDef PCA9685_SetChannel(const Pca9685Device *dev, uint8_t channel, uint16_t duty12)
{
    if (channel >= PCA9685_NUM_CHANNELS) return HAL_ERROR;

    Pca9685ChannelRegs regs = encode_channel(duty12);
    return HAL_I2C_Mem_Write(dev->bus, (uint16_t)(dev->addr << 1),
                             (uint16_t)(REG_LED0_ON_L + 4u * channel),
                             I2C_MEMADD_SIZE_8BIT, (uint8_t *)&regs, sizeof regs,
                             I2C_TIMEOUT_MS);
}

HAL_StatusTypeDef PCA9685_WriteAll(const Pca9685Device *dev, const uint16_t duty12[PCA9685_NUM_CHANNELS])
{
    Pca9685ChannelRegs regs[PCA9685_NUM_CHANNELS];

    for (uint8_t ch = 0; ch < PCA9685_NUM_CHANNELS; ch++) {
        regs[ch] = encode_channel(duty12[ch]);
    }
    return HAL_I2C_Mem_Write(dev->bus, (uint16_t)(dev->addr << 1), REG_LED0_ON_L,
                             I2C_MEMADD_SIZE_8BIT, (uint8_t *)regs, sizeof regs,
                             I2C_TIMEOUT_MS);
}
