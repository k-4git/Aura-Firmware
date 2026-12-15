/* =============================================================================
 * debug_print.c  -  makes printf() print on COM4 (USART1, ST-LINK virtual COM port)
 * =============================================================================
 * printf() formats the text, then calls _write() to output it. The C library's
 * own _write() does nothing on a microcontroller, so we provide one that sends
 * the text out of USART1.
 * ========================================================================== */
#include "debug_print.h"
#include "main.h"
#include <stdio.h>

extern UART_HandleTypeDef huart1;    /* created by CubeMX in main.c */

/* -----------------------------------------------------------------------------
 * _write - called by printf() with the finished text.
 *   file_descriptor: 1 = stdout, 2 = stderr (both go to USART1 here).
 *   text, length:    the characters to send.
 *   Returns:         how many characters were sent (all of them).
 *   Waits until the UART has sent every character.
 * -------------------------------------------------------------------------- */
int _write(int file_descriptor, char *text, int length)
{
    (void)file_descriptor;
    HAL_UART_Transmit(&huart1, (uint8_t *)text, (uint16_t)length, HAL_MAX_DELAY);
    return length;
}

/* -----------------------------------------------------------------------------
 * DebugPrint_Init - see debug_print.h
 * -------------------------------------------------------------------------- */
void DebugPrint_Init(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);   /* no buffering: text appears immediately */
}
