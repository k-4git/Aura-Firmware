/* can_comm.c - CAN receive queue, transmit and bus watchdog (see can_comm.h)
 *
 * The receive interrupt ONLY copies the frame into a queue.
 * All the real work (I2C, printf) happens later in the main loop.
 */
#include "can_comm.h"
#include "status_led.h"
#include <stdio.h>

#define CAN_DIAG_LOG     1        /* 1 = print CAN error counters on the VCP */
#define RX_QUEUE_LEN     16u
#define TX_MAILBOXES     3u       /* the bxCAN hardware has 3 transmit mailboxes */
#define TX_WAIT_MS       10u      /* max wait for a free mailbox in CanComm_Send */
#define TX_TIMEOUT_MS    50u      /* un-acknowledged frames are cancelled after this */
#define DIAG_PERIOD_MS   1000u

extern CAN_HandleTypeDef hcan;    /* created by CubeMX in main.c */

/* ---- State, grouped by job ---- */

/* CanRxQueue: ring buffer filled by the interrupt (head), emptied by the main loop (tail). */
typedef struct {
    CanFrame           msg[RX_QUEUE_LEN];
    volatile uint8_t head;        /* written by the interrupt */
    volatile uint8_t tail;        /* written by the main loop */
} CanRxQueue;

/* CanTxMailboxWatch: one per hardware transmit mailbox, so we can time out stuck frames. */
typedef struct {
    uint32_t mailbox;             /* CAN_TX_MAILBOXn bit mask */
    uint32_t started_ms;          /* when the frame was queued */
    uint8_t  active;              /* 1 = we are waiting for it to be sent */
} CanTxMailboxWatch;

/* CanErrorMonitor: remembers the last error counters so we only print when they change. */
typedef struct {
    uint32_t last_check_ms;
    uint32_t last_key;
} CanErrorMonitor;

static CanRxQueue         rx_queue;
static CanTxMailboxWatch  tx_watch[TX_MAILBOXES] = {
    { CAN_TX_MAILBOX0, 0, 0 },
    { CAN_TX_MAILBOX1, 0, 0 },
    { CAN_TX_MAILBOX2, 0, 0 },
};
static CanErrorMonitor    error_monitor;

/* ------------------------------------------------------------------ */
/* Start-up                                                           */
/* ------------------------------------------------------------------ */
void CanComm_Init(void)
{
    CAN_FilterTypeDef f = {0};
    f.FilterBank           = 0;
    f.FilterMode           = CAN_FILTERMODE_IDMASK;
    f.FilterScale          = CAN_FILTERSCALE_32BIT;
    f.FilterIdHigh         = 0;
    f.FilterIdLow          = 0;
    f.FilterMaskIdHigh     = 0;     /* mask 0 = accept every ID */
    f.FilterMaskIdLow      = 0;
    f.FilterFIFOAssignment = CAN_RX_FIFO0;
    f.FilterActivation     = ENABLE;

    if (HAL_CAN_ConfigFilter(&hcan, &f) != HAL_OK) Error_Handler();
    if (HAL_CAN_Start(&hcan) != HAL_OK) Error_Handler();
    if (HAL_CAN_ActivateNotification(&hcan, CAN_IT_RX_FIFO0_MSG_PENDING) != HAL_OK)
        Error_Handler();
}

/* ------------------------------------------------------------------ */
/* Receive                                                            */
/* ------------------------------------------------------------------ */

/* Called by the HAL from the CAN RX0 interrupt. */
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *h)
{
    CAN_RxHeaderTypeDef hdr;
    uint8_t d[8];

    while (HAL_CAN_GetRxFifoFillLevel(h, CAN_RX_FIFO0) > 0u) {
        if (HAL_CAN_GetRxMessage(h, CAN_RX_FIFO0, &hdr, d) != HAL_OK) break;

        uint8_t next = (uint8_t)((rx_queue.head + 1u) % RX_QUEUE_LEN);
        if (next == rx_queue.tail) continue;           /* queue full: drop the frame */

        CanFrame *slot = &rx_queue.msg[rx_queue.head];
        slot->id  = (hdr.IDE == CAN_ID_STD) ? hdr.StdId : hdr.ExtId;
        slot->dlc = (uint8_t)hdr.DLC;
        for (uint8_t i = 0; i < 8u; i++) slot->data[i] = d[i];
        rx_queue.head = next;
    }
}

