/* =============================================================================
 * commands.c  -  the "brain": CAN frame in -> PCA9685 boards -> status reply out
 * =============================================================================
 * Reading guide, top to bottom:
 *   1. State                  PwmBoard, PwmState, OperatingState: what we remember
 *   2. Writing the outputs    write_board_outputs, write_all_boards
 *   3. Command handlers       one function per CAN command (handle_...)
 *   4. Command table          which CAN ID runs which handler
 *   5. Handling one frame     handle_frame: the checks in the flowchart, then the reply
 *   6. Public functions       Commands_Init, Commands_Poll
 *
 * The device is a two-state machine:
 *
 *   START STATE               normal operation: 0x200 and 0x300 are handled
 *       |  ^
 *       |  +-- 0x100 FF
 *       +----- 0x100 00
 *       v
 *   STOP STATE (power-up)     0x200 and 0x300 get 0x404 + 06; outputs hold
 *                             (all off right after power-up)
 *
 * In both states a CAN ID we do not use is ignored with no reply.
 *
 * Words: "PWM pin 1..32" is what the PC talks about; "channel 0..15" is one
 * output of one PCA9685. PWM pin n = board (n-1)/16, channel (n-1)%16.
 * ========================================================================== */
#include "commands.h"
#include "can_comm.h"
#include "pca9685.h"
#include "protocol.h"
#include <stdio.h>
#include <string.h>

#define CMD_LOG        1        /* 1 = print every frame, every reply and the I2C scan on COM4 */
#define PWM_FREQ_HZ    1000u    /* PCA9685 PWM frequency */

extern I2C_HandleTypeDef hi2c1; /* created by CubeMX in main.c */
extern I2C_HandleTypeDef hi2c2;

/* =============================================================================
 * 1. State
 * ========================================================================== */

/* PwmBoard: one PCA9685 board (16 channels) and which channels we want on. */
typedef struct {
    Pca9685Device chip;               /* how to reach the chip: I2C bus, address, frequency, polarity */
    const char   *bus_name;           /* "I2C1" or "I2C2", used in log messages                */
    uint8_t       error_if_failed;    /* PROTO_ERR_I2C1 or PROTO_ERR_I2C2: reported if this board fails */
    uint8_t       wanted_pins[2];     /* which channels should be on, one bit each, 1 = on:
                                           wanted_pins[0] bit 0..7 = channels 0..7
                                           wanted_pins[1] bit 0..7 = channels 8..15           */
    uint8_t       is_initialised;     /* 1 = PCA9685_Init worked and the chip is answering.
                                         0 = set it up again before the next write.            */
} PwmBoard;

/* PwmState: everything we remember about the 32 PWM pins:
 * the two boards, and the one Duty Cycle shared by every pin that is on. */
typedef struct {
    PwmBoard board[PROTO_NUM_BOARDS];  /* board[0] = I2C1 = PWM pins 1..16, board[1] = I2C2 = PWM pins 17..32 */
    uint8_t  duty_cycle;               /* 0x00 (0%) .. 0xFF (100%), as received in 0x300 */
} PwmState;

/* The board settings live here, in one place.
 *   i2c_address_7bit: set by the solder jumpers on each board (A0 -> 0x41, A1 -> 0x42).
 *   invert_output:    set to 1 if the LEDs are wired so they light when the pin is LOW. */
static PwmState pwm_state = {
    .board = {
        { .chip = { .i2c_bus = &hi2c1, .i2c_address_7bit = 0x41, .pwm_frequency_hz = PWM_FREQ_HZ, .invert_output = 0 },
          .bus_name = "I2C1", .error_if_failed = PROTO_ERR_I2C1 },
        { .chip = { .i2c_bus = &hi2c2, .i2c_address_7bit = 0x42, .pwm_frequency_hz = PWM_FREQ_HZ, .invert_output = 0 },
          .bus_name = "I2C2", .error_if_failed = PROTO_ERR_I2C2 },
    },
    .duty_cycle = PROTO_DEFAULT_DUTY,
};

