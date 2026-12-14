/* commands.h
 * Decides what each CAN message means, drives the two PCA9685 boards,
 * and sends the 0x400 / 0x404 status replies.
 */
#ifndef COMMANDS_H
#define COMMANDS_H

/* Set up both PCA9685 boards (I2C1 and I2C2), all PWM pins off, duty = default. */
void Commands_Init(void);

/* Call every pass of the main loop: handles every queued CAN frame. */
void Commands_Poll(void);

#endif /* COMMANDS_H */
