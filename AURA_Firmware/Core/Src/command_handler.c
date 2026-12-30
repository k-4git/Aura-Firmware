/* =============================================================================
 * command_handler.c  -  what each received CAN message means (see command_handler.h)
 * =============================================================================
 * Reading guide, top to bottom:
 *   1. State                  OperatingState: Start State or Stop State
 *   2. Command functions      one function per CAN command (run_...)
 *   3. Command list           which CAN ID runs which function
 *   4. Handling one frame     the checks from the flowchart, then the reply
 *   5. Public functions       CommandHandler_Init, CommandHandler_Poll
 *
 *   START STATE               normal operation: PWM State and Duty Cycle are handled
 *       |  ^
 *       |  +-- Start/Stop FF
 *       +----- Start/Stop 00
 *       v
 *   STOP STATE                all 32 PWM outputs OFF (solenoids closed);
 *                             PWM State and Duty Cycle get Status Error + 06
 *
 * The CAN IDs come from config.can_id in configuration.c.
 *
 * This file was first generated using AI then reviewed & commented by the developer.
 * ========================================================================== */

//Inlcude files
#include "command_handler.h"
#include "can_bus.h"
#include "configuration.h"
#include "protocol.h"
#include "pwm_outputs.h"
#include <stdio.h>
#include <string.h>

//TIM3 handle from main.c - used for the 2.5s timeout
extern TIM_HandleTypeDef htim3;

/* =============================================================================
 * 1. State
 * ========================================================================== */

/* OperatingState: which of the two states the device is in. */
typedef enum {
    STOP_STATE  = 0,    /* all PWM outputs off; only Start/Stop is handled */
    START_STATE = 1     /* normal operation */
} OperatingState;

static OperatingState operating_state;

/* =============================================================================
 * 2. Command functions: one per CAN command
 *    Each receives a frame whose ID and length are already checked, and
 *    returns PROTOCOL_ERROR_NONE or the reason it failed.
 * ========================================================================== */

/* -----------------------------------------------------------------------------
 * run_start_stop - Start/Stop (default ID 0x100).
 *   data[0] = FF: go to the Start State. The outputs stay off until the PC
 *                 sends a PWM State command.
 *   data[0] = 00: go to the Stop State and turn EVERY PWM output off
 *                 (all solenoids closed), whatever was on before.
 *   Any other value: error 01 (bad frame), and nothing changes.
 *   Returns: PROTOCOL_ERROR_NONE, or a board error if a board did not answer
 *            while turning everything off. The device is in the Stop State
 *            either way, so no other command can turn an output on.
 * -------------------------------------------------------------------------- */
static uint8_t run_start_stop(const CanFrame *frame) {
    //Copying the data from frame into message (struct)
    ProtocolStartStopMessage message;
    memcpy(&message, frame->data, sizeof message);
    uint8_t error_code = PROTOCOL_ERROR_NONE;

    //Checking CAN ID and setting the state accordingly
    if (message.start == PROTOCOL_START_VALUE) {
        operating_state = START_STATE;
    } else if (message.start == PROTOCOL_STOP_VALUE) {
        operating_state = STOP_STATE;
        error_code = PwmOutputs_TurnAllOff();
    } else {
        return PROTOCOL_ERROR_BAD_FRAME;
    }

    //Debug print
    if (config.print_debug_messages) {
        printf("  %s\r\n", (operating_state == START_STATE) ? "START STATE: normal operation"
                                                             : "STOP STATE: all PWM outputs off, only Start/Stop FF is accepted");
    }
    return error_code;
}

/* -----------------------------------------------------------------------------
 * run_pwm_state - PWM State (default ID 0x200).
 *   The 4 data bytes are one 32-bit number, lowest byte on the right
 *   (data[3] = PWM pins 1..8 ... data[0] = PWM pins 25..32).
 *   We put the bytes back together into that number and hand it on.
 * -------------------------------------------------------------------------- */
static uint8_t run_pwm_state(const CanFrame *frame) {
    ProtocolPwmStateMessage message;
    memcpy(&message, frame->data, sizeof message);

    //Reset the 2.5 s TIM3 watchdog whenever a 0x200 command arrives
    __HAL_TIM_SET_COUNTER(&htim3, 0);
    __HAL_TIM_CLEAR_FLAG(&htim3, TIM_FLAG_UPDATE);
    HAL_TIM_Base_Start_IT(&htim3);

    uint32_t pins_on = ((uint32_t)message.pins_25_32 << 24)
                     | ((uint32_t)message.pins_17_24 << 16)
                     | ((uint32_t)message.pins_9_16  << 8)
                     |  (uint32_t)message.pins_1_8;

    return PwmOutputs_SetPins(pins_on);
}

/* -----------------------------------------------------------------------------
 * run_duty_cycle - Duty Cycle (default ID 0x300).
 *   data[0] = 00 (0%) .. FF (100%), for every PWM pin that is on.
 * -------------------------------------------------------------------------- */
static uint8_t run_duty_cycle(const CanFrame *frame) {
    ProtocolDutyCycleMessage message;
    memcpy(&message, frame->data, sizeof message);

    return PwmOutputs_SetDutyCycle(message.duty_cycle);
}

