/* commands.c - the "brain": CAN message in -> PCA9685 boards -> status frame out
 *
 * Reading guide, top to bottom:
 *   1. PwmBoard / PwmState         what we keep track of
 *   2. board_update, pwm_update    push that state out over I2C
 *   3. cmd_*                       one function per CAN command
 *   4. commands[] table            which ID runs which function
 *   5. handle(), Commands_Poll     look up the ID, check the state and length, reply
 *
 * The device is a tiny two-state machine (FSM):
 *
 *   START STATE             normal operation: 0x200 and 0x300 are handled
 *       |  ^
 *       |  +-- 0x100 FF
 *       +----- 0x100 00
 *       v
 *   STOP STATE (power-up)   0x200 and 0x300 get 0x404 + 06, outputs hold (all off at power-up)
 *
 * In both states an ID we do not use is ignored (no reply).
 *
 * Words: "PWM pin 1..32" is what the PC talks about, "channel 0..15" is one
 * output of one PCA9685 chip. PWM pin n = board (n-1)/16, channel (n-1)%16.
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

/* PwmBoard: one PCA9685 board (16 PWM pins) and which of them we want on. */
typedef struct {
    Pca9685Device chip;         /* bus, address, PWM frequency, output polarity */
    const char   *name;         /* "I2C1" / "I2C2", for log messages            */
    uint8_t       fail_code;    /* PROTO_ERR_* we report if this board fails    */
    uint8_t       pin_bits[2];  /* wanted pins: [0] = channels 0..7, [1] = channels 8..15,
                                   bit 0 = lowest channel of the byte, 1 = on   */
    uint8_t       ready;        /* 1 = chip has been set up and is answering    */
} PwmBoard;

/* PwmState: everything we remember about the 32 PWM pins: both boards
 * and the one Duty Cycle that every pin that is on shares. */
typedef struct {
    PwmBoard board[PROTO_NUM_BOARDS];   /* board[0] = I2C1 = PWM pins 1..16, board[1] = I2C2 = pins 17..32 */
    uint8_t  duty;                      /* Duty Cycle 0x00..0xFF */
} PwmState;

/* Board settings live here, in one place.
 * invert_output: set to 1 if your LEDs sink current into the PCA9685 pin. */
static PwmState pwm = {
    .board = {
        { .chip = { .bus = &hi2c1, .addr = 0x41, .pwm_hz = PWM_FREQ_HZ, .invert_output = 0 },
          .name = "I2C1", .fail_code = PROTO_ERR_I2C1 },
        { .chip = { .bus = &hi2c2, .addr = 0x42, .pwm_hz = PWM_FREQ_HZ, .invert_output = 0 },
          .name = "I2C2", .fail_code = PROTO_ERR_I2C2 },
    },
    .duty = PROTO_DEFAULT_DUTY,
};

/* OperatingState: which of the two states the device is in. */
typedef enum {
    STATE_STOP  = 0,    /* only 0x100 gets through; the outputs hold what they had */
    STATE_START = 1     /* normal operation */
} OperatingState;

static OperatingState state = PROTO_POWER_UP_IN_START_STATE ? STATE_START : STATE_STOP;

/* ================================================================== */
/* 2. Pushing the state out to the hardware                           */
/* ================================================================== */

/* 0..255 -> 0..4095, rounded (matches the Reference tab) */
static uint16_t duty_to_12bit(uint8_t duty)
{
    return (uint16_t)(((uint32_t)duty * 8190u + 255u) / 510u);
}

/* Is this channel on? Bit 0 of byte 0 is channel 0, bit 7 of byte 1 is channel 15. */
static uint8_t channel_is_on(const uint8_t bits[2], uint8_t channel)
{
    return (bits[channel / 8u] >> (channel % 8u)) & 1u;
}

/* Send one board its 16 channel values. Sets the board up first if needed. */
static HAL_StatusTypeDef board_update(PwmBoard *b, uint8_t duty)
{
    HAL_StatusTypeDef st;

    if (!b->ready) {                              /* first use, or recovering after an error */
        st = PCA9685_Init(&b->chip);
        if (st != HAL_OK) return st;
        b->ready = 1;
    }

    uint16_t on_value = duty_to_12bit(duty);
    uint16_t value[PCA9685_NUM_CHANNELS];
    for (uint8_t ch = 0; ch < PCA9685_NUM_CHANNELS; ch++) {
        value[ch] = channel_is_on(b->pin_bits, ch) ? on_value : 0u;
    }

    st = PCA9685_WriteAll(&b->chip, value);
    if (st != HAL_OK) b->ready = 0;               /* set it up again next time */
    return st;
}

