#ifndef BSP_CONFIG_H
#define BSP_CONFIG_H

#include "zf_common_headfile.h"

/* Timer allocation (do not reuse):
 *   TIM_0 : 5 ms system tick (app/main.c)
 *   TIM_1 : UART_1 baud rate generator (configured inside uart_init)
 */

/* Nestable critical section helpers: preserve caller's EA state. */
#ifndef BSP_HOST_TEST
static uint8 bsp_irq_save(void)
{
    uint8 ea = EA ? 1U : 0U;
    EA = 0;
    return ea;
}
static void bsp_irq_restore(uint8 ea)
{
    EA = ea ? 1 : 0;
}
#else
uint8 bsp_irq_save(void);
void  bsp_irq_restore(uint8 ea);
#endif

/* ======================== Motor (DRV8701E, PWMB) ======================== */
#define BSP_MOTOR1_PWM_PIN          PWMB_CH1_P74
#define BSP_MOTOR2_PWM_PIN          PWMB_CH2_P75
#define BSP_MOTOR1_PWM_GPIO         IO_P74
#define BSP_MOTOR2_PWM_GPIO         IO_P75
#define BSP_MOTOR1_DIR_PIN          IO_P76
#define BSP_MOTOR2_DIR_PIN          IO_P77

#define BSP_MOTOR1_FORWARD_LEVEL    GPIO_LOW
#define BSP_MOTOR2_FORWARD_LEVEL    GPIO_HIGH

/* 9.6 kHz PWM (< 10 kHz):
 * 96,000,000 / 9,600 = 10,000 exact -> PSCR = 0, ARR = 9999.
 * Duty 0..10000 maps 1:1 to hardware CCR with ZERO multiplication/division!
 */
#define BSP_MOTOR_PWM_HZ            9600UL
#define BSP_MOTOR_DUTY_MAX          10000U

/* Non-blocking ramp & H-bridge reversal deadtime (per 5 ms tick):
 *   RAMP_STEP = 1000 (10% / 5 ms -> 0..30% in 15 ms, smooth start/brake)
 *   DEADTIME  = 6 ticks (30 ms held at 0% PWM before toggling DIR)
 */
#define BSP_MOTOR_RAMP_STEP         1000U
#define BSP_MOTOR_DEADTIME_TICKS    6U

/* ===================== Quadrature Encoders (PWMA/PWMC) ================== */
#define BSP_ENC1_INDEX              PWMA_ENCODER
#define BSP_ENC1_CH1_PIN            PWMA_ENCODER_CH1P_P60
#define BSP_ENC1_CH2_PIN            PWMA_ENCODER_CH2P_P62
#define BSP_ENC1_GPIO_A             IO_P60
#define BSP_ENC1_GPIO_B             IO_P62

#define BSP_ENC2_INDEX              PWMC_ENCODER
#define BSP_ENC2_CH1_PIN            PWMC_ENCODER_CH1P_P40
#define BSP_ENC2_CH2_PIN            PWMC_ENCODER_CH2P_P42
#define BSP_ENC2_GPIO_A             IO_P40
#define BSP_ENC2_GPIO_B             IO_P42

#define BSP_ENC1_SIGN               (+1)
#define BSP_ENC2_SIGN               (+1)
#define BSP_ENC_INPUT_FILTER        0x60U

/* ============ Asymmetric UART1 DMA (Physical P3.6 RX / P3.7 TX) ========= */
#define BSP_UART_PORT               UART_1
#define BSP_UART_BAUDRATE           115200UL
#define BSP_UART_TX_PIN             UART1_TX_P37
#define BSP_UART_RX_PIN             UART1_RX_P36

/* Power-of-2 XRAM ring sizes enable 1-cycle bitmask wrap (& MASK) in ISRs. */
#define BSP_UART_TX_BUF_SIZE        512U
#define BSP_UART_TX_MASK            (BSP_UART_TX_BUF_SIZE - 1U)
#define BSP_UART_RX_BUF_SIZE        64U
#define BSP_UART_RX_MASK            (BSP_UART_RX_BUF_SIZE - 1U)

/* ======================== CoreBoard LED & Timing ======================== */
#define BSP_LED_PIN                 IO_P52
#define BSP_TICK_MS                 5U
#define BSP_ENC_SAMPLE_MS           20U
#define BSP_TELEMETRY_MS            500U    /* 2 Hz: readable without flooding CLI */

#endif
