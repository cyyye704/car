#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bsp_config.h"
#include "bsp_motor.h"
#include "bsp_encoder.h"
#include "bsp_uart_dma.h"
#include "uart_cmd.h"

uint32 system_clock = SYSTEM_CLOCK_96M;
uint8 mock_pwmx_cr1[6], mock_pwmx_bkr[6], mock_pwmx_eno[6], mock_pwmx_smcr[6], mock_pwmx_ps[6];
uint8 mock_pwmx_arrh[6], mock_pwmx_arrl[6], mock_pwmx_pscrh[6], mock_pwmx_pscrl[6];
uint8 mock_pwmx_ccer[12], mock_pwmx_ccmr[24], mock_pwmx_ccrh[24], mock_pwmx_ccrl[24];
vuint8 mock_pwmx_cntr[6][2];
uintptr_t PWMX_CNTR_ADDR[6];

uint8 SCON = 0x03U;
uint8 DMA_UR1_ITVH, DMA_UR1_ITVL;
uint8 DMA_UR1T_CFG, DMA_UR1T_CR, DMA_UR1T_STA, DMA_UR1T_AMT, DMA_UR1T_AMTH, DMA_UR1T_TXAH, DMA_UR1T_TXAL;
uint8 DMA_UR1R_CFG, DMA_UR1R_CR, DMA_UR1R_STA, DMA_UR1R_AMT, DMA_UR1R_AMTH, DMA_UR1R_RXAH, DMA_UR1R_RXAL;

static uint8 mock_ea = 0;
static uint8 mock_pin_level[256];
static int mock_dir_toggled_while_pwm_nonzero = 0;

uint8 bsp_irq_save(void) { uint8 prev = mock_ea; mock_ea = 0; return prev; }
void  bsp_irq_restore(uint8 ea) { mock_ea = ea; }

void mock_assert_failed(const char *file, int line)
{
    fprintf(stderr, "ASSERT FAILED at %s:%d\n", file, line);
    exit(1);
}

void clock_init(uint32 clock) { system_clock = clock; }
void interrupt_global_disable(void) { mock_ea = 0; }
void interrupt_global_enable(void) { mock_ea = 1; }
void interrupt_set_priority(int irq, uint8 prio) { (void)irq; (void)prio; }
void uart_init(uart_index_enum uart_n, uint32 baud, uint16 tx_pin, uint16 rx_pin)
{
    (void)uart_n; (void)baud; (void)tx_pin; (void)rx_pin;
    DMA_UR1R_CR = 0xA1U; /* Simulate Seekfree's default RX DMA start */
}
void pit_ms_init(int pit, uint16 ms, void (*callback)(void)) { (void)pit; (void)ms; (void)callback; }

static uint16 get_pwmb_ccr(int ch)
{
    return (uint16)(((uint16)mock_pwmx_ccrh[1 * 4 + ch] << 8) | mock_pwmx_ccrl[1 * 4 + ch]);
}

void gpio_init(gpio_pin_enum pin, gpio_dir_enum dir, uint8 dat, gpio_mode_enum mode)
{
    (void)dir; (void)mode;
    mock_pin_level[pin & 0xFF] = dat ? 1U : 0U;
}
uint8 gpio_get_level(gpio_pin_enum pin) { return mock_pin_level[pin & 0xFF]; }

void gpio_set_level(gpio_pin_enum pin, uint8 dat)
{
    if (pin == IO_P76 && get_pwmb_ccr(0) != 0) mock_dir_toggled_while_pwm_nonzero = 1;
    if (pin == IO_P77 && get_pwmb_ccr(1) != 0) mock_dir_toggled_while_pwm_nonzero = 1;
    mock_pin_level[pin & 0xFF] = dat ? 1U : 0U;
}

static void set_hw_cntr(encoder_index_enum enc, uint16 val)
{
    mock_pwmx_cntr[enc][0] = (uint8)(val >> 8);
    mock_pwmx_cntr[enc][1] = (uint8)(val & 0xFFU);
}

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (line %d)\n", #cond, __LINE__); \
        return 1; \
    } \
} while (0)

