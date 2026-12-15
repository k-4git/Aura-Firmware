/* =============================================================================
 * can_comm.h  -  the CAN layer: receive, send, keep the bus healthy
 * =============================================================================
 * This file only moves CAN frames in and out. It knows nothing about PWM pins
 * or I2C; commands.c decides what a frame means.
 *
 * How a received frame travels:
 *   CAN hardware -> interrupt copies it into a queue -> main loop calls
 *   CanComm_Pop() to take it out -> commands.c handles it.
 * The interrupt does nothing slow (no I2C, no printf), so it never misses frames.
 * ========================================================================== */
#ifndef CAN_COMM_H
#define CAN_COMM_H

#include "main.h"
#include <stdint.h>

/* CanFrame: one CAN frame with a standard 11-bit ID. */
typedef struct {
    uint32_t id;           /* CAN ID, e.g. 0x200                        */
    uint8_t  dlc;          /* number of data bytes actually used, 0..8  */
    uint8_t  data[8];      /* the data bytes; only data[0..dlc-1] matter */
} CanFrame;

/*
 * CanComm_Init - start the CAN peripheral.
 *   What it does: sets the receive filter to accept every ID, starts CAN, and
 *                 turns on the "frame received" interrupt.
 *   Call once at start-up, after MX_CAN_Init().
 */
void CanComm_Init(void);

/*
 * CanComm_Pop - take the oldest received frame out of the queue.
 *   frame_out:    where the frame is copied to.
 *   Returns:      1 if a frame was copied, 0 if the queue was empty.
 *   Side effect:  blinks LED1 (CAN RX) for every frame taken.
 *   Call from the main loop only, never from an interrupt.
 */
uint8_t CanComm_Pop(CanFrame *frame_out);

/*
 * CanComm_Send - send one frame with a standard 11-bit ID.
 *   id:           CAN ID, e.g. 0x400.
 *   data:         the data bytes to send.
 *   length:       number of data bytes, 0..8.
 *   Returns:      HAL_OK if the frame was handed to the CAN hardware,
 *                 HAL_TIMEOUT if all 3 transmit mailboxes stayed full for 10 ms,
 *                 HAL_ERROR if length is more than 8.
 *   Side effect:  blinks LED3 (CAN TX) for every frame sent.
 */
HAL_StatusTypeDef CanComm_Send(uint32_t id, const uint8_t *data, uint8_t length);

/*
 * CanComm_Poll - housekeeping. Call on every pass of the main loop. Never waits.
 *   What it does:
 *     - Cancels any frame we sent that nobody acknowledged within 50 ms.
 *       Without this the CAN hardware would resend it forever and jam the bus
 *       (this happens when no other node is listening, or it is at the wrong speed).
 *     - Once a second, prints the CAN error counters on COM4 if they changed.
 */
void CanComm_Poll(void);

#endif /* CAN_COMM_H */
