#ifndef BSP_HOST_MOCK_HEADFILE_H
#define BSP_HOST_MOCK_HEADFILE_H

#include <stdint.h>
#include <stddef.h>

typedef uint8_t  uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef int8_t   int8;
typedef int16_t  int16;
typedef int32_t  int32;
typedef volatile uint8_t vuint8;

#ifndef far
#define far
#endif
#ifndef xdata
#define xdata
#endif

#define zf_assert(cond) do { if (!(cond)) { mock_assert_failed(__FILE__, __LINE__); } } while (0)

typedef enum { GPI = 0, GPO = 1 } gpio_dir_enum;
typedef enum { GPIO_LOW = 0, GPIO_HIGH = 1 } gpio_level_enum;
typedef enum { GPI_PULL_UP = 0x01, GPO_PUSH_PULL = 0x10 } gpio_mode_enum;

typedef enum
{
    IO_P32 = 0x32,
    IO_P40 = 0x40,
    IO_P42 = 0x42,
    IO_P52 = 0x52,
    IO_P60 = 0x60,
    IO_P62 = 0x62,
    IO_P74 = 0x74,
    IO_P75 = 0x75,
    IO_P76 = 0x76,
    IO_P77 = 0x77
} gpio_pin_enum;

typedef enum
{
    PWMB_CH1_P74 = (1 << 13) | (0 << 11) | (0 << 10) | (3 << 8) | IO_P74,
    PWMB_CH2_P75 = (1 << 13) | (1 << 11) | (0 << 10) | (3 << 8) | IO_P75
} pwm_channel_enum;

typedef enum
{
    PWMA_ENCODER = 0,
    PWMB_ENCODER = 1,
    PWMC_ENCODER = 2
} encoder_index_enum;

typedef enum
{
    PWMA_ENCODER_CH1P_P60 = (0 << 13) | (0 << 11) | (0 << 10) | (2 << 8) | IO_P60,
    PWMA_ENCODER_CH2P_P62 = (0 << 13) | (1 << 11) | (0 << 10) | (2 << 8) | IO_P62,
    PWMC_ENCODER_CH1P_P40 = (2 << 13) | (0 << 11) | (0 << 10) | (2 << 8) | IO_P40,
    PWMC_ENCODER_CH2P_P42 = (2 << 13) | (1 << 11) | (0 << 10) | (2 << 8) | IO_P42
} encoder_channel_enum;

typedef enum { UART_1 = 0 } uart_index_enum;
#define UART1_TX_P37     0x0137
#define UART1_RX_P36     0x0136

#define SYSTEM_CLOCK_96M 96000000UL
#define TIM0_PIT         0
#define TIMER0_IRQn      1

extern uint32 system_clock;
extern uint8 mock_pwmx_cr1[6];
extern uint8 mock_pwmx_bkr[6];
extern uint8 mock_pwmx_eno[6];
extern uint8 mock_pwmx_smcr[6];
extern uint8 mock_pwmx_ps[6];
extern uint8 mock_pwmx_arrh[6];
extern uint8 mock_pwmx_arrl[6];
extern uint8 mock_pwmx_pscrh[6];
extern uint8 mock_pwmx_pscrl[6];
extern uint8 mock_pwmx_ccer[12];
extern uint8 mock_pwmx_ccmr[24];
extern uint8 mock_pwmx_ccrh[24];
extern uint8 mock_pwmx_ccrl[24];
extern vuint8 mock_pwmx_cntr[6][2];
extern uintptr_t PWMX_CNTR_ADDR[6];

extern uint8 SCON;
extern uint8 DMA_UR1_ITVH, DMA_UR1_ITVL;
extern uint8 DMA_UR1T_CFG, DMA_UR1T_CR, DMA_UR1T_STA, DMA_UR1T_AMT, DMA_UR1T_AMTH, DMA_UR1T_TXAH, DMA_UR1T_TXAL;
extern uint8 DMA_UR1R_CFG, DMA_UR1R_CR, DMA_UR1R_STA, DMA_UR1R_AMT, DMA_UR1R_AMTH, DMA_UR1R_RXAH, DMA_UR1R_RXAL;

#define PWMX_CR1(pin)    (mock_pwmx_cr1[((pin) >> 13) & 0x7])
#define PWMX_BKR(pin)    (mock_pwmx_bkr[((pin) >> 13) & 0x7])
#define PWMX_ENO(pin)    (mock_pwmx_eno[((pin) >> 13) & 0x7])
#define PWMX_SMCR(pin)   (mock_pwmx_smcr[((pin) >> 13) & 0x7])
#define PWMX_PS(pin)     (mock_pwmx_ps[((pin) >> 13) & 0x7])
#define PWMX_ARRH(pin)   (mock_pwmx_arrh[((pin) >> 13) & 0x7])
#define PWMX_ARRL(pin)   (mock_pwmx_arrl[((pin) >> 13) & 0x7])
#define PWMX_PSCRH(pin)  (mock_pwmx_pscrh[((pin) >> 13) & 0x7])
#define PWMX_PSCRL(pin)  (mock_pwmx_pscrl[((pin) >> 13) & 0x7])
#define PWMX_CCERX(pin)  (mock_pwmx_ccer[((((pin) >> 13) & 0x7) * 2) + ((((pin) >> 11) & 0x3) >> 1)])
#define PWMX_CCMRX(pin)  (mock_pwmx_ccmr[((((pin) >> 13) & 0x7) * 4) + (((pin) >> 11) & 0x3)])
#define PWMX_CCRXH(pin)  (mock_pwmx_ccrh[((((pin) >> 13) & 0x7) * 4) + (((pin) >> 11) & 0x3)])
#define PWMX_CCRXL(pin)  (mock_pwmx_ccrl[((((pin) >> 13) & 0x7) * 4) + (((pin) >> 11) & 0x3)])

void mock_assert_failed(const char *file, int line);
void clock_init(uint32 clock);
void interrupt_global_disable(void);
void interrupt_global_enable(void);
void interrupt_set_priority(int irq, uint8 prio);
void gpio_init(gpio_pin_enum pin, gpio_dir_enum dir, uint8 dat, gpio_mode_enum mode);
uint8 gpio_get_level(gpio_pin_enum pin);
void gpio_set_level(gpio_pin_enum pin, uint8 dat);
void uart_init(uart_index_enum uart_n, uint32 baud, uint16 tx_pin, uint16 rx_pin);
void pit_ms_init(int pit, uint16 ms, void (*callback)(void));

#endif
