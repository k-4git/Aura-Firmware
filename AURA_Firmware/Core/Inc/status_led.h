/* =============================================================================
 * status_led.h  -  the two activity LEDs on the PCB
 * =============================================================================
 *   LED1 blinks once for every CAN frame received.
 *   LED3 blinks once for every CAN frame sent.
 * One blink = config.status_led_on_ms lit (250 ms), then config.status_led_off_ms dark (250 ms).
 *
 * Nothing here ever waits (no HAL_Delay). StatusLed_Poll() just looks at the
 * clock on each pass of the main loop and switches the LED when time is up.
 * ========================================================================== */
#ifndef STATUS_LED_H
#define STATUS_LED_H

#include "main.h"
#include <stdint.h>

/* Blink times and LED polarity are settings: see section 4 of configuration.c. */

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
 * StatusLed_Blink - ask for one blink.
 *   which_led:  STATUS_LED_RX (LED1) or STATUS_LED_TX (LED3).
 *   If the LED is idle it lights immediately. If it is already blinking,
 *   ONE more blink is remembered and follows the current one.
 */
void StatusLed_Blink(StatusLedId which_led);

/*
 * StatusLed_Poll - move each LED on to its next step when its time is up.
 *   Call on every pass of the main loop. Never waits.
 */
void StatusLed_Poll(void);

#endif /* STATUS_LED_H */
