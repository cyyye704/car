#ifndef BSP_UART_DMA_H
#define BSP_UART_DMA_H

#include "bsp_config.h"

/* Initialize UART1 + asymmetric DMA (does NOT alter global EA state). */
void bsp_uart_dma_init(uint32 baudrate);

/* Non-blocking large-packet TX (512 B XRAM ring + chained DMA bursts). */
uint16 bsp_uart_dma_write(const uint8 *src, uint16 len);
uint16 bsp_uart_dma_write_string(const char *str);
uint8  bsp_uart_dma_tx_busy(void);

/* Small-packet RX byte pop (64 B XRAM ring fed by 1-byte RX DMA ISR). */
uint8 bsp_uart_dma_read_byte(uint8 *out_byte);

/* DMA interrupt handlers invoked from app/isr.c. */
void bsp_uart_dma_tx_isr(void);
void bsp_uart_dma_rx_isr(void);

#endif
