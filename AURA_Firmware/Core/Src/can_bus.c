/* =============================================================================
 * can_bus.c  -  CAN receive queue, send, and bus watchdog (see can_bus.h)
 * =============================================================================
 * Reading guide, top to bottom:
 *   1. Settings and state      the receive queue, the send watchdog, the error monitor
 *   2. Start-up                CanBus_Init
 *   3. Receive                 the interrupt fills the queue, CanBus_ReadFrame empties it
 *   4. Send                    CanBus_Send
 *   5. Housekeeping            cancel stuck frames, print CAN errors (CanBus_Poll)
 *
 * Settings used from configuration.c: can_ack_timeout_ms, can_send_wait_ms, print_can_errors.
 *
 * The receive interrupt ONLY copies the frame into the queue. All slow work
 * (I2C, printf) happens later in the main loop.
 *
 * This file was first generated using AI then reviewed & commented by the developer.
 * ========================================================================== */

//Include files
#include "can_bus.h"
#include "configuration.h"
#include "status_led.h"
#include <stdio.h>

/* =============================================================================
 * 1. Settings and state
 * ========================================================================== */
#define RX_QUEUE_SLOTS          16u    /* frames the queue can hold (one slot is always left empty,
                                          so 15 frames can wait at once) */
#define TX_MAILBOX_COUNT        3u     /* the STM32 CAN hardware has 3 transmit mailboxes */
/* The send timeouts and the "print errors" switch are settings: see configuration.c. */
#define ERROR_REPORT_PERIOD_MS  1000u  /* how often to look at the CAN error counters */

extern CAN_HandleTypeDef hcan;         /* created by CubeMX in main.c */

/* CanRxQueue: ring buffer of received frames.
 * The interrupt writes at write_index; the main loop reads at read_index.
 * Empty when the two are equal. Full when write_index is one behind read_index. */
typedef struct {
    CanFrame          frames[RX_QUEUE_SLOTS];
    volatile uint8_t  write_index;     /* next free slot; changed only by the interrupt   */
    volatile uint8_t  read_index;      /* oldest frame;   changed only by the main loop   */
} CanRxQueue;

/* CanTxMailboxWatch: watches one hardware transmit mailbox, so a frame stuck
 * in it (nobody acknowledging) can be cancelled after config.can_ack_timeout_ms. */
typedef struct {
    uint32_t mailbox_mask;             /* CAN_TX_MAILBOX0/1/2: which mailbox this watches */
    uint32_t queued_at_ms;             /* HAL_GetTick() when our frame went into it        */
    uint8_t  waiting_for_ack;          /* 1 = our frame is in it and not yet acknowledged  */
} CanTxMailboxWatch;

/* CanErrorMonitor: remembers the CAN error counters we printed last, so we
 * only print again when something changed. */
typedef struct {
    uint32_t last_check_ms;            /* HAL_GetTick() of the last look            */
    uint32_t last_error_snapshot;      /* all counters packed into one number       */
} CanErrorMonitor;

static CanRxQueue        rx_queue;
static CanTxMailboxWatch tx_mailbox_watch[TX_MAILBOX_COUNT] = {
    { CAN_TX_MAILBOX0, 0, 0 },
    { CAN_TX_MAILBOX1, 0, 0 },
    { CAN_TX_MAILBOX2, 0, 0 },
};
static CanErrorMonitor   error_monitor;

/* =============================================================================
 * 2. Start-up
 * ========================================================================== */

/* -----------------------------------------------------------------------------
 * CanBus_Init - see can_bus.h
 * The filter is in "ID + mask" mode with mask = 0, which means "do not check
 * any ID bit", so every frame is accepted. command_handler.c ignores IDs it does not use.
 * If any step fails, Error_Handler() stops the program (a CubeMX setup problem).
 * -------------------------------------------------------------------------- */
void CanBus_Init(void) {
    CAN_FilterTypeDef accept_all_filter = {0};
    accept_all_filter.FilterBank           = 0;
    accept_all_filter.FilterMode           = CAN_FILTERMODE_IDMASK;
    accept_all_filter.FilterScale          = CAN_FILTERSCALE_32BIT;
    accept_all_filter.FilterIdHigh         = 0;
    accept_all_filter.FilterIdLow          = 0;
    accept_all_filter.FilterMaskIdHigh     = 0;     /* mask 0 = accept every ID */
    accept_all_filter.FilterMaskIdLow      = 0;
    accept_all_filter.FilterFIFOAssignment = CAN_RX_FIFO0;
    accept_all_filter.FilterActivation     = ENABLE;

    if (HAL_CAN_ConfigFilter(&hcan, &accept_all_filter) != HAL_OK) Error_Handler();
    if (HAL_CAN_Start(&hcan) != HAL_OK) Error_Handler();
    if (HAL_CAN_ActivateNotification(&hcan, CAN_IT_RX_FIFO0_MSG_PENDING) != HAL_OK) Error_Handler();
}

