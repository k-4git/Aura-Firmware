/* =============================================================================
 * command_handler.h  -  what each received CAN message means
 * =============================================================================
 * Takes received frames from can_bus.c, checks them, tells pwm_outputs.c what
 * to do, and sends exactly one reply per command: Status OK (0x400) or
 * Status Error (0x404). CAN IDs that are not ours are ignored with no reply.
 *
 * The device is a two-state machine:
 *   START STATE   normal operation: PWM State and Duty Cycle are handled
 *   STOP STATE    every PWM output is turned OFF (all solenoids closed).
 *                 Only Start/Stop is handled; the others get error 06.
 *   Start/Stop with FF -> Start State.   Start/Stop with 00 -> Stop State.
 *   Power-up state: config.power_up_in_start_state in configuration.c.
 * ========================================================================== */
#ifndef COMMAND_HANDLER_H
#define COMMAND_HANDLER_H

/*
 * CommandHandler_Init - go to the power-up state (Start or Stop, from configuration.c).
 *   Call once at start-up, after PwmOutputs_Init().
 */
void CommandHandler_Init(void);

/*
 * CommandHandler_Poll - handle every frame waiting in the CAN receive queue.
 *   Call on every pass of the main loop. Returns when the queue is empty.
 */
void CommandHandler_Poll(void);

#endif /* COMMAND_HANDLER_H */
