/* retarget.h - printf() over USART1 (ST-LINK virtual COM port) */
#ifndef RETARGET_H
#define RETARGET_H

/* Call once after MX_USART1_UART_Init(). Makes printf output unbuffered. */
void Retarget_Init(void);

#endif /* RETARGET_H */