/* OperatingState: which of the two states the device is in. */
typedef enum {
    STATE_STOP  = 0,    /* only 0x100 gets through; the outputs hold what they had */
    STATE_START = 1     /* normal operation */
} OperatingState;

static OperatingState operating_state = PROTO_POWER_UP_IN_START_STATE ? STATE_START : STATE_STOP;

/* =============================================================================
 * 2. Writing the outputs to the boards
 * ========================================================================== */

/* -----------------------------------------------------------------------------
 * duty_byte_to_12bit - convert the 0x300 Duty Cycle byte to the PCA9685's scale.
 *   duty_byte: 0..255.
 *   Returns:   0..4095, rounded to the nearest whole number
 *              (= duty_byte * 4095 / 255, same as the Reference tab).
 *   The "* 2 ... + 255) / 510" form does the rounding with whole numbers only.
 * -------------------------------------------------------------------------- */
static uint16_t duty_byte_to_12bit(uint8_t duty_byte)
{
    return (uint16_t)(((uint32_t)duty_byte * 8190u + 255u) / 510u);
}

/* -----------------------------------------------------------------------------
 * is_channel_wanted_on - look up one channel's bit in wanted_pins.
 *   channel: 0..15. Channel 0 is bit 0 of wanted_pins[0], channel 15 is bit 7
 *            of wanted_pins[1].
 *   Returns: 1 if that channel should be on, 0 if off.
 * -------------------------------------------------------------------------- */
static uint8_t is_channel_wanted_on(const uint8_t wanted_pins[2], uint8_t channel)
{
    uint8_t byte_index = (uint8_t)(channel / 8u);     /* which of the 2 bytes */
    uint8_t bit_index  = (uint8_t)(channel % 8u);     /* which bit in that byte */
    return (uint8_t)((wanted_pins[byte_index] >> bit_index) & 1u);
}

/* -----------------------------------------------------------------------------
 * write_board_outputs - send one board the value of all 16 of its channels.
 *   board:      the board to update.
 *   duty_byte:  the Duty Cycle (0..255) for every channel that is on.
 *   Returns:    HAL_OK, or the I2C error.
 *   If the board is not set up yet (first use, or it failed last time),
 *   it is set up first. That is how a board plugged in late starts working.
 * -------------------------------------------------------------------------- */
static HAL_StatusTypeDef write_board_outputs(PwmBoard *board, uint8_t duty_byte)
{
    HAL_StatusTypeDef i2c_result;

    if (!board->is_initialised) {
        i2c_result = PCA9685_Init(&board->chip);
        if (i2c_result != HAL_OK) return i2c_result;
        board->is_initialised = 1;
    }

    uint16_t duty_when_on = duty_byte_to_12bit(duty_byte);
    uint16_t channel_duty[PCA9685_NUM_CHANNELS];
    for (uint8_t channel = 0; channel < PCA9685_NUM_CHANNELS; channel++) {
        channel_duty[channel] = is_channel_wanted_on(board->wanted_pins, channel) ? duty_when_on : 0u;
    }

    i2c_result = PCA9685_WriteAll(&board->chip, channel_duty);
    if (i2c_result != HAL_OK) board->is_initialised = 0;    /* set it up again next time */
    return i2c_result;
}

/* -----------------------------------------------------------------------------
 * write_all_boards - send the current pwm_state to both boards.
 *   Returns: the error code for the reply:
 *              PROTO_ERR_NONE  both boards worked
 *              PROTO_ERR_I2C1  only the I2C1 board failed
 *              PROTO_ERR_I2C2  only the I2C2 board failed
 *              PROTO_ERR_BOTH  both failed
 *   A board that works is still updated when the other one fails.
 * -------------------------------------------------------------------------- */