uint8_t CanComm_Pop(CanFrame *out)
{
    if (rx_queue.tail == rx_queue.head) return 0;            /* queue empty */

    *out    = rx_queue.msg[rx_queue.tail];
    rx_queue.tail = (uint8_t)((rx_queue.tail + 1u) % RX_QUEUE_LEN);
    StatusLed_Event(STATUS_LED_RX);              /* LED1: a frame was received */
    return 1;
}

/* ------------------------------------------------------------------ */
/* Transmit                                                           */
/* ------------------------------------------------------------------ */
HAL_StatusTypeDef CanComm_Send(uint32_t id, const uint8_t *data, uint8_t len)
{
    CAN_TxHeaderTypeDef h = {0};
    uint32_t mailbox = 0;
    uint8_t  buf[8] = {0};

    if (len > 8u) return HAL_ERROR;
    for (uint8_t i = 0; i < len; i++) buf[i] = data[i];

    h.StdId              = id;
    h.IDE                = CAN_ID_STD;
    h.RTR                = CAN_RTR_DATA;
    h.DLC                = len;
    h.TransmitGlobalTime = DISABLE;

    /* wait a short time for a free transmit mailbox */
    uint32_t t0 = HAL_GetTick();
    while (HAL_CAN_GetTxMailboxesFreeLevel(&hcan) == 0u) {
        if ((HAL_GetTick() - t0) > TX_WAIT_MS) return HAL_TIMEOUT;
    }

    HAL_StatusTypeDef st = HAL_CAN_AddTxMessage(&hcan, &h, buf, &mailbox);
    if (st == HAL_OK) {
        for (uint8_t i = 0; i < TX_MAILBOXES; i++) {   /* remember it for the watchdog */
            if (tx_watch[i].mailbox == mailbox) {
                tx_watch[i].started_ms = HAL_GetTick();
                tx_watch[i].active     = 1;
            }
        }
        StatusLed_Event(STATUS_LED_TX);                /* LED3: a frame was sent */
    }
    return st;
}

/* ------------------------------------------------------------------ */
/* Bus watchdog and error report                                      */
/* ------------------------------------------------------------------ */
#if CAN_DIAG_LOG
static const char *last_error_text(uint32_t lec)
{
    switch (lec) {
    case 1:  return "stuff error";
    case 2:  return "form error";
    case 3:  return "ACK error (nobody acknowledged: partner not in Normal mode, wrong baud, or not connected)";
    case 4:  return "bit recessive error";
    case 5:  return "bit dominant error";
    case 6:  return "CRC error";
    default: return "none";
    }
}

/* Once a second: print the error counters if they changed. */
static void report_errors_if_changed(uint32_t now)
{
    if ((now - error_monitor.last_check_ms) < DIAG_PERIOD_MS) return;
    error_monitor.last_check_ms = now;

    uint32_t esr  = hcan.Instance->ESR;
    uint32_t tec  = (esr >> 16) & 0xFFu;    /* transmit error counter */
    uint32_t rec  = (esr >> 24) & 0xFFu;    /* receive error counter  */
    uint32_t boff = (esr >> 2) & 1u;        /* bus-off flag           */
    uint32_t lec  = (esr >> 4) & 7u;        /* last error code        */

    uint32_t key = (tec << 16) | (rec << 8) | (boff << 7) | lec;
    if (key == error_monitor.last_key) return;
    error_monitor.last_key = key;

    printf("CAN: TEC=%lu REC=%lu %s last error: %s\r\n",
           (unsigned long)tec, (unsigned long)rec,
           boff ? "BUS-OFF" : "", last_error_text(lec));
}
#endif

/* Cancel replies that nobody acknowledged: auto-retransmit would otherwise
 * repeat them forever and jam the bus. */
static void cancel_unacknowledged(uint32_t now)
{
    for (uint8_t i = 0; i < TX_MAILBOXES; i++) {
        CanTxMailboxWatch *s = &tx_watch[i];
        if (!s->active) continue;

        if (!HAL_CAN_IsTxMessagePending(&hcan, s->mailbox)) {
            s->active = 0;                                 /* sent and acknowledged */
        } else if ((now - s->started_ms) >= TX_TIMEOUT_MS) {
            HAL_CAN_AbortTxRequest(&hcan, s->mailbox);
            s->active = 0;
#if CAN_DIAG_LOG
            printf("CAN: reply cancelled, no ACK within %u ms\r\n", (unsigned)TX_TIMEOUT_MS);
#endif
        }
    }
}

void CanComm_Poll(void)
{
    uint32_t now = HAL_GetTick();

    cancel_unacknowledged(now);
#if CAN_DIAG_LOG
    report_errors_if_changed(now);
#endif
}
