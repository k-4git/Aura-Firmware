/* =============================================================================
 * commands.h  -  what each CAN message means
 * =============================================================================
 * Takes received frames from can_comm, decides what they mean, drives the two
 * PCA9685 boards, and sends one 0x400 (OK) or 0x404 (error) reply per command.
 * ========================================================================== */
#ifndef COMMANDS_H
#define COMMANDS_H

/*
 * Commands_Init - put everything in its power-up state.
 *   What it does: all 32 PWM pins off, Duty Cycle = PROTO_DEFAULT_DUTY,
 *                 state = Stop State (see PROTO_POWER_UP_IN_START_STATE),
 *                 then sets up both PCA9685 boards. If a board does not answer,
 *                 prints an I2C scan on COM4 to help find the wiring problem.
 *   Call once at start-up, after CanComm_Init().
 */
void Commands_Init(void);

/*
 * Commands_Poll - handle every frame waiting in the receive queue.
 *   Call on every pass of the main loop. Returns when the queue is empty.
 */
void Commands_Poll(void);

#endif /* COMMANDS_H */
