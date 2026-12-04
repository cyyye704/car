/* Decoupled interrupt vector table for CAR_BSP.
 * Only active vectors (UART1 TX/RX DMA + Timer0 5 ms tick) are defined here
 * so Keil L251 REMOVEUNUSED can strip unused camera/UART2-8/timer drivers.
 */
#include "zf_common_headfile.h"
#include "bsp_uart_dma.h"

void DMA_UART1_TX_IRQHandler(void) interrupt DMA_UR1T_VECTOR
{
    bsp_uart_dma_tx_isr();
}

void DMA_UART1_IRQHandler(void) interrupt DMA_UR1R_VECTOR
{
    bsp_uart_dma_rx_isr();
}

void TM0_IRQHandler(void) interrupt TMR0_VECTOR
{
    TIM0_CLEAR_FLAG;
    if (tim_irq_handlers[TIM_0] != NULL)
    {
        tim_irq_handlers[TIM_0]();
    }
}