/* =============================================================================
 * 3. Command list
 *    To add a CAN command:
 *      a. add its ID to CanIdSettings (configuration.h) and give it a value (configuration.c)
 *      b. add its command code and message struct to protocol.h
 *      c. write one run_...() function above
 *      d. add one Command below and one line in find_command()
 * ========================================================================== */

/* Command: everything we need to know to handle one kind of CAN command. */
typedef struct {
    const char *name;                             /* printed on COM4                                */
    uint8_t     command_code;                     /* PROTOCOL_COMMAND_*, sent back as data[0] of the reply */
    uint8_t     expected_dlc;                     /* the frame must have exactly this many data bytes */
    uint8_t   (*run)(const CanFrame *frame);      /* the function that does the work                */
} Command;

static const Command start_stop_command = { "Start/Stop", PROTOCOL_COMMAND_START_STOP, PROTOCOL_DLC_START_STOP, run_start_stop };
static const Command pwm_state_command  = { "PWM State",  PROTOCOL_COMMAND_PWM_STATE,  PROTOCOL_DLC_PWM_STATE,  run_pwm_state  };
static const Command duty_cycle_command = { "Duty Cycle", PROTOCOL_COMMAND_DUTY_CYCLE, PROTOCOL_DLC_DUTY_CYCLE, run_duty_cycle };

/* -----------------------------------------------------------------------------
 * find_command - which command uses this CAN ID?
 *   Returns: the command, or NULL if the ID is not one of ours.
 * -------------------------------------------------------------------------- */
static const Command *find_command(uint32_t can_id) {
    if (can_id == config.can_id.start_stop) return &start_stop_command;
    if (can_id == config.can_id.pwm_state)  return &pwm_state_command;
    if (can_id == config.can_id.duty_cycle) return &duty_cycle_command;
    return NULL;
}

/* =============================================================================
 * 4. Handling one received frame
 * ========================================================================== */

/* -----------------------------------------------------------------------------
 * send_reply - send the one reply every command we handle gets.
 *   error_code = PROTOCOL_ERROR_NONE -> Status OK    with data [command_code]
 *   anything else                    -> Status Error with data [command_code, error_code]
 * -------------------------------------------------------------------------- */
static void send_reply(uint8_t command_code, uint8_t error_code) {
    if (error_code == PROTOCOL_ERROR_NONE) {
        ProtocolStatusOkMessage reply = { .command = command_code };
        CanBus_Send(config.can_id.status_ok, (const uint8_t *)&reply, sizeof reply);
    } else {
        ProtocolStatusErrorMessage reply = { .command = command_code, .error = error_code };
        CanBus_Send(config.can_id.status_error, (const uint8_t *)&reply, sizeof reply);
    }

    //Debug print
    if (config.print_debug_messages) {
        printf("  -> %s command=%02X error=%02X\r\n",
               (error_code == PROTOCOL_ERROR_NONE) ? "Status OK   " : "Status Error", command_code, error_code);
    }
}

/* -----------------------------------------------------------------------------
 * print_frame - print one received frame on COM4, e.g.
 *   RX id=0x200 dlc=4 data=00 00 00 04
 * -------------------------------------------------------------------------- */
static void print_frame(const CanFrame *frame) {
    printf("RX id=0x%03lX dlc=%u data=", (unsigned long)frame->id, frame->dlc);
    for (uint8_t byte = 0; byte < frame->dlc; byte++) printf("%02X ", frame->data[byte]);
    printf("\r\n");
}

/* -----------------------------------------------------------------------------
 * handle_frame - decide what to do with one received frame.
 *   The checks run in the same order as the flowchart:
 *     1. Is the ID one of ours?             no -> ignore it, NO reply
 *     2. Start State, or is it Start/Stop?  no -> Status Error, code 06
 *     3. Is the number of data bytes right? no -> Status Error, code 01
 *     4. Run the command                    -> Status OK, or Status Error with its code
 * -------------------------------------------------------------------------- */
static void handle_frame(const CanFrame *frame) {
    //Print what was recieved if debug is enabled
    if (config.print_debug_messages) print_frame(frame);
    
    //Extracting CAN ID
    const Command *command = find_command(frame->id);

    //Not a CAN ID recognized by this firmware: other devices share the bus, so stay quiet
    if (command == NULL) return;         

    if (operating_state == STOP_STATE && command != &start_stop_command) {
        send_reply(command->command_code, PROTOCOL_ERROR_STOP_STATE);
        return;
    }

    if (frame->dlc != command->expected_dlc) {
        send_reply(command->command_code, PROTOCOL_ERROR_BAD_FRAME);
        return;
    }

    uint8_t error_code = command->run(frame);
    send_reply(command->command_code, error_code);
}

/* =============================================================================
 * 5. Public functions (described in command_handler.h)
 * ========================================================================== */

void CommandHandler_Init(void) {
    operating_state = config.power_up_in_start_state ? START_STATE : STOP_STATE;

    if (config.print_debug_messages) {
        printf("Command handler ready: %s\r\n",
               (operating_state == START_STATE) ? "START STATE" : "STOP STATE (send Start/Stop FF to start)");
    }
}

void CommandHandler_Poll(void) {
    CanFrame frame;
    while (CanBus_ReadFrame(&frame)) {
        handle_frame(&frame);
    }
}
