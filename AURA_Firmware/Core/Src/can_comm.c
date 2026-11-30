/* can_comm.c - CAN receive queue and transmit (see can_comm.h)
 *
 * The receive interrupt ONLY copies the frame into a queue.
 * All the real work (I2C, printf) happens later in the main loop.
 */
#include "can_comm.h"
#include "status_led.h"

extern CAN_HandleTypeDef hcan;      /* created by CubeMX in main.c */

#define RX_QUEUE_LEN  16u

static CanMsg           rxQueue[RX_QUEUE_LEN];
static volatile uint8_t qHead = 0;  /* written by the interrupt  */
static volatile uint8_t qTail = 0;  /* written by the main loop  */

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

/* Called by the HAL from the CAN RX0 interrupt. */
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *h)
{
    CAN_RxHeaderTypeDef hdr;
    uint8_t d[8];

    while (HAL_CAN_GetRxFifoFillLevel(h, CAN_RX_FIFO0) > 0u) {
        if (HAL_CAN_GetRxMessage(h, CAN_RX_FIFO0, &hdr, d) != HAL_OK) break;

        uint8_t next = (uint8_t)((qHead + 1u) % RX_QUEUE_LEN);
        if (next == qTail) continue;            /* queue full: drop the frame */

        rxQueue[qHead].id  = (hdr.IDE == CAN_ID_STD) ? hdr.StdId : hdr.ExtId;
        rxQueue[qHead].dlc = (uint8_t)hdr.DLC;
        for (uint8_t i = 0; i < 8u; i++) rxQueue[qHead].data[i] = d[i];
        qHead = next;
    }
}

uint8_t CanComm_Pop(CanMsg *out)
{
    if (qTail == qHead) return 0;
    *out  = rxQueue[qTail];
    qTail = (uint8_t)((qTail + 1u) % RX_QUEUE_LEN);
    StatusLed_Event(STATUS_LED_RX);              /* LED1: a frame was received */
    return 1;
}

HAL_StatusTypeDef CanComm_Send(uint32_t id, const uint8_t *data, uint8_t len)
{
    CAN_TxHeaderTypeDef h = {0};
    uint32_t mailbox;
    uint8_t  buf[8] = {0};

    if (len > 8u) return HAL_ERROR;
    for (uint8_t i = 0; i < len; i++) buf[i] = data[i];

    h.StdId              = id;
    h.IDE                = CAN_ID_STD;
    h.RTR                = CAN_RTR_DATA;
    h.DLC                = len;
    h.TransmitGlobalTime = DISABLE;

    /* wait up to 10 ms for a free transmit mailbox */
    uint32_t t0 = HAL_GetTick();
    while (HAL_CAN_GetTxMailboxesFreeLevel(&hcan) == 0u) {
        if ((HAL_GetTick() - t0) > 10u) return HAL_TIMEOUT;
    }
    HAL_StatusTypeDef st = HAL_CAN_AddTxMessage(&hcan, &h, buf, &mailbox);
    if (st == HAL_OK) StatusLed_Event(STATUS_LED_TX);   /* LED3: a frame was sent */
    return st;
}
