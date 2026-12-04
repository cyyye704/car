/* Unified decoupled BSP + UART CLI firmware (CAR_BSP.hex):
 *   - Motor   : 9.6 kHz PWMB (1:1 zero-div CCR), 5 ms ramp + 30 ms reversal deadtime
 *   - Encoder : 1024-line 4x quadrature + HW filter + unbiased Q2 velocity filter
 *   - UART1   : 512 B XRAM TX burst DMA + 64 B XRAM RX ring DMA (bitmask wrap)
 *   - sprintf-free telemetry at 500 ms (2 Hz); lightweight Timer0 5 ms tick flag.
 */
#include "bsp_config.h"
#include "bsp_motor.h"
#include "bsp_encoder.h"
#include "bsp_uart_dma.h"
#include "uart_cmd.h"

#define APP_ENC_TICKS           (BSP_ENC_SAMPLE_MS / BSP_TICK_MS)
#define APP_TELEMETRY_TICKS     (BSP_TELEMETRY_MS / BSP_TICK_MS)

static uint8 led_ticks = 0;
static uint8 enc_ticks = 0;
static uint8 telemetry_ticks = 0;
static volatile uint8 tick_5ms_pending = 0;

/* Timer0 ISR (5 ms): ONLY sets tick counter; zero math or peripheral writes. */
static void app_isr_tick_5ms(void)
{
    if (tick_5ms_pending < 255U)
    {
        ++tick_5ms_pending;
    }
}

static void update_led(void)
{
    uint8 running = (bsp_motor_get_actual_duty(BSP_MOTOR_LEFT) != 0) ||
                    (bsp_motor_get_actual_duty(BSP_MOTOR_RIGHT) != 0);

    if (running)
    {
        led_ticks = 0;
        gpio_set_level(BSP_LED_PIN, GPIO_LOW);
    }
    else
    {
        if (++led_ticks >= (uint8)(1000U / BSP_TICK_MS))
        {
            led_ticks = 0;
        }
        gpio_set_level(BSP_LED_PIN, (led_ticks < (uint8)(100U / BSP_TICK_MS)) ? GPIO_LOW : GPIO_HIGH);
    }
}

static char *append_enc(char *w, const char *tag, const bsp_encoder_state_t *e)
{
    w = fmt_str(w, tag);
    w = fmt_i32_signed(w, e->total);
    *w++ = '(';
    w = fmt_i32_signed(w, (int32)e->delta);
    *w++ = ',';
    w = fmt_i32_signed(w, (int32)e->delta_filt);
    w = fmt_str(w, ") AB=");
    *w++ = (char)('0' + ((e->ab_level >> 1) & 1U));
    *w++ = (char)('0' + (e->ab_level & 1U));
    *w++ = '/';
    w = fmt_hex4(w, e->ab_seen_mask);
    return w;
}

static void send_telemetry_dma(void)
{
    char line[112];
    char *w = line;

    w = append_enc(w, "E1:", bsp_encoder_get(BSP_ENC_LEFT));
    w = fmt_str(w, " | ");
    w = append_enc(w, "E2:", bsp_encoder_get(BSP_ENC_RIGHT));
    w = fmt_str(w, " | M:");
    w = fmt_u16(w, (uint16)(bsp_motor_get_actual_duty(BSP_MOTOR_LEFT) / 100U));
    *w++ = '%';
    *w++ = (bsp_motor_get_dir(BSP_MOTOR_LEFT) == BSP_MOTOR_DIR_FORWARD) ? 'F' : 'R';
    *w++ = ',';
    w = fmt_u16(w, (uint16)(bsp_motor_get_actual_duty(BSP_MOTOR_RIGHT) / 100U));
    *w++ = '%';
    *w++ = (bsp_motor_get_dir(BSP_MOTOR_RIGHT) == BSP_MOTOR_DIR_FORWARD) ? 'F' : 'R';
    *w++ = '\r';
    *w++ = '\n';

    bsp_uart_dma_write((const uint8 *)line, (uint16)(w - line));
}

static void app_step_5ms(void)
{
    bsp_encoder_poll_pins();
    bsp_motor_tick_5ms();
    update_led();

    if (++enc_ticks >= APP_ENC_TICKS)
    {
        enc_ticks = 0;
        bsp_encoder_sample_all();
        /* Future upper-layer PID loop hooks in right here (20 ms period). */
    }

    if (++telemetry_ticks >= APP_TELEMETRY_TICKS)
    {
        telemetry_ticks = 0;
        send_telemetry_dma();
    }
}

void main(void)
{
    clock_init(SYSTEM_CLOCK_96M);
    interrupt_global_disable();

    bsp_motor_init();
    bsp_encoder_init();
    gpio_init(BSP_LED_PIN, GPO, GPIO_HIGH, GPO_PUSH_PULL);

    uart_cmd_init();
    bsp_uart_dma_init(BSP_UART_BAUDRATE);

    pit_ms_init(TIM0_PIT, BSP_TICK_MS, app_isr_tick_5ms);
    interrupt_set_priority(TIMER0_IRQn, 3);
    interrupt_global_enable();

    bsp_uart_dma_write_string("CAR_BSP READY (help)\r\n");

    while (1)
    {
        uart_cmd_poll();

        if (tick_5ms_pending != 0)
        {
            uint8 irq = bsp_irq_save();
            --tick_5ms_pending;
            bsp_irq_restore(irq);
            app_step_5ms();
        }
    }
}