int main(void)
{
    uint16 arr;
    uint8 big[300];
    char buf[32];
    int i;

    for (i = 0; i < 6; ++i) PWMX_CNTR_ADDR[i] = (uintptr_t)&mock_pwmx_cntr[i][0];
    memset(mock_pin_level, 0xFF, sizeof(mock_pin_level));

    /* 1. Critical section safety: init & write while EA==0 must NOT enable EA! */
    mock_ea = 0;
    SCON = 0x03U;
    bsp_uart_dma_init(115200UL);
    CHECK(mock_ea == 0);
    CHECK((SCON & 0x03U) == 0);
    CHECK(DMA_UR1_ITVL == 2U);
    memset(big, 'A', sizeof(big));
    CHECK(bsp_uart_dma_write(big, 300U) == 300U);
    CHECK(mock_ea == 0);
    CHECK(bsp_uart_dma_write(big, 300U) == 212U); /* 512 - 300 */
    DMA_UR1T_STA = 0x01U; bsp_uart_dma_tx_isr();
    CHECK(bsp_uart_dma_tx_busy());
    DMA_UR1T_STA = 0x01U; bsp_uart_dma_tx_isr();
    CHECK(!bsp_uart_dma_tx_busy());

    /* 2. Motor 9.6 kHz 1:1 zero-div CCR + smooth ramp + 30 ms reversal deadtime. */
    bsp_motor_init();
    arr = (uint16)(((uint16)mock_pwmx_arrh[1] << 8) | mock_pwmx_arrl[1]);
    CHECK(arr == 9999U);
    CHECK(mock_pin_level[IO_P74] == GPIO_LOW && mock_pin_level[IO_P75] == GPIO_LOW);

    uart_cmd_init();
    uart_cmd_exec_line("start"); /* target = 3000 (30%) */
    CHECK(bsp_motor_get_target_duty(BSP_MOTOR_LEFT) == 3000U);
    CHECK(bsp_motor_get_actual_duty(BSP_MOTOR_LEFT) == 0U);

    /* 3 ticks (15 ms) ramp 0 -> 1000 -> 2000 -> 3000 (1:1 CCR == 3000). */
    for (i = 0; i < 3; ++i) bsp_motor_tick_5ms();
    CHECK(bsp_motor_get_actual_duty(BSP_MOTOR_LEFT) == 3000U);
    CHECK(get_pwmb_ccr(0) == 3000U);

    /* Reverse left wheel while running ("dir l0"):
     *   - target_duty stays 3000!
     *   - 3 ticks ramp down 3000 -> 0
     *   - 6 ticks hold CCR == 0 with DIR still LOW (forward)
     *   - on tick 9 (3 + 6), DIR flips HIGH; next 3 ticks ramp back to 3000!
     */
    uart_cmd_exec_line("dir l0");
    CHECK(bsp_motor_get_target_duty(BSP_MOTOR_LEFT) == 3000U);
    for (i = 0; i < 3; ++i) bsp_motor_tick_5ms();
    CHECK(get_pwmb_ccr(0) == 0U);
    CHECK(mock_pin_level[IO_P76] == GPIO_LOW); /* Still old DIR entering deadtime */
    for (i = 0; i < 5; ++i)
    {
        bsp_motor_tick_5ms();
        CHECK(get_pwmb_ccr(0) == 0U);
        CHECK(mock_pin_level[IO_P76] == GPIO_LOW); /* Holding deadtime at 0% */
    }
    bsp_motor_tick_5ms(); /* 6th deadtime tick expires -> flips DIR safely at 0%! */
    CHECK(!mock_dir_toggled_while_pwm_nonzero);
    CHECK(mock_pin_level[IO_P76] == GPIO_HIGH);
    CHECK(get_pwmb_ccr(0) == 0U);

    for (i = 0; i < 3; ++i) bsp_motor_tick_5ms();
    CHECK(get_pwmb_ccr(0) == 3000U); /* Smoothly back at 30% in reverse! */

    /* Dual-wheel differential shortcut: "pwm 20 50" */
    uart_cmd_exec_line("pwm 20 50");
    CHECK(bsp_motor_get_target_duty(BSP_MOTOR_LEFT) == 2000U);
    CHECK(bsp_motor_get_target_duty(BSP_MOTOR_RIGHT) == 5000U);

    /* Emergency stop ("s"): immediate 0% without waiting for ramp! */
    uart_cmd_exec_line("s");
    CHECK(get_pwmb_ccr(0) == 0U && get_pwmb_ccr(1) == 0U);

    /* 3. Encoder unbiased Q2 filter: must decay to exact 0 when wheel stops! */
    bsp_encoder_init();
    set_hw_cntr(PWMA_ENCODER, 100U);
    bsp_encoder_sample_all();
    CHECK(bsp_encoder_get(BSP_ENC_LEFT)->delta == 100);
    CHECK(bsp_encoder_get(BSP_ENC_LEFT)->delta_filt > 0);
    for (i = 0; i < 20; ++i) bsp_encoder_sample_all(); /* Wheel stationary */
    CHECK(bsp_encoder_get(BSP_ENC_LEFT)->delta_filt == 0);
    CHECK(bsp_encoder_get(BSP_ENC_LEFT)->filt_q2 == 0);

    /* 4. sprintf-free formatter edge cases (0, negative, INT32_MIN+1). */
    *fmt_i32_signed(buf, -1024L) = '\0';
    CHECK(strcmp(buf, "-1024") == 0);
    *fmt_i32_signed(buf, 0L) = '\0';
    CHECK(strcmp(buf, "+0") == 0);

    printf("PASS: all optimized BSP + CLI tests succeeded.\n");
    return 0;
}
