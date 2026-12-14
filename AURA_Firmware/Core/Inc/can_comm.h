/* can_comm.h
 * CAN layer only: receive frames into a queue, send frames out, and keep
 * the bus healthy. It knows nothing about PWM pins or I2C.
 */
#ifndef CAN_COMM_H
#define CAN_COMM_H

#include "main.h"
#include <stdint.h>

/* CanFrame: one CAN frame, standard 11-bit ID. */
typedef struct {
    uint32_t id;
    uint8_t  dlc;
    uint8_t  data[8];
} CanFrame;

/* Accept-all filter, start CAN, enable the receive interrupt. */
void CanComm_Init(void);

/* Take the oldest received frame out of the queue. Returns 1 if one was
 * returned, 0 if the queue is empty. Call from the main loop only. */
uint8_t CanComm_Pop(CanFrame *out);

/* Send one standard-ID data frame (len 0..8). */
HAL_StatusTypeDef CanComm_Send(uint32_t id, const uint8_t *data, uint8_t len);

/* Call every pass of the main loop (never blocks):
 *  - cancels a reply that nobody acknowledged within 50 ms, so a missing or
 *    mis-configured partner cannot jam the bus with endless retransmissions
 *  - prints CAN error counters on the VCP when they change (CAN_DIAG_LOG) */
void CanComm_Poll(void);

#endif /* CAN_COMM_H */
