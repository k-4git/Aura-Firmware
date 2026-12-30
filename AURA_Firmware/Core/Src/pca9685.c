/* =============================================================================
 * pca9685.c  -  driver for one PCA9685 16-channel PWM chip (see pca9685.h)
 * =============================================================================
 * How the PCA board makes PWM: it has a counter that counts 0 to 4095 over and over,
 * once per PWM period. Each channel has an "ON" count and an "OFF" count.
 * The output turns on when the counter reaches ON and off when it reaches OFF.
 * We always use ON = 0, so OFF = the duty (0 to 4095), how long it stays off.
 *
 * Each channel's ON and OFF counts live in 4 registers. The PCA9685 datasheet
 * calls these LEDn registers even when, as in this firmware, the PWM channels
 * are used to control relay drivers:
 *   LEDn_ON_L, LEDn_ON_H, LEDn_OFF_L, LEDn_OFF_H   at address 0x06 + 4*n
 * Bit 4 of ON_H means "always on" and bit 4 of OFF_H means "always off".
 *
 * Turning the relays on or off just means toggling bit 4 of the respective registers. This firmware sends all 4 bytes but alternately 
 * 2 bytes could be sent to set the 2 registers containing those bits. They should not both be set to 1 at the same time.
 *
 * This file was first generated using AI then reviewed & commented by the developer.
 * ========================================================================== */
#include "pca9685.h"

/* ---- Register addresses (from the PCA9685 datasheet) ---- */
#define REG_MODE1             0x00u
#define REG_MODE2             0x01u
#define REG_CHANNEL0_ON_L     0x06u   /* first of channel 0's 4 registers; channel n is at 0x06 + 4*n */
#define REG_PRESCALE          0xFEu   /* sets the PWM frequency */
#define REGISTERS_PER_CHANNEL 4u

/* ---- MODE1 register bits ---- */
#define MODE1_SLEEP           0x10u   /* 1 = oscillator off (needed to change the prescaler) */
#define MODE1_AUTO_INCREMENT  0x20u   /* 1 = register address steps up after each byte,
                                         needed to write all 16 channels in one transfer */

/* ---- MODE2 register bits ---- */
#define MODE2_INVERT          0x10u   /* 1 = output pin is LOW when the channel is on */
#define MODE2_TOTEM_POLE      0x04u   /* 1 = output drives both HIGH and LOW (not open-drain) */

/* ---- Bit 4 of ON_H / OFF_H ---- */
#define FULL_ON_OR_OFF_BIT    0x10u

#define INTERNAL_OSC_HZ       25000000u   /* the chip's own 25 MHz oscillator */
#define I2C_TIMEOUT_MS        50u         /* give up on an I2C transfer after this long */

/* Pca9685ChannelRegs: the 4 register bytes of one channel, in the order the chip expects. */
typedef struct {
    uint8_t on_low;        /* ON count, low 8 bits                         */
    uint8_t on_high;       /* ON count, high 4 bits + "always on" flag     */
    uint8_t off_low;       /* OFF count, low 8 bits                        */
    uint8_t off_high;      /* OFF count, high 4 bits + "always off" flag   */
} Pca9685ChannelRegs;

/* -----------------------------------------------------------------------------
 * hal_address - turn the 7-bit PCA9685 address into the 8-bit form the HAL wants.
 *   The HAL expects the address already shifted left by one (0x41 -> 0x82).
 * -------------------------------------------------------------------------- */
static uint16_t hal_address(const Pca9685Device *device) {
    return (uint16_t)(device->i2c_address << 1);
}

/* -----------------------------------------------------------------------------
 * write_register - write one byte to one register of the PCA9685 board.
 *   Returns: HAL_OK, or the I2C error (no ACK = board missing or wrong address).
 * -------------------------------------------------------------------------- */
static HAL_StatusTypeDef write_register(const Pca9685Device *device, uint8_t register_address, uint8_t value) {
    return HAL_I2C_Mem_Write(device->i2c_bus, hal_address(device), register_address,
                             I2C_MEMADD_SIZE_8BIT, &value, 1, I2C_TIMEOUT_MS);
}

/* -----------------------------------------------------------------------------
 * duty_to_channel_registers - work out the 4 register bytes for one duty value.
 *   duty_12bit: 0 (off) .. 4095 (on).
 *   Returns:    the 4 bytes to write for that channel.
 *   0 and 4095 use the "always off" / "always on" flags, so the output is a
 *   clean steady level with no tiny pulse.
 * -------------------------------------------------------------------------- */
static Pca9685ChannelRegs duty_to_channel_registers(uint16_t duty_12bit) {
    Pca9685ChannelRegs regs = {0, 0, 0, 0};

    if (duty_12bit == 0u) {                          /* always off */
        regs.off_high = FULL_ON_OR_OFF_BIT;
    } else if (duty_12bit >= PCA9685_PWM_MAX) {      /* always on */
        regs.on_high = FULL_ON_OR_OFF_BIT;
    } else {                                         /* on at count 0, off at count duty_12bit */
        regs.off_low  = (uint8_t)(duty_12bit & 0xFFu);
        regs.off_high = (uint8_t)(duty_12bit >> 8);
    }
    return regs;
}