static uint8_t write_all_boards(void)
{
    uint8_t boards_failed      = 0;
    uint8_t error_of_last_fail = PROTO_ERR_NONE;

    for (uint8_t board_index = 0; board_index < PROTO_NUM_BOARDS; board_index++) {
        PwmBoard *board = &pwm_state.board[board_index];
        if (write_board_outputs(board, pwm_state.duty_cycle) != HAL_OK) {
            boards_failed++;
            error_of_last_fail = board->error_if_failed;
        }
    }

    if (boards_failed == 0)                return PROTO_ERR_NONE;
    if (boards_failed == PROTO_NUM_BOARDS) return PROTO_ERR_BOTH;
    return error_of_last_fail;             /* exactly one board failed */
}

/* =============================================================================
 * 3. Command handlers: one function per CAN command
 *    Each one receives a frame whose ID and length are already checked,
 *    and returns PROTO_ERR_NONE or the reason it failed.
 * ========================================================================== */

/* -----------------------------------------------------------------------------
 * handle_start_stop - 0x100 Start / Stop.
 *   data[0] = FF: go to the Start State.  data[0] = 00: go to the Stop State.
 *   Any other value: error 01 (bad frame), and the state does not change.
 *   The outputs are not touched: they hold their last value in either state.
 * -------------------------------------------------------------------------- */
static uint8_t handle_start_stop(const CanFrame *frame)
{
    ProtoStartStopMsg message;
    memcpy(&message, frame->data, sizeof message);

    if (message.start == PROTO_START_VALUE)     operating_state = STATE_START;
    else if (message.start == PROTO_STOP_VALUE) operating_state = STATE_STOP;
    else                                        return PROTO_ERR_BAD_FRAME;

#if CMD_LOG
    printf("  %s\r\n", (operating_state == STATE_START) ? "START STATE: normal operation"
                                                         : "STOP STATE: only 0x100 FF is accepted");
#endif
    return PROTO_ERR_NONE;
}

/* -----------------------------------------------------------------------------
 * handle_pwm_state - 0x200 PWM State.
 *   4 data bytes = one 32-bit number, lowest byte on the right:
 *     data[3] = PWM pins 1..8   -> I2C1 channels 0..7
 *     data[2] = PWM pins 9..16  -> I2C1 channels 8..15
 *     data[1] = PWM pins 17..24 -> I2C2 channels 0..7
 *     data[0] = PWM pins 25..32 -> I2C2 channels 8..15
 *   Every frame sets ALL 32 pins: a 0 bit turns that pin off.
 * -------------------------------------------------------------------------- */
static uint8_t handle_pwm_state(const CanFrame *frame)
{
    ProtoPwmStateMsg message;
    memcpy(&message, frame->data, sizeof message);

    pwm_state.board[0].wanted_pins[0] = message.pins_1_8;      /* I2C1 channels 0..7  */
    pwm_state.board[0].wanted_pins[1] = message.pins_9_16;     /* I2C1 channels 8..15 */
    pwm_state.board[1].wanted_pins[0] = message.pins_17_24;    /* I2C2 channels 0..7  */
    pwm_state.board[1].wanted_pins[1] = message.pins_25_32;    /* I2C2 channels 8..15 */

    return write_all_boards();
}

/* -----------------------------------------------------------------------------
 * handle_duty_cycle - 0x300 Set Duty Cycle.
 *   data[0] = 00 (0%) .. FF (100%). Applies to every PWM pin that is on,
 *   straight away. Pins that are off stay off.
 * -------------------------------------------------------------------------- */
static uint8_t handle_duty_cycle(const CanFrame *frame)
{
    ProtoDutyCycleMsg message;
    memcpy(&message, frame->data, sizeof message);

    pwm_state.duty_cycle = message.duty;
    return write_all_boards();
}

/* =============================================================================
 * 4. Command table
 *    To add a CAN command: add its ID and struct in protocol.h, write one
 *    handle_...() function above, and add one row here.
 * ========================================================================== */

