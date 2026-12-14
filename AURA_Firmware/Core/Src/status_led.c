/* status_led.c - non-blocking blink state machine (see status_led.h)
 * One StatusLedBlinker per PCB status LED: it remembers where that LED is in its blink.
 *
 * Each LED is IDLE -> ON (250 ms) -> OFF (250 ms) -> IDLE.
 * If another event arrives while a blink is running, it is remembered
 * ("pending") and one more blink follows. Constant traffic therefore
 * shows as steady blinking, and a burst of frames never gets lost or stuck.
 */
#include "status_led.h"

typedef enum { PH_IDLE = 0, PH_ON, PH_OFF } BlinkPhase;

typedef struct {
    GPIO_TypeDef *port;
    uint16_t      pin;
    BlinkPhase    phase;
    uint32_t      t0;        /* tick when the current phase began */
    uint8_t       pending;   /* one more blink wanted             */
} StatusLedBlinker;

static StatusLedBlinker blinkers[STATUS_LED_COUNT] = {
    [STATUS_LED_RX] = { LED1_GPIO_Port, LED1_Pin, PH_IDLE, 0, 0 },
    [STATUS_LED_TX] = { LED3_GPIO_Port, LED3_Pin, PH_IDLE, 0, 0 },
};

static void led_write(const StatusLedBlinker *l, uint8_t on)
{
    uint8_t high = STATUS_LED_ACTIVE_HIGH ? on : (uint8_t)!on;
    HAL_GPIO_WritePin(l->port, l->pin, high ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void start_blink(StatusLedBlinker *l)
{
    l->phase = PH_ON;
    l->t0    = HAL_GetTick();
    led_write(l, 1);
}

void StatusLed_Init(void)
{
    for (uint8_t i = 0; i < STATUS_LED_COUNT; i++) {
        blinkers[i].phase   = PH_IDLE;
        blinkers[i].pending = 0;
        led_write(&blinkers[i], 0);
    }
}

void StatusLed_Event(StatusLedId which)
{
    if (which >= STATUS_LED_COUNT) return;
    StatusLedBlinker *l = &blinkers[which];

    if (l->phase == PH_IDLE) start_blink(l);
    else                     l->pending = 1;
}

void StatusLed_Poll(void)
{
    uint32_t now = HAL_GetTick();

    for (uint8_t i = 0; i < STATUS_LED_COUNT; i++) {
        StatusLedBlinker *l = &blinkers[i];

        if (l->phase == PH_ON && (now - l->t0) >= STATUS_LED_ON_MS) {
            led_write(l, 0);
            l->phase = PH_OFF;
            l->t0    = now;
        } else if (l->phase == PH_OFF && (now - l->t0) >= STATUS_LED_OFF_MS) {
            if (l->pending) {
                l->pending = 0;
                start_blink(l);
            } else {
                l->phase = PH_IDLE;
            }
        }
    }
}
