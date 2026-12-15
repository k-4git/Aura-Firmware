/* =============================================================================
 * status_led.h  -  the two activity LEDs on the PCB
 * =============================================================================
 *   LED1 blinks once for every CAN frame received.
 *   LED3 blinks once for every CAN frame sent.
 * One blink = 250 ms lit, then 250 ms dark.
 *
 * Nothing here ever waits (no HAL_Delay). StatusLed_Poll() just looks at the
 * clock on each pass of the main loop and switches the LED when time is up.
 * ========================================================================== */
#ifndef STATUS_LED_H
#define STATUS_LED_H

#include "main.h"
#include <stdint.h>

#define STATUS_LED_ON_MS   250u    /* how long the LED stays lit for one blink      */
#define STATUS_LED_OFF_MS  250u    /* dark gap after each blink, so blinks are visible */

/* 1 = the LED lights when its pin is HIGH.
 * 0 = the LED lights when its pin is LOW.
 * If the LEDs are lit while idle and blink "off", change this to 0. */
#ifndef STATUS_LED_ACTIVE_HIGH
#define STATUS_LED_ACTIVE_HIGH  1
#endif

/* StatusLedId: which status LED. */
typedef enum {
    STATUS_LED_RX = 0,   /* LED1: CAN frame received */
    STATUS_LED_TX = 1,   /* LED3: CAN frame sent     */
    STATUS_LED_COUNT     /* number of LEDs (not an LED itself) */
} StatusLedId;

/*
 * StatusLed_Init - turn both LEDs off and forget any blink in progress.
 *   Call once at start-up, after MX_GPIO_Init().
 */
void StatusLed_Init(void);

/*
 * StatusLed_Event - ask for one blink.
 *   which_led:  STATUS_LED_RX (LED1) or STATUS_LED_TX (LED3).
 *   If the LED is idle it lights immediately. If it is already blinking,
 *   ONE more blink is remembered and follows the current one.
 */
void StatusLed_Event(StatusLedId which_led);

/*
 * StatusLed_Poll - move each LED on to its next step when its time is up.
 *   Call on every pass of the main loop. Never waits.
 */
void StatusLed_Poll(void);

#endif /* STATUS_LED_H */
