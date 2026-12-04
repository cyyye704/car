#include <string.h>
#include "bsp_uart_dma.h"

#ifndef xdata
#define xdata
#endif

static uint8 xdata tx_ring[BSP_UART_TX_BUF_SIZE];
static uint8 xdata rx_ring[BSP_UART_RX_BUF_SIZE];
static uint8 xdata rx_dma_slot[1];

static volatile uint16 tx_head = 0;
static volatile uint16 tx_tail = 0;
static volatile uint16 tx_count = 0;
static volatile uint16 tx_active_len = 0;
static volatile uint8  tx_busy = 0;

static volatile uint8 rx_head = 0;
static volatile uint8 rx_tail = 0;
static volatile uint8 rx_count = 0;

static void start_rx_dma_single(void)
{
    uint16 addr = (uint16)(size_t)rx_dma_slot;

    DMA_UR1R_AMT  = 0x00U;
    DMA_UR1R_AMTH = 0x00U;
    DMA_UR1R_RXAH = (uint8)(addr >> 8);
    DMA_UR1R_RXAL = (uint8)(addr & 0xFFU);
    DMA_UR1R_CR   = 0xA1U;
}

static void start_next_tx_chunk(void)
{
    uint16 contig;
    uint16 len;
    uint16 addr;

    if (tx_count == 0)
    {
        DMA_UR1T_CR = 0x00U;
        tx_active_len = 0;
        tx_busy = 0;
        return;
    }

    contig = (uint16)(BSP_UART_TX_BUF_SIZE - tx_tail);
    len = (tx_count < contig) ? tx_count : contig;
    addr = (uint16)(size_t)(&tx_ring[tx_tail]);

    tx_active_len = len;
    tx_busy = 1;

    DMA_UR1T_STA  = 0x00U;
    DMA_UR1T_AMT  = (uint8)((len - 1U) & 0xFFU);
    DMA_UR1T_AMTH = (uint8)((len - 1U) >> 8);
    DMA_UR1T_TXAH = (uint8)(addr >> 8);
    DMA_UR1T_TXAL = (uint8)(addr & 0xFFU);
    DMA_UR1T_CR   = 0xC0U;
}

void bsp_uart_dma_init(uint32 baudrate)
{
    uint8 irq = bsp_irq_save();

    /* uart_init configures TIM_1 baud generator and enables library RX DMA;
     * stop both DMA channels and clear UART1 RI/TI before re-pointing buffers.
     */
    uart_init(BSP_UART_PORT, baudrate, BSP_UART_TX_PIN, BSP_UART_RX_PIN);
    DMA_UR1T_CR  = 0x00U;
    DMA_UR1R_CR  = 0x00U;
    DMA_UR1T_STA = 0x00U;
    DMA_UR1R_STA = 0x00U;
    SCON &= (uint8)(~0x03U);

    /* 2-bit inter-byte guard interval ensures clean stop-bit completion on bursts. */
    DMA_UR1_ITVH = 0x00U;
    DMA_UR1_ITVL = 0x02U;

    tx_head = 0;
    tx_tail = 0;
    tx_count = 0;
    tx_active_len = 0;
    tx_busy = 0;

    rx_head = 0;
    rx_tail = 0;
    rx_count = 0;

    DMA_UR1T_CFG = 0x84U;   /* Enable TX DMA IRQ, priority 1 */
    DMA_UR1R_CFG = 0x8AU;   /* Enable RX DMA IRQ, priority 2 */
    start_rx_dma_single();

    bsp_irq_restore(irq);
}

uint16 bsp_uart_dma_write(const uint8 *src, uint16 len)
{
    uint8 irq;
    uint16 space;
    uint16 to_copy;
    uint16 first;
    uint16 second;

    if (src == NULL || len == 0)
    {
        return 0;
    }

    irq = bsp_irq_save();

    space = (uint16)(BSP_UART_TX_BUF_SIZE - tx_count);
    to_copy = (len > space) ? space : len;

    if (to_copy > 0)
    {
        first = (uint16)(BSP_UART_TX_BUF_SIZE - tx_head);
        if (first > to_copy)
        {
            first = to_copy;
        }
        memcpy(&tx_ring[tx_head], src, first);
        second = (uint16)(to_copy - first);
        if (second > 0)
        {
            memcpy(&tx_ring[0], src + first, second);
        }

        tx_head = (uint16)((tx_head + to_copy) & BSP_UART_TX_MASK);
        tx_count = (uint16)(tx_count + to_copy);

        if (!tx_busy)
        {
            start_next_tx_chunk();
        }
    }

    bsp_irq_restore(irq);
    return to_copy;
}

uint16 bsp_uart_dma_write_string(const char *str)
{
    if (str == NULL)
    {
        return 0;
    }
    return bsp_uart_dma_write((const uint8 *)str, (uint16)strlen(str));
}

uint8 bsp_uart_dma_tx_busy(void)
{
    return tx_busy;
}

uint8 bsp_uart_dma_read_byte(uint8 *out_byte)
{
    uint8 irq;
    uint8 ok = 0;

    if (out_byte == NULL)
    {
        return 0;
    }

    irq = bsp_irq_save();
    if (rx_count > 0)
    {
        *out_byte = rx_ring[rx_tail];
        rx_tail = (uint8)((rx_tail + 1U) & BSP_UART_RX_MASK);
        --rx_count;
        ok = 1;
    }
    bsp_irq_restore(irq);
    return ok;
}

void bsp_uart_dma_tx_isr(void)
{
    if (DMA_UR1T_STA & 0x01U)
    {
        DMA_UR1T_STA &= (uint8)(~0x01U);

        tx_tail = (uint16)((tx_tail + tx_active_len) & BSP_UART_TX_MASK);
        tx_count = (tx_count >= tx_active_len) ? (uint16)(tx_count - tx_active_len) : 0U;
        tx_active_len = 0;

        start_next_tx_chunk();
    }
}

void bsp_uart_dma_rx_isr(void)
{
    uint8 sta = DMA_UR1R_STA;

    if (sta & 0x01U)
    {
        uint8 byte = rx_dma_slot[0];
        DMA_UR1R_STA &= (uint8)(~0x01U);

        if (rx_count < BSP_UART_RX_BUF_SIZE)
        {
            rx_ring[rx_head] = byte;
            rx_head = (uint8)((rx_head + 1U) & BSP_UART_RX_MASK);
            ++rx_count;
        }
        start_rx_dma_single();
    }

    if (sta & 0x02U)
    {
        DMA_UR1R_STA &= (uint8)(~0x02U);
        start_rx_dma_single();
    }
}
