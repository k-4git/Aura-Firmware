/* commands.c - the "brain": CAN message in -> PCA9685 -> status frame out */
#include "commands.h"
#include "can_comm.h"
#include "pca9685.h"
#include "protocol.h"
#include <stdio.h>
#include <string.h>

#define CMD_LOG        1        /* 1 = print every frame and result on the VCP */
#define PWM_FREQ_HZ    1000u

extern I2C_HandleTypeDef hi2c1;
extern I2C_HandleTypeDef hi2c2;

/* board 0 = I2C1 = LEDs 1..16, board 1 = I2C2 = LEDs 17..32 */
static PCA9685 boards[2] = {
    { &hi2c1, 0x41 },    /* A0 soldered */ // None soldered is 0x40
    { &hi2c2, 0x42 },    /* A1 soldered */
};
static uint8_t board_ready[2] = {0, 0};

static uint8_t led_bytes[4];                     /* last 0x200 data: LED 1 = bit 7 of byte 0 */
static uint8_t duty8 = PROTO_DEFAULT_DUTY;       /* 0x00..0xFF, set by 0x300                 */

/* 0..255 -> 0..4095, rounded (matches the Reference tab) */
static uint16_t duty8_to_12(uint8_t b)
{
    return (uint16_t)(((uint32_t)b * 8190u + 255u) / 510u);
}

/* Push one board's 16 bits (2 bytes, MSB first) out to its PCA9685. */
static HAL_StatusTypeDef apply_board(uint8_t i, const uint8_t two_bytes[2])
{
    HAL_StatusTypeDef st;

    if (!board_ready[i]) {                       /* first use, or recovering after an error */
        st = PCA9685_Init(&boards[i], PWM_FREQ_HZ);
        if (st != HAL_OK) return st;
        board_ready[i] = 1;
    }

    uint16_t d12 = duty8_to_12(duty8);
    uint16_t duty[16];
    for (uint8_t pin = 0; pin < 16u; pin++) {
        uint8_t on = (two_bytes[pin / 8u] >> (7u - (pin % 8u))) & 1u;
        duty[pin]  = on ? d12 : 0u;
    }

    st = PCA9685_WriteAll(&boards[i], duty);
    if (st != HAL_OK) board_ready[i] = 0;        /* re-init next time */
    return st;
}

/* Update both boards. Returns PROTO_ERR_NONE or the error code to report. */
static uint8_t apply_all(void)
{
    uint8_t f1 = (apply_board(0, &led_bytes[0]) != HAL_OK);
    uint8_t f2 = (apply_board(1, &led_bytes[2]) != HAL_OK);

    if (f1 && f2) return PROTO_ERR_BOTH;
    if (f1)       return PROTO_ERR_I2C1;
    if (f2)       return PROTO_ERR_I2C2;
    return PROTO_ERR_NONE;
}

/* One reply per command: 0x400 if it worked, 0x404 if it failed. */
static void report(uint8_t cmd, uint8_t err)
{
    if (err == PROTO_ERR_NONE) {
        CanComm_Send(PROTO_ID_STATUS_OK, &cmd, 1);
    } else {
        uint8_t d[2] = { cmd, err };
        CanComm_Send(PROTO_ID_STATUS_ERR, d, 2);
    }
#if CMD_LOG
    printf("  -> %s cmd=%02X err=%02X\r\n",
           (err == PROTO_ERR_NONE) ? "0x400 OK " : "0x404 ERR", cmd, err);
#endif
}

static void handle(const CanMsg *m)
{
#if CMD_LOG
    printf("RX id=0x%03lX dlc=%u data=", (unsigned long)m->id, m->dlc);
    for (uint8_t i = 0; i < m->dlc; i++) printf("%02X ", m->data[i]);
    printf("\r\n");
#endif

    switch (m->id) {

    case PROTO_ID_LED_STATE:                     /* 0x200 */
        if (m->dlc != PROTO_DLC_LED_STATE) {
            report(PROTO_CMD_LED_STATE, PROTO_ERR_BAD_FRAME);
            break;
        }
        memcpy(led_bytes, m->data, 4);
        report(PROTO_CMD_LED_STATE, apply_all());
        break;

    case PROTO_ID_DUTY:                          /* 0x300 */
        if (m->dlc != PROTO_DLC_DUTY) {
            report(PROTO_CMD_DUTY, PROTO_ERR_BAD_FRAME);
            break;
        }
        duty8 = m->data[0];
        report(PROTO_CMD_DUTY, apply_all());     /* LEDs that are on change right away */
        break;

    default:                                     /* unknown ID: ignore, no reply */
        break;
    }
}

void Commands_Init(void)
{
    memset(led_bytes, 0, sizeof led_bytes);      /* all LEDs off */
    duty8 = PROTO_DEFAULT_DUTY;                  /* 50% */

    uint8_t err = apply_all();                   /* wakes both boards, all off */
#if CMD_LOG
    printf("Commands ready. I2C init result: %02X (00 = both boards OK)\r\n", err);
#else
    (void)err;
#endif
}

void Commands_Poll(void)
{
    CanMsg m;
    while (CanComm_Pop(&m)) {
        handle(&m);
    }
}
