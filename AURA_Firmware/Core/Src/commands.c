/* commands.c - the "brain": CAN message in -> PCA9685 boards -> status frame out
 *
 * Reading guide, top to bottom:
 *   1. LedBoard / LedController   what we keep track of
 *   2. board_update, controller_update   push that state out over I2C
 *   3. cmd_led_state, cmd_duty    one function per CAN command
 *   4. commands[] table           which ID runs which function
 *   5. handle(), Commands_Poll    look up the ID, check the length, reply
 */
#include "commands.h"
#include "can_comm.h"
#include "pca9685.h"
#include "protocol.h"
#include <stdio.h>
#include <string.h>

#define CMD_LOG        1        /* 1 = print every frame, result and I2C scan on the VCP */
#define PWM_FREQ_HZ    1000u

extern I2C_HandleTypeDef hi2c1;
extern I2C_HandleTypeDef hi2c2;

/* ================================================================== */
/* 1. State                                                           */
/* ================================================================== */

/* One PCA9685 board and what we last asked it to show. */
typedef struct {
    PCA9685     chip;           /* bus, address, PWM frequency, output polarity */
    const char *name;           /* "I2C1" / "I2C2", for log messages            */
    uint8_t     fail_code;      /* PROTO_ERR_* we report if this board fails    */
    uint8_t     led_bits[2];    /* wanted LEDs: [0] = pins 0..7, [1] = pins 8..15, MSB first, 1 = on */
    uint8_t     ready;          /* 1 = chip has been set up and is answering    */
} LedBoard;

/* Everything the LED controller remembers. */
typedef struct {
    LedBoard board[PROTO_NUM_BOARDS];   /* board[0] = I2C1 = LEDs 1..16, board[1] = I2C2 = LEDs 17..32 */
    uint8_t  duty;                      /* Duty Cycle 0x00..0xFF, shared by all LEDs that are on */
} LedController;

/* Board settings live here, in one place.
 * invert_output: set to 1 if your LEDs sink current into the PCA9685 pin. */
static LedController ctrl = {
    .board = {
        { .chip = { .bus = &hi2c1, .addr = 0x41, .pwm_hz = PWM_FREQ_HZ, .invert_output = 0 },
          .name = "I2C1", .fail_code = PROTO_ERR_I2C1 },
        { .chip = { .bus = &hi2c2, .addr = 0x42, .pwm_hz = PWM_FREQ_HZ, .invert_output = 0 },
          .name = "I2C2", .fail_code = PROTO_ERR_I2C2 },
    },
    .duty = PROTO_DEFAULT_DUTY,
};

/* ================================================================== */
/* 2. Pushing the state out to the hardware                           */
/* ================================================================== */

/* 0..255 -> 0..4095, rounded (matches the Reference tab) */
static uint16_t duty_to_12bit(uint8_t duty)
{
    return (uint16_t)(((uint32_t)duty * 8190u + 255u) / 510u);
}

/* Is this pin on? Bit 7 of byte 0 is pin 0, bit 0 of byte 1 is pin 15. */
static uint8_t pin_is_on(const uint8_t bits[2], uint8_t pin)
{
    return (bits[pin / 8u] >> (7u - (pin % 8u))) & 1u;
}

/* Send one board its 16 channel values. Sets the board up first if needed. */
static HAL_StatusTypeDef board_update(LedBoard *b, uint8_t duty)
{
    HAL_StatusTypeDef st;

    if (!b->ready) {                              /* first use, or recovering after an error */
        st = PCA9685_Init(&b->chip);
        if (st != HAL_OK) return st;
        b->ready = 1;
    }

    uint16_t on_value = duty_to_12bit(duty);
    uint16_t channel[PCA9685_NUM_CHANNELS];
    for (uint8_t pin = 0; pin < PCA9685_NUM_CHANNELS; pin++) {
        channel[pin] = pin_is_on(b->led_bits, pin) ? on_value : 0u;
    }

    st = PCA9685_WriteAll(&b->chip, channel);
    if (st != HAL_OK) b->ready = 0;               /* set it up again next time */
    return st;
}

/* Update every board. Returns PROTO_ERR_NONE, or the error code to report. */
static uint8_t controller_update(void)
{
    uint8_t failed_count = 0;
    uint8_t failed_code  = PROTO_ERR_NONE;

    for (uint8_t i = 0; i < PROTO_NUM_BOARDS; i++) {
        if (board_update(&ctrl.board[i], ctrl.duty) != HAL_OK) {
            failed_count++;
            failed_code = ctrl.board[i].fail_code;
        }
    }

    if (failed_count == 0)                 return PROTO_ERR_NONE;
    if (failed_count == PROTO_NUM_BOARDS)  return PROTO_ERR_BOTH;
    return failed_code;                    /* exactly one board failed */
}

/* ================================================================== */
/* 3. One function per CAN command                                    */
/*    Each returns PROTO_ERR_NONE or the reason it failed.            */
/* ================================================================== */