/* CommandHandler: the shape every handle_...() function has. */
typedef uint8_t (*CommandHandler)(const CanFrame *frame);

/* CommandTableEntry: one row of the table, "this CAN ID runs this handler". */
typedef struct {
    uint32_t       can_id;          /* CAN ID that triggers this command                 */
    uint8_t        command_code;    /* PROTO_CMD_*, sent back as data[0] of the reply    */
    uint8_t        expected_dlc;    /* the frame must have exactly this many data bytes  */
    CommandHandler handler;         /* the function that does the work                   */
    const char    *log_name;        /* name printed on COM4                              */
} CommandTableEntry;

static const CommandTableEntry command_table[] = {
    { PROTO_ID_START_STOP, PROTO_CMD_START_STOP, PROTO_DLC_START_STOP, handle_start_stop, "Start/Stop" },
    { PROTO_ID_PWM_STATE,  PROTO_CMD_PWM_STATE,  PROTO_DLC_PWM_STATE,  handle_pwm_state,  "PWM State"  },
    { PROTO_ID_DUTY_CYCLE, PROTO_CMD_DUTY_CYCLE, PROTO_DLC_DUTY_CYCLE, handle_duty_cycle, "Duty Cycle" },
};
#define COMMAND_TABLE_ROWS  (sizeof command_table / sizeof command_table[0])

/* =============================================================================
 * 5. Handling one received frame
 * ========================================================================== */

/* -----------------------------------------------------------------------------
 * send_status_reply - send the one reply every handled command gets.
 *   command_code: PROTO_CMD_* of the command we are answering.
 *   error_code:   PROTO_ERR_NONE -> send 0x400 with data [command_code]
 *                 anything else  -> send 0x404 with data [command_code, error_code]
 * -------------------------------------------------------------------------- */
static void send_status_reply(uint8_t command_code, uint8_t error_code)
{
    if (error_code == PROTO_ERR_NONE) {
        ProtoStatusOkMsg ok_reply = { .command = command_code };
        CanComm_Send(PROTO_ID_STATUS_OK, (const uint8_t *)&ok_reply, sizeof ok_reply);
    } else {
        ProtoStatusErrMsg error_reply = { .command = command_code, .error = error_code };
        CanComm_Send(PROTO_ID_STATUS_ERR, (const uint8_t *)&error_reply, sizeof error_reply);
    }
#if CMD_LOG
    printf("  -> %s cmd=%02X err=%02X\r\n",
           (error_code == PROTO_ERR_NONE) ? "0x400 OK " : "0x404 ERR", command_code, error_code);
#endif
}

/* -----------------------------------------------------------------------------
 * find_command - look up a CAN ID in command_table.
 *   Returns: the matching row, or NULL if no command uses that ID.
 * -------------------------------------------------------------------------- */
static const CommandTableEntry *find_command(uint32_t can_id)
{
    for (uint32_t row = 0; row < COMMAND_TABLE_ROWS; row++) {
        if (command_table[row].can_id == can_id) return &command_table[row];
    }
    return NULL;
}

#if CMD_LOG
/* -----------------------------------------------------------------------------
 * print_received_frame - print one received frame on COM4, e.g.
 *   RX id=0x200 dlc=4 data=00 00 00 04
 * -------------------------------------------------------------------------- */
static void print_received_frame(const CanFrame *frame)
{
    printf("RX id=0x%03lX dlc=%u data=", (unsigned long)frame->id, frame->dlc);
    for (uint8_t byte = 0; byte < frame->dlc; byte++) printf("%02X ", frame->data[byte]);
    printf("\r\n");
}
#endif

