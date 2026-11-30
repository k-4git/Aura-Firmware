/* retarget.c - makes printf() come out of USART1 (ST-LINK virtual COM port) */
#include "retarget.h"
#include "main.h"
#include <stdio.h>

extern UART_HandleTypeDef huart1;

int _write(int fd, char *ptr, int len)
{
    (void)fd;
    HAL_UART_Transmit(&huart1, (uint8_t *)ptr, (uint16_t)len, HAL_MAX_DELAY);
    return len;
}

void Retarget_Init(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);   /* unbuffered: text appears immediately */
}