/* 0x200 LED State: 4 bytes = 32 LED bits */
static uint8_t cmd_led_state(const CanMsg *m)
{
    ProtoLedStateMsg msg;
    memcpy(&msg, m->data, sizeof msg);

    ctrl.board[0].led_bits[0] = msg.leds_1_8;     /* I2C1 pins 0..7  */
    ctrl.board[0].led_bits[1] = msg.leds_9_16;    /* I2C1 pins 8..15 */
    ctrl.board[1].led_bits[0] = msg.leds_17_24;   /* I2C2 pins 0..7  */
    ctrl.board[1].led_bits[1] = msg.leds_25_32;   /* I2C2 pins 8..15 */

    return controller_update();
}

/* 0x300 Set Duty Cycle: 1 byte. LEDs that are on change brightness right away. */
static uint8_t cmd_duty(const CanMsg *m)
{
    ProtoDutyMsg msg;
    memcpy(&msg, m->data, sizeof msg);

    ctrl.duty = msg.duty;
    return controller_update();
}

/* ================================================================== */
/* 4. The command table: to add a message, add one row and one function */
/* ================================================================== */
typedef uint8_t (*CommandFn)(const CanMsg *msg);

typedef struct {
    uint32_t    id;        /* CAN ID that triggers it                          */
    uint8_t     code;      /* PROTO_CMD_*, echoed back in the status frame     */
    uint8_t     dlc;       /* exactly this many data bytes, or "bad frame"     */
    CommandFn   run;       /* does the work                                    */
    const char *name;      /* for the log                                      */
} Command;

static const Command commands[] = {
    { PROTO_ID_LED_STATE, PROTO_CMD_LED_STATE, PROTO_DLC_LED_STATE, cmd_led_state, "LED State" },
    { PROTO_ID_DUTY,      PROTO_CMD_DUTY,      PROTO_DLC_DUTY,      cmd_duty,      "Duty Cycle" },
};
#define NUM_COMMANDS  (sizeof commands / sizeof commands[0])

/* ================================================================== */
/* 5. Handling a received frame                                       */
/* ================================================================== */

/* One reply per command: 0x400 if it worked, 0x404 if it failed. */
static void report(uint8_t command, uint8_t error)
{
    if (error == PROTO_ERR_NONE) {
        ProtoStatusOkMsg ok = { .command = command };
        CanComm_Send(PROTO_ID_STATUS_OK, (const uint8_t *)&ok, sizeof ok);
    } else {
        ProtoStatusErrMsg err = { .command = command, .error = error };
        CanComm_Send(PROTO_ID_STATUS_ERR, (const uint8_t *)&err, sizeof err);
    }
#if CMD_LOG
    printf("  -> %s cmd=%02X err=%02X\r\n",
           (error == PROTO_ERR_NONE) ? "0x400 OK " : "0x404 ERR", command, error);
#endif
}

static const Command *find_command(uint32_t id)
{
    for (uint32_t i = 0; i < NUM_COMMANDS; i++) {
        if (commands[i].id == id) return &commands[i];
    }
    return NULL;
}

static void handle(const CanMsg *m)
{
#if CMD_LOG
    printf("RX id=0x%03lX dlc=%u data=", (unsigned long)m->id, m->dlc);
    for (uint8_t i = 0; i < m->dlc; i++) printf("%02X ", m->data[i]);
    printf("\r\n");
#endif

    const Command *c = find_command(m->id);
    if (c == NULL) {                              /* unknown ID: 0x404, command FF, error 05 */
        report(PROTO_CMD_UNKNOWN, PROTO_ERR_UNKNOWN_ID);
        return;
    }

    if (m->dlc != c->dlc) {
        report(c->code, PROTO_ERR_BAD_FRAME);
    } else {
        report(c->code, c->run(m));
    }
}

/* ================================================================== */
/* Public functions                                                   */
/* ================================================================== */

#if CMD_LOG
/* Debug helper: list every device that answers on one I2C bus. */
static void i2c_scan(const LedBoard *b)
{
    uint8_t found = 0;
    printf("  %s scan:", b->name);
    for (uint8_t a = 0x08; a < 0x78; a++) {
        if (HAL_I2C_IsDeviceReady(b->chip.bus, (uint16_t)(a << 1), 1, 5) == HAL_OK) {
            printf(" 0x%02X", a);
            found++;
        }
    }
    if (!found) printf(" nothing answered (check power, GND, SDA/SCL wiring, pull-ups)");
    printf("\r\n");
}
#endif

void Commands_Init(void)
{
    /* all LEDs off, default duty, then wake both boards */
    for (uint8_t i = 0; i < PROTO_NUM_BOARDS; i++) {
        memset(ctrl.board[i].led_bits, 0, sizeof ctrl.board[i].led_bits);
        ctrl.board[i].ready = 0;
    }
    ctrl.duty = PROTO_DEFAULT_DUTY;

    uint8_t err = controller_update();
#if CMD_LOG
    printf("Commands ready. I2C init result: %02X (00 = both OK, 02 = I2C1 failed, 03 = I2C2 failed, 04 = both failed)\r\n", err);
    if (err != PROTO_ERR_NONE) {                  /* find out what IS on the buses */
        printf("  expected: I2C1 board at 0x%02X, I2C2 board at 0x%02X (0x70 = PCA9685 all-call, also fine)\r\n",
               ctrl.board[0].chip.addr, ctrl.board[1].chip.addr);
        for (uint8_t i = 0; i < PROTO_NUM_BOARDS; i++) i2c_scan(&ctrl.board[i]);
    }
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