/* -----------------------------------------------------------------------------
 * handle_frame - decide what to do with one received frame.
 *   The checks run in the same order as the flowchart:
 *     1. Is the ID one of ours?        no  -> ignore it, NO reply
 *     2. Start State, or is it 0x100?  no  -> reply 0x404 <command> 06
 *     3. Is the length right?          no  -> reply 0x404 <command> 01
 *     4. Run the handler               -> reply 0x400, or 0x404 with its error
 * -------------------------------------------------------------------------- */
static void handle_frame(const CanFrame *frame)
{
#if CMD_LOG
    print_received_frame(frame);
#endif

    const CommandTableEntry *command = find_command(frame->id);
    if (command == NULL) return;       /* not our ID: other devices share the bus, so stay quiet */

    if (operating_state == STATE_STOP && command->can_id != PROTO_ID_START_STOP) {
        send_status_reply(command->command_code, PROTO_ERR_STOP_STATE);
        return;
    }

    if (frame->dlc != command->expected_dlc) {
        send_status_reply(command->command_code, PROTO_ERR_BAD_FRAME);
        return;
    }

    uint8_t error_code = command->handler(frame);
    send_status_reply(command->command_code, error_code);
}

#if CMD_LOG
/* -----------------------------------------------------------------------------
 * print_i2c_scan - debug helper: list every address that answers on one bus.
 *   Tries every valid 7-bit address (0x08..0x77). Used at start-up when a
 *   board did not answer, to show whether the board is at a different address
 *   or whether nothing is on the bus at all.
 * -------------------------------------------------------------------------- */
static void print_i2c_scan(const PwmBoard *board)
{
    uint8_t devices_found = 0;

    printf("  %s scan:", board->bus_name);
    for (uint8_t address = 0x08; address < 0x78; address++) {
        if (HAL_I2C_IsDeviceReady(board->chip.i2c_bus, (uint16_t)(address << 1), 1, 5) == HAL_OK) {
            printf(" 0x%02X", address);
            devices_found++;
        }
    }
    if (devices_found == 0) printf(" nothing answered (check power, GND, SDA/SCL wiring, pull-ups)");
    printf("\r\n");
}
#endif

/* =============================================================================
 * 6. Public functions (declared in commands.h)
 * ========================================================================== */

/* -----------------------------------------------------------------------------
 * Commands_Init - see commands.h
 * -------------------------------------------------------------------------- */
void Commands_Init(void)
{
    for (uint8_t board_index = 0; board_index < PROTO_NUM_BOARDS; board_index++) {
        memset(pwm_state.board[board_index].wanted_pins, 0, sizeof pwm_state.board[board_index].wanted_pins);
        pwm_state.board[board_index].is_initialised = 0;
    }
    pwm_state.duty_cycle = PROTO_DEFAULT_DUTY;
    operating_state = PROTO_POWER_UP_IN_START_STATE ? STATE_START : STATE_STOP;

    uint8_t init_error = write_all_boards();     /* sets up both boards, all pins off */

#if CMD_LOG
    printf("Commands ready (%s). I2C init result: %02X (00 = both OK, 02 = I2C1 failed, 03 = I2C2 failed, 04 = both failed)\r\n",
           (operating_state == STATE_START) ? "Start State" : "Stop State", init_error);
    if (init_error != PROTO_ERR_NONE) {
        printf("  expected: I2C1 board at 0x%02X, I2C2 board at 0x%02X (0x70 = PCA9685 all-call, also fine)\r\n",
               pwm_state.board[0].chip.i2c_address_7bit, pwm_state.board[1].chip.i2c_address_7bit);
        for (uint8_t board_index = 0; board_index < PROTO_NUM_BOARDS; board_index++) {
            print_i2c_scan(&pwm_state.board[board_index]);
        }
    }
#else
    (void)init_error;
#endif
}

/* -----------------------------------------------------------------------------
 * Commands_Poll - see commands.h
 * -------------------------------------------------------------------------- */
void Commands_Poll(void)
{
    CanFrame frame;
    while (CanComm_Pop(&frame)) {
        handle_frame(&frame);
    }
}