/* Update every board. Returns PROTO_ERR_NONE, or the error code to report. */
static uint8_t pwm_update(void)
{
    uint8_t failed_count = 0;
    uint8_t failed_code  = PROTO_ERR_NONE;

    for (uint8_t i = 0; i < PROTO_NUM_BOARDS; i++) {
        if (board_update(&pwm.board[i], pwm.duty) != HAL_OK) {
            failed_count++;
            failed_code = pwm.board[i].fail_code;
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

/* 0x100 Start/Stop: FF = Start State, 00 = Stop State. Nothing else is valid. */
static uint8_t cmd_start_stop(const CanFrame *f)
{
    ProtoStartStopMsg msg;
    memcpy(&msg, f->data, sizeof msg);

    if (msg.start == PROTO_START_VALUE)     state = STATE_START;
    else if (msg.start == PROTO_STOP_VALUE) state = STATE_STOP;
    else                                    return PROTO_ERR_BAD_FRAME;

#if CMD_LOG
    printf("  %s\r\n", (state == STATE_START) ? "START STATE: normal operation" : "STOP STATE: only 0x100 FF is accepted");
#endif
    return PROTO_ERR_NONE;
}

/* 0x200 PWM State: 4 bytes = 32 PWM pin bits, little-endian (data[0] = pins 1..8) */
static uint8_t cmd_pwm_state(const CanFrame *f)
{
    ProtoPwmStateMsg msg;
    memcpy(&msg, f->data, sizeof msg);

    pwm.board[0].pin_bits[0] = msg.pins_1_8;      /* I2C1 channels 0..7  */
    pwm.board[0].pin_bits[1] = msg.pins_9_16;     /* I2C1 channels 8..15 */
    pwm.board[1].pin_bits[0] = msg.pins_17_24;    /* I2C2 channels 0..7  */
    pwm.board[1].pin_bits[1] = msg.pins_25_32;    /* I2C2 channels 8..15 */

    return pwm_update();
}

/* 0x300 Set Duty Cycle: 1 byte. Pins that are on change brightness right away. */
static uint8_t cmd_duty_cycle(const CanFrame *f)
{
    ProtoDutyCycleMsg msg;
    memcpy(&msg, f->data, sizeof msg);

    pwm.duty = msg.duty;
    return pwm_update();
}

/* ================================================================== */
/* 4. The command table: to add a message, add one row and one function */
/* ================================================================== */
typedef uint8_t (*CommandFn)(const CanFrame *frame);

/* CommandTableEntry: one row of the table, "this CAN ID runs this function". */
typedef struct {
    uint32_t    id;        /* CAN ID that triggers it                          */
    uint8_t     code;      /* PROTO_CMD_*, echoed back in the status frame     */
    uint8_t     dlc;       /* exactly this many data bytes, or "bad frame"     */
    CommandFn   run;       /* does the work                                    */
    const char *name;      /* for the log                                      */
} CommandTableEntry;

static const CommandTableEntry commands[] = {
    { PROTO_ID_START_STOP, PROTO_CMD_START_STOP, PROTO_DLC_START_STOP, cmd_start_stop, "Start/Stop" },
    { PROTO_ID_PWM_STATE,  PROTO_CMD_PWM_STATE,  PROTO_DLC_PWM_STATE,  cmd_pwm_state,  "PWM State"  },
    { PROTO_ID_DUTY_CYCLE, PROTO_CMD_DUTY_CYCLE, PROTO_DLC_DUTY_CYCLE, cmd_duty_cycle, "Duty Cycle" },
};
#define NUM_COMMANDS  (sizeof commands / sizeof commands[0])

/* ================================================================== */
/* 5. Handling a received frame                                       */
/* ================================================================== */

/* One reply per command we handle: 0x400 if it worked, 0x404 if it failed. */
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

static const CommandTableEntry *find_command(uint32_t id)
{
    for (uint32_t i = 0; i < NUM_COMMANDS; i++) {
        if (commands[i].id == id) return &commands[i];
    }
    return NULL;
}

/* The order of the checks is the flowchart: ID known? -> Start State, or 0x100? -> length right? -> run. */
static void handle(const CanFrame *f)
{
#if CMD_LOG
    printf("RX id=0x%03lX dlc=%u data=", (unsigned long)f->id, f->dlc);
    for (uint8_t i = 0; i < f->dlc; i++) printf("%02X ", f->data[i]);
    printf("\r\n");
#endif

    const CommandTableEntry *c = find_command(f->id);
    if (c == NULL) return;                        /* not our ID: ignore it, no reply (other devices share the bus) */

    if (state == STATE_STOP && c->id != PROTO_ID_START_STOP) {   /* Stop State: only 0x100 gets through */
        report(c->code, PROTO_ERR_STOP_STATE);
        return;
    }

    if (f->dlc != c->dlc) {
        report(c->code, PROTO_ERR_BAD_FRAME);
    } else {
        report(c->code, c->run(f));
    }
}

/* ================================================================== */
/* Public functions                                                   */
/* ================================================================== */

#if CMD_LOG
/* Debug helper: list every device that answers on one I2C bus. */
static void i2c_scan(const PwmBoard *b)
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
    /* all PWM pins off, default duty, then wake both boards */
    for (uint8_t i = 0; i < PROTO_NUM_BOARDS; i++) {
        memset(pwm.board[i].pin_bits, 0, sizeof pwm.board[i].pin_bits);
        pwm.board[i].ready = 0;
    }
    pwm.duty = PROTO_DEFAULT_DUTY;
    state = PROTO_POWER_UP_IN_START_STATE ? STATE_START : STATE_STOP;

    uint8_t err = pwm_update();
#if CMD_LOG
    printf("Commands ready (%s). I2C init result: %02X (00 = both OK, 02 = I2C1 failed, 03 = I2C2 failed, 04 = both failed)\r\n",
           (state == STATE_START) ? "Start State" : "Stop State", err);
    if (err != PROTO_ERR_NONE) {                  /* find out what IS on the buses */
        printf("  expected: I2C1 board at 0x%02X, I2C2 board at 0x%02X (0x70 = PCA9685 all-call, also fine)\r\n",
               pwm.board[0].chip.addr, pwm.board[1].chip.addr);
        for (uint8_t i = 0; i < PROTO_NUM_BOARDS; i++) i2c_scan(&pwm.board[i]);
    }
#else
    (void)err;
#endif
}

void Commands_Poll(void)
{
    CanFrame f;
    while (CanComm_Pop(&f)) {
        handle(&f);
    }
}
