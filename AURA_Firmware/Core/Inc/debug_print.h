/* =============================================================================
 * debug_print.h  -  makes printf() print on COM4 (USART1, ST-LINK virtual COM port)
 * ========================================================================== */
#ifndef DEBUG_PRINT_H
#define DEBUG_PRINT_H

/*
 * DebugPrint_Init - make printf output appear straight away.
 *   What it does: turns off stdout buffering, so each printf is sent at once
 *                 instead of waiting for a newline or a full buffer.
 *   Call once at start-up, after MX_USART1_UART_Init().
 */
void DebugPrint_Init(void);

#endif /* DEBUG_PRINT_H */