/* =============================================================================
 * 3. Receive
 * ========================================================================== */

/* -----------------------------------------------------------------------------
 * HAL_CAN_RxFifo0MsgPendingCallback - runs in the CAN receive INTERRUPT.
 *   The HAL calls this (the name is fixed by the HAL) whenever the hardware
 *   has received a frame. We copy every waiting frame into rx_queue.
 *   If the queue is full, the frame is dropped (better than blocking here).
 *   Keep this short: no printf, no I2C, no waiting.
 * -------------------------------------------------------------------------- */
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *can_handle) {
    CAN_RxHeaderTypeDef rx_header;
    uint8_t             rx_data[8];

    while (HAL_CAN_GetRxFifoFillLevel(can_handle, CAN_RX_FIFO0) > 0u) {
        if (HAL_CAN_GetRxMessage(can_handle, CAN_RX_FIFO0, &rx_header, rx_data) != HAL_OK) break;

        uint8_t next_write_index = (uint8_t)((rx_queue.write_index + 1u) % RX_QUEUE_SLOTS);
        if (next_write_index == rx_queue.read_index) continue;      /* queue full: drop this frame */

        CanFrame *slot = &rx_queue.frames[rx_queue.write_index];
        slot->id  = (rx_header.IDE == CAN_ID_STD) ? rx_header.StdId : rx_header.ExtId;
        slot->dlc = (uint8_t)rx_header.DLC;
        for (uint8_t byte = 0; byte < 8u; byte++) slot->data[byte] = rx_data[byte];

        rx_queue.write_index = next_write_index;   /* publish the frame LAST, once it is complete */
    }
}

/* -----------------------------------------------------------------------------
 * CanBus_ReadFrame - see can_bus.h
 * -------------------------------------------------------------------------- */
uint8_t CanBus_ReadFrame(CanFrame *frame_out) {
    if (rx_queue.read_index == rx_queue.write_index) return 0;     /* queue empty */

    *frame_out = rx_queue.frames[rx_queue.read_index];
    rx_queue.read_index = (uint8_t)((rx_queue.read_index + 1u) % RX_QUEUE_SLOTS);
    StatusLed_Blink(STATUS_LED_RX);                                  /* LED1: a frame was received */
    return 1;
}

/* =============================================================================
 * 4. Send
 * ========================================================================== */

/* -----------------------------------------------------------------------------
 * CanBus_Send - see can_bus.h
 * Steps: build the header, wait (max 10 ms) for a free mailbox, hand the frame
 * to the hardware, then note which mailbox it went into so CanBus_Poll can
 * cancel it if nobody acknowledges it.
 * -------------------------------------------------------------------------- */
HAL_StatusTypeDef CanBus_Send(uint32_t id, const uint8_t *data, uint8_t length) {
    CAN_TxHeaderTypeDef tx_header = {0};
    uint32_t            mailbox_used = 0;
    uint8_t             tx_data[8] = {0};

    if (length > 8u) return HAL_ERROR;
    for (uint8_t byte = 0; byte < length; byte++) tx_data[byte] = data[byte];

    tx_header.StdId              = id;
    tx_header.IDE                = CAN_ID_STD;       /* standard 11-bit ID */
    tx_header.RTR                = CAN_RTR_DATA;     /* a normal data frame */
    tx_header.DLC                = length;
    tx_header.TransmitGlobalTime = DISABLE;

    uint32_t wait_started_ms = HAL_GetTick();
    while (HAL_CAN_GetTxMailboxesFreeLevel(&hcan) == 0u) {
        if ((HAL_GetTick() - wait_started_ms) > config.can_send_wait_ms) return HAL_TIMEOUT;
    }

    HAL_StatusTypeDef send_result = HAL_CAN_AddTxMessage(&hcan, &tx_header, tx_data, &mailbox_used);
    if (send_result == HAL_OK) {
        for (uint8_t i = 0; i < TX_MAILBOX_COUNT; i++) {           /* start the watchdog for that mailbox */
            if (tx_mailbox_watch[i].mailbox_mask == mailbox_used) {
                tx_mailbox_watch[i].queued_at_ms    = HAL_GetTick();
                tx_mailbox_watch[i].waiting_for_ack = 1;
            }
        }
        StatusLed_Blink(STATUS_LED_TX);                              /* LED3: a frame was sent */
    }
    return send_result;
}

