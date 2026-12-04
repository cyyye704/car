#include <assert.h>
#include <setjmp.h>
#include <string.h>

#include "zf_common_headfile.h"

/* Exercise both firmware modes with reproducible test-only board parameters. */
#define MOTOR_CONFIG_H
#ifdef MOTOR_PID_TEST_CONFIGURED
#define TARGET_RPM              100L
#define MOTOR1_ENCODER_SIGN     1
#define MOTOR2_ENCODER_SIGN     (-1)
#else
#define TARGET_RPM              0L
#define MOTOR1_ENCODER_SIGN     0
#define MOTOR2_ENCODER_SIGN     0
#endif
#define MOTOR1_COUNTS_PER_REV   1000UL
#define MOTOR2_COUNTS_PER_REV   1000UL
#define MOTOR_MAX_DUTY          3000U
#define MOTOR_FEEDFORWARD_DUTY  1500U
#define MOTOR_KP_Q8             128U
#define MOTOR_KI_Q8             8U
#define MOTOR_KD_Q8             0U

#define main firmware_main
#include "main.c"
#undef main

/* Put both counters near rollover before firmware takes its first snapshot. */
static vuint8 counters[2][2] = { { 0xff, 0xfa }, { 0, 4 } };
vuint8 *const PWMX_CNTR_ADDR[] = { counters[0], NULL, counters[1] };
uint8 IP2 = 0x11;
uint8 IP2H = 0x22;
static jmp_buf initialization_complete;
static callback_function timer_callback;
static unsigned initialized;
static unsigned encoder_configured;
static unsigned pwm_configured;
static unsigned usb_initialized;
static uint8 button_level = GPIO_HIGH;
static uint32 duties[2];

static struct
{
    char status[8];
    long target;
    long rpm1;
    long rpm2;
    long raw1;
    long raw2;
    unsigned int duty1;
    unsigned int duty2;
    unsigned int fault;
} last_report;

static unsigned pwm_index(int pin)
{
    assert(pin == PWMB_CH1_P74 || pin == PWMB_CH2_P75);
    return pin == PWMB_CH1_P74 ? 0 : 1;
}

void clock_init(uint32 clock) { assert(clock == SYSTEM_CLOCK_96M); }
void interrupt_global_disable(void) { }
void interrupt_set_priority(int irq, uint8 priority)
{
    assert(irq == TIMER0_IRQn && priority == 3);
}

void interrupt_global_enable(void)
{
    if (!initialized)
    {
        assert(timer_callback != NULL && usb_initialized);
        assert(pwm_configured == 3 && encoder_configured == 3);
        assert(duties[0] == 0 && duties[1] == 0);
        assert(IP2 == 0x11 && IP2H == 0x22);
        initialized = 1;
        longjmp(initialization_complete, 1);
    }
}

void gpio_init(int pin, int direction, uint8 level, int mode)
{
    if (pin == IO_P32 || pin == IO_P40 || pin == IO_P42 || pin == IO_P60 || pin == IO_P62)
    {
        assert(direction == GPI && level == GPIO_HIGH && mode == GPI_PULL_UP);
    }
    else
    {
        assert(direction == GPO && mode == GPO_PUSH_PULL);
        assert(level == ((pin == IO_P52 || pin == IO_P77) ? GPIO_HIGH : GPIO_LOW));
    }
}

uint8 gpio_get_level(int pin)
{
    assert(pin == IO_P32);
    return button_level;
}

void gpio_set_level(int pin, uint8 level)
{
    assert(pin == IO_P52 && level <= GPIO_HIGH);
}

void pwm_init(int pin, uint32 frequency, uint32 duty)
{
    assert(frequency == 17000 && duty == 0);
    pwm_configured |= 1U << pwm_index(pin);
}

void pwm_set_duty(int pin, uint32 duty)
{
    assert(duty <= MOTOR_MAX_DUTY);
    duties[pwm_index(pin)] = duty;
}