/* -----------------------------------------------------------------------------
 * prescale_for_frequency - work out the PRE_SCALE register value.
 *   Datasheet formula: prescale = round(25 MHz / (4096 * frequency)) - 1
 *   The PCA9685 only accepts 3 to 255, so the result is clamped to that range.
 *   Example: 1000 Hz -> round(6.10) - 1 = 5.
 * -------------------------------------------------------------------------- */
static uint8_t prescale_for_frequency(uint16_t pwm_frequency_hz) {
    uint32_t counts_per_second = 4096u * (uint32_t)pwm_frequency_hz;
    uint32_t prescale = (INTERNAL_OSC_HZ + counts_per_second / 2u) / counts_per_second;   /* rounded */

    prescale = (prescale > 0u) ? (prescale - 1u) : 0u;
    if (prescale < 3u)   prescale = 3u;
    if (prescale > 255u) prescale = 255u;
    return (uint8_t)prescale;
}

/* -----------------------------------------------------------------------------
 * Pca9685_Init - see pca9685.h
 * Steps, in the order the datasheet requires:
 *   1. sleep (the prescaler can only be written while asleep)
 *   2. write the prescaler (sets the PWM frequency)
 *   3. write MODE2 (totem-pole output, inverted or not)
 *   4. wake up with auto-increment on, wait 1 ms for the oscillator
 *   5. turn all 16 channels off
 * -------------------------------------------------------------------------- */
HAL_StatusTypeDef Pca9685_Init(const Pca9685Device *device) {
    HAL_StatusTypeDef i2c_result;

    i2c_result = write_register(device, REG_MODE1, MODE1_SLEEP);
    if (i2c_result != HAL_OK) return i2c_result;

    i2c_result = write_register(device, REG_PRESCALE, prescale_for_frequency(device->pwm_frequency_hz));
    if (i2c_result != HAL_OK) return i2c_result;

    uint8_t mode2_value = MODE2_TOTEM_POLE;
    if (device->invert_output) mode2_value |= MODE2_INVERT;
    i2c_result = write_register(device, REG_MODE2, mode2_value);
    if (i2c_result != HAL_OK) return i2c_result;

    i2c_result = write_register(device, REG_MODE1, MODE1_AUTO_INCREMENT);   /* SLEEP bit clear = awake */
    if (i2c_result != HAL_OK) return i2c_result;
    HAL_Delay(1);                                    /* oscillator needs 500 us to start */

    uint16_t all_channels_off[PCA9685_NUM_CHANNELS] = {0};
    return Pca9685_WriteAll(device, all_channels_off);
}

/* -----------------------------------------------------------------------------
 * Pca9685_SetChannel - see pca9685.h
 * Writes the 4 registers of one channel in one I2C transfer.
 * -------------------------------------------------------------------------- */
HAL_StatusTypeDef Pca9685_SetChannel(const Pca9685Device *device, uint8_t channel, uint16_t duty_12bit) {
    if (channel >= PCA9685_NUM_CHANNELS) return HAL_ERROR;

    Pca9685ChannelRegs regs = duty_to_channel_registers(duty_12bit);
    uint16_t first_register = (uint16_t)(REG_CHANNEL0_ON_L + REGISTERS_PER_CHANNEL * channel);

    return HAL_I2C_Mem_Write(device->i2c_bus, hal_address(device), first_register,
                             I2C_MEMADD_SIZE_8BIT, (uint8_t *)&regs, sizeof regs, I2C_TIMEOUT_MS);
}

/* -----------------------------------------------------------------------------
 * Pca9685_WriteAll - see pca9685.h
 * Builds all 16 x 4 = 64 register bytes into "all_regs", then writes them in one transfer
 * starting at channel 0. Auto-increment (set in Pca9685_Init) makes the PCA9685
 * step through the registers by itself.
 * -------------------------------------------------------------------------- */
HAL_StatusTypeDef Pca9685_WriteAll(const Pca9685Device *device, const uint16_t duty_12bit[PCA9685_NUM_CHANNELS]) {
    Pca9685ChannelRegs all_regs[PCA9685_NUM_CHANNELS];

    for (uint8_t channel = 0; channel < PCA9685_NUM_CHANNELS; channel++) {
        all_regs[channel] = duty_to_channel_registers(duty_12bit[channel]);
    }
    return HAL_I2C_Mem_Write(device->i2c_bus, hal_address(device), REG_CHANNEL0_ON_L,
                             I2C_MEMADD_SIZE_8BIT, (uint8_t *)all_regs, sizeof all_regs, I2C_TIMEOUT_MS);
}