/* =============================================================================
 * 5. Housekeeping
 * ========================================================================== */
/* -----------------------------------------------------------------------------
 * last_error_code_text - checking what the last error was & returning a string description.
 *   last_error_code: 0 to 7, from bits 4 to 6 of the CAN ESR register.
 * -------------------------------------------------------------------------- */
static const char *last_error_code_text(uint32_t last_error_code) {
    switch (last_error_code) {
    case 1:  return "stuff error";
    case 2:  return "form error";
    case 3:  return "ACK error (nobody acknowledged: partner not in Normal mode, wrong baud, or not connected)";
    case 4:  return "bit recessive error";
    case 5:  return "bit dominant error";
    case 6:  return "CRC error";
    default: return "none";
    }
}

/* -----------------------------------------------------------------------------
 * print_errors_if_changed - once a second, print the CAN error counters
 * if they are different from the last time we printed them.
 *   The counters come from the CAN ESR (error status) register:
 *     TEC  transmit error counter (bits 16..23) - grows when our frames fail
 *     REC  receive error counter  (bits 24..31) - grows when received frames are bad
 *     BOFF bus-off flag           (bit 2)       - 1 = we were too faulty and left the bus
 *     LEC  last error code        (bits 4..6)   - what kind of error happened last
 * -------------------------------------------------------------------------- */
static void print_errors_if_changed(uint32_t now_ms) {
    if ((now_ms - error_monitor.last_check_ms) < ERROR_REPORT_PERIOD_MS) return;
    error_monitor.last_check_ms = now_ms;

    uint32_t error_status_reg = hcan.Instance->ESR;
    uint32_t tx_error_count   = (error_status_reg >> 16) & 0xFFu;
    uint32_t rx_error_count   = (error_status_reg >> 24) & 0xFFu;
    uint32_t is_bus_off       = (error_status_reg >> 2) & 1u;
    uint32_t last_error_code  = (error_status_reg >> 4) & 7u;

    uint32_t error_snapshot = (tx_error_count << 16) | (rx_error_count << 8) | (is_bus_off << 7) | last_error_code;
    if (error_snapshot == error_monitor.last_error_snapshot) return;   /* nothing new */
    error_monitor.last_error_snapshot = error_snapshot;

    printf("CAN: TEC=%lu REC=%lu %s last error: %s\r\n",
           (unsigned long)tx_error_count, (unsigned long)rx_error_count,
           is_bus_off ? "BUS-OFF" : "", last_error_code_text(last_error_code));
}

/* -----------------------------------------------------------------------------
 * cancel_unacknowledged_frames - free any mailbox whose frame nobody
 * acknowledged within config.can_ack_timeout_ms.
 *   Why: the CAN hardware automatically resends a frame until some node
 *   acknowledges it. With no listener that is forever, and the bus is jammed.
 * -------------------------------------------------------------------------- */
static void cancel_unacknowledged_frames(uint32_t now_ms) {
    for (uint8_t i = 0; i < TX_MAILBOX_COUNT; i++) {
        CanTxMailboxWatch *watch = &tx_mailbox_watch[i];
        if (!watch->waiting_for_ack) continue;

        if (!HAL_CAN_IsTxMessagePending(&hcan, watch->mailbox_mask)) {
            watch->waiting_for_ack = 0;                              /* sent and acknowledged */
        } else if ((now_ms - watch->queued_at_ms) >= config.can_ack_timeout_ms) {
            HAL_CAN_AbortTxRequest(&hcan, watch->mailbox_mask);     /* give up on it */
            watch->waiting_for_ack = 0;
            if (config.print_can_errors) {
                printf("CAN: reply cancelled, no ACK within %u ms\r\n", (unsigned)config.can_ack_timeout_ms);
            }
        }
    }
}

/* -----------------------------------------------------------------------------
 * CanBus_Poll - see can_bus.h
 * -------------------------------------------------------------------------- */
void CanBus_Poll(void) {
    uint32_t now_ms = HAL_GetTick();

    cancel_unacknowledged_frames(now_ms);
    if (config.print_can_errors) print_errors_if_changed(now_ms);
}