void encoder_quad_init(encoder_index_enum encoder, encoder_channel_enum channel_a,
                       encoder_channel_enum channel_b)
{
    if (encoder == PWMA_ENCODER)
    {
        assert(channel_a == PWMA_ENCODER_CH1P_P60 && channel_b == PWMA_ENCODER_CH2P_P62);
        encoder_configured |= 1;
    }
    else
    {
        assert(encoder == PWMC_ENCODER);
        assert(channel_a == PWMC_ENCODER_CH1P_P40 && channel_b == PWMC_ENCODER_CH2P_P42);
        encoder_configured |= 2;
    }
}

void pit_ms_init(int timer, uint32 period_ms, callback_function callback)
{
    assert(timer == TIM0_PIT && period_ms == 5);
    timer_callback = callback;
}

void usb_cdc_init(void)
{
    IP2 |= 0x80;
    IP2H |= 0x80;
    usb_initialized = 1;
}

uint16 usb_cdc_write_string(const char *line)
{
    assert(sscanf(line, "%7s target=%ld rpm=%ld,%ld raw=%ld,%ld duty=%u,%u fault=%u",
                  last_report.status, &last_report.target, &last_report.rpm1, &last_report.rpm2,
                  &last_report.raw1, &last_report.raw2, &last_report.duty1, &last_report.duty2,
                  &last_report.fault) == 9);
    assert(last_report.target == TARGET_RPM);
    return 0;
}

static void advance_encoder(vuint8 *counter, int delta)
{
    uint16 next = (uint16)((counter[0] << 8) + counter[1] + delta);
    counter[0] = (uint8)(next >> 8);
    counter[1] = (uint8)next;
}

static void tick(unsigned count, unsigned pressed, int delta1, int delta2)
{
    button_level = pressed ? GPIO_LOW : GPIO_HIGH;
    while (count-- != 0)
    {
        advance_encoder(counters[0], delta1);
        advance_encoder(counters[1], delta2);
        timer_callback();
        if (report_ready)
        {
            send_report();
        }
    }
}

int main(void)
{
    if (setjmp(initialization_complete) == 0)
    {
        firmware_main();
    }

#ifdef MOTOR_PID_TEST_CONFIGURED
    tick(220, 0, 0, 0);
    tick(3, 1, 1, -10);
    assert(duties[0] == 0 && duties[1] == 0);
    tick(1, 1, 1, -10);
    assert(duties[0] > 0 && duties[1] > 0);
    tick(80, 0, 1, -10);
    assert(strcmp(last_report.status, "RUN") == 0);
    assert(last_report.raw1 > 0 && last_report.raw2 < 0);
    assert(last_report.rpm1 > 0 && last_report.rpm1 < TARGET_RPM);
    assert(last_report.rpm2 > TARGET_RPM);
    assert(duties[0] > duties[1] && duties[1] > 0);

    tick(1, 1, 1, -10);
    assert(duties[0] == 0 && duties[1] == 0);
    tick(23, 0, 1, -10);
    tick(4, 1, 1, -10);
    tick(80, 0, 1, -10);
    assert(duties[0] > 0 && duties[1] > 0);

    /* Wheel 1 still has motion when wheel 2 stops sending encoder counts. */
    tick(119, 0, 1, 0);
    assert(duties[0] > 0 && duties[1] > 0);
    tick(1, 0, 1, 0);
    assert(duties[0] == 0 && duties[1] == 0);
    tick(50, 0, 1, 0);
    assert(strcmp(last_report.status, "FAULT") == 0 && last_report.fault == 2);
    assert(last_report.duty1 == 0 && last_report.duty2 == 0);
    puts("Configured motor control: independent duty, button stop, and missing feedback passed.");
#else
    tick(8, 0, 10, -10);
    tick(42, 0, 0, 0);
    assert(strcmp(last_report.status, "SETUP") == 0);
    assert(last_report.raw1 == 80 && last_report.raw2 == -80);
    assert(last_report.rpm1 > 0 && last_report.rpm2 < 0);
    tick(170, 0, 0, 0);
    tick(30, 1, 0, 0);
    assert(duties[0] == 0 && duties[1] == 0);
    assert(last_report.duty1 == 0 && last_report.duty2 == 0);
    puts("Setup mode: encoder reporting through counter rollover and disabled drive passed.");
#endif
    return 0;
}
