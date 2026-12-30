/* =============================================================================
 * status_led.c  -  non-blocking blink of LED1 (CAN RX) and LED3 (CAN TX)
 * =============================================================================
 * Each LED is a tiny state machine with three phases:
 *
 *     IDLE --blink--> LIT (250 ms) --> DARK GAP (250 ms) --> IDLE
 *                                          |
 *                                          +--> LIT again, if another event
 *                                               arrived during the blink
 *
 * Events that arrive during a blink are not counted one by one: we only
 * remember "one more blink wanted". So busy traffic shows as steady blinking,
 * and a burst of frames can never build up a long queue of blinks.
 *
 * This file was first generated using AI then reviewed & commented by the developer.
 * ========================================================================== */
#include "status_led.h"
#include "configuration.h"

/* BlinkPhase: where one LED is in its blink. */
typedef enum {
    BLINK_IDLE = 0,    /* dark, nothing to do                        */
    BLINK_LIT,         /* lit, waiting config.status_led_on_ms              */
    BLINK_DARK_GAP     /* dark, waiting config.status_led_off_ms before the next blink can start */
} BlinkPhase;

/* StatusLedBlinker: one status LED and where it is in its blink. */
typedef struct {
    GPIO_TypeDef *gpio_port;             /* e.g. LED1_GPIO_Port (made by CubeMX)  */
    uint16_t      gpio_pin;              /* e.g. LED1_Pin (made by CubeMX)        */
    BlinkPhase    phase;                 /* where the LED is in its blink         */
    uint32_t      phase_started_ms;      /* HAL_GetTick() when this phase began   */
    uint8_t       another_blink_wanted;  /* 1 = an event arrived during this blink */
} StatusLedBlinker;

/* One blinker per LED. LED1_... and LED3_... come from the pin labels in CubeMX. */
static StatusLedBlinker blinkers[STATUS_LED_COUNT] = {
    [STATUS_LED_RX] = { LED1_GPIO_Port, LED1_Pin, BLINK_IDLE, 0, 0 },
    [STATUS_LED_TX] = { LED3_GPIO_Port, LED3_Pin, BLINK_IDLE, 0, 0 },
};

/* -----------------------------------------------------------------------------
 * set_led - light or darken one LED.
 *   lit: 1 = light it, 0 = darken it.
 *   Handles config.status_leds_active_high (configuration.c), so the rest of the file never has to.
 * -------------------------------------------------------------------------- */
static void set_led(const StatusLedBlinker *blinker, uint8_t lit) {
    uint8_t pin_high = config.status_leds_active_high ? lit : (uint8_t)!lit;
    HAL_GPIO_WritePin(blinker->gpio_port, blinker->gpio_pin, pin_high ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/* -----------------------------------------------------------------------------
 * start_blink - light the LED now and start timing the LIT phase.
 * -------------------------------------------------------------------------- */
static void start_blink(StatusLedBlinker *blinker) {
    blinker->phase            = BLINK_LIT;
    blinker->phase_started_ms = HAL_GetTick();
    set_led(blinker, 1);
}

/* -----------------------------------------------------------------------------
 * StatusLed_Init - see status_led.h
 * -------------------------------------------------------------------------- */
void StatusLed_Init(void) {
    for (uint8_t led = 0; led < STATUS_LED_COUNT; led++) {
        blinkers[led].phase                = BLINK_IDLE;
        blinkers[led].another_blink_wanted = 0;
        set_led(&blinkers[led], 0);
    }
}

/* -----------------------------------------------------------------------------
 * StatusLed_Blink - see status_led.h
 * -------------------------------------------------------------------------- */
void StatusLed_Blink(StatusLedId which_led) {
    if (which_led >= STATUS_LED_COUNT) return;
    StatusLedBlinker *blinker = &blinkers[which_led];

    if (blinker->phase == BLINK_IDLE) start_blink(blinker);       /* free: blink now   */
    else                              blinker->another_blink_wanted = 1;   /* busy: blink after */
}

/* -----------------------------------------------------------------------------
 * StatusLed_Poll - see status_led.h
 * "now_ms - phase_started_ms" still works when the 32-bit tick counter wraps
 * back to 0 after 49 days, because unsigned subtraction wraps too.
 * -------------------------------------------------------------------------- */
void StatusLed_Poll(void) {
    uint32_t now_ms = HAL_GetTick();

    //Looping through each LED (blinker), based on its phase the time passed is checked against the configured time. They are then turned off or on accordingly.
    for (uint8_t led = 0; led < STATUS_LED_COUNT; led++) {
        StatusLedBlinker *blinker = &blinkers[led];
        uint32_t time_in_phase_ms = now_ms - blinker->phase_started_ms;

        if (blinker->phase == BLINK_LIT && time_in_phase_ms >= config.status_led_on_ms) {
            set_led(blinker, 0);                         /* lit time is up: go dark */
            blinker->phase            = BLINK_DARK_GAP;
            blinker->phase_started_ms = now_ms;
        } else if (blinker->phase == BLINK_DARK_GAP && time_in_phase_ms >= config.status_led_off_ms) {
            if (blinker->another_blink_wanted) {         /* gap is up: blink again or stop */
                blinker->another_blink_wanted = 0;
                start_blink(blinker);
            } else {
                blinker->phase = BLINK_IDLE;
            }
        }
    }
}
