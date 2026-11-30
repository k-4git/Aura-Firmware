/* protocol.h
 * The ONE place where the CAN protocol numbers live.
 * Matches the "Protocol" tab of the spreadsheet, row for row.
 */
#ifndef PROTOCOL_H
#define PROTOCOL_H

/* ---- CAN IDs (standard 11-bit) ---- */
#define PROTO_ID_LED_STATE    0x200u   /* PC -> STM32, DLC 4 : 32 LED bits         */
#define PROTO_ID_DUTY         0x300u   /* PC -> STM32, DLC 1 : Duty Cycle byte     */
#define PROTO_ID_STATUS_OK    0x400u   /* STM32 -> PC, DLC 1 : command that worked */
#define PROTO_ID_STATUS_ERR   0x404u   /* STM32 -> PC, DLC 2 : command, error code */

/* ---- Expected data lengths (DLC) ---- */
#define PROTO_DLC_LED_STATE   4u
#define PROTO_DLC_DUTY        1u

/* ---- Command codes (used inside the status frames) ---- */
#define PROTO_CMD_LED_STATE   0x00u
#define PROTO_CMD_DUTY        0x01u

/* ---- Error codes (0x404, data[1]) ---- */
#define PROTO_ERR_NONE        0x00u    /* not sent, used internally for "OK" */
#define PROTO_ERR_BAD_FRAME   0x01u    /* wrong DLC for that ID              */
#define PROTO_ERR_I2C1        0x02u    /* I2C1 PCA9685 did not answer        */
#define PROTO_ERR_I2C2        0x03u    /* I2C2 PCA9685 did not answer        */
#define PROTO_ERR_BOTH        0x04u    /* neither PCA9685 answered           */

/* ---- Power-up Duty Cycle: 0x80 = 128 = about 50% ---- */
#define PROTO_DEFAULT_DUTY    0x80u

#endif /* PROTOCOL_H */
