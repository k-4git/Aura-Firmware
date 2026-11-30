/* status_led.h
 * Non-blocking activity LEDs:
 *   LED1 blinks once for every CAN frame received
 *   LED3 blinks once for every CAN frame sent
 * One blink = 250 ms on, then 250 ms off. Nothing here ever waits:
 * StatusLed_Poll() just looks at the clock each pass of the main loop.
 */
#ifndef STATUS_LED_H
#define STATUS_LED_H

#include "main.h"
#include <stdint.h>

#define STATUS_LED_ON_MS   250u
#define STATUS_LED_OFF_MS  250u

/* 1 = the LED lights when the pin is HIGH, 0 = it lights when the pin is LOW.
 * If your LEDs are lit at power-up and blink "off", flip this value. */
#ifndef STATUS_LED_ACTIVE_HIGH
#define STATUS_LED_ACTIVE_HIGH  1
#endif

typedef enum {
    STATUS_LED_RX = 0,   /* LED1 */
    STATUS_LED_TX = 1,   /* LED3 */
    STATUS_LED_COUNT
} StatusLedId;

void StatusLed_Init(void);                 /* both LEDs off              */
void StatusLed_Event(StatusLedId which);   /* request one blink          */
void StatusLed_Poll(void);                 /* call every main-loop pass  */

#endif /* STATUS_LED_H */
