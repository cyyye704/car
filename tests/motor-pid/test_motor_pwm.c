#include <assert.h>
#include <stdio.h>

#include "zf_common_headfile.h"

static uint32 system_clock = SYSTEM_CLOCK_96M;
static uint8 PWMB_BKR, PWMB_CR1, PWMB_CCER1, PWMB_PSCRH, PWMB_PSCRL;
static uint8 PWMB_ARRH, PWMB_ARRL, PWMB_CCMR1, PWMB_CCMR2, PWMB_PS;
static uint8 PWMB_CCR5H = 0xff, PWMB_CCR5L = 0xff;
static uint8 PWMB_CCR6H = 0xff, PWMB_CCR6L = 0xff;
static uint8 latch[2] = { GPIO_HIGH, GPIO_HIGH };
static unsigned output_pins;
static uint8 output_enable;
static uint8 update_event;
static unsigned enable_writes;

void gpio_set_level(int pin, uint8 level)
{
    assert(pin == IO_P74 || pin == IO_P75);
    assert(level == GPIO_LOW);
    latch[pin == IO_P75] = level;
}

void gpio_init(int pin, int direction, uint8 level, int mode)
{
    assert(pin == IO_P74 || pin == IO_P75);
    assert(direction == GPO && mode == GPO_PUSH_PULL && level == GPIO_LOW);
    /* The actual GPIO driver enables push-pull before it writes level. */
    assert(latch[pin == IO_P75] == GPIO_LOW);
    output_pins |= 1U << (pin == IO_P75);
}

static uint8 *update_register(void)
{
    assert(output_pins == 3 && output_enable == 0);
    assert(PWMB_CR1 == 0 && PWMB_BKR == 0 && PWMB_CCER1 == 0);
    assert(PWMB_PSCRH == 0 && PWMB_PSCRL == 0);
    assert((((unsigned)PWMB_ARRH << 8) | PWMB_ARRL) == 5646);
    assert(PWMB_CCMR1 == 0x68 && PWMB_CCMR2 == 0x68);
    assert(PWMB_CCR5H == 0 && PWMB_CCR5L == 0);
    assert(PWMB_CCR6H == 0 && PWMB_CCR6L == 0);
    return &update_event;
}

static uint8 *output_enable_register(void)
{
    if (enable_writes++ == 1)
    {
        /* Both zero-duty waveforms must already be active at hand-off. */
        assert(update_event == 1);
        assert(PWMB_CR1 == 1 && PWMB_BKR == 0x80 && PWMB_CCER1 == 0x11);
        assert((PWMB_PS & 0x0f) == 0x0f);
    }
    return &output_enable;
}

#define PWMB_EGR (*update_register())
#define PWMB_ENO (*output_enable_register())
#include "motor_pwm.c"

int main(void)
{
    /* Seed old register values so the test requires explicit setup. */
    PWMB_BKR = 0x80;
    PWMB_CR1 = 1;
    PWMB_CCER1 = 0x33;
    PWMB_PSCRH = PWMB_PSCRL = 0xff;
    PWMB_PS = 0x50;
    motor_pwm_init_stopped();
    assert(enable_writes == 2 && output_enable == 0x05);
    assert(PWMB_PS == 0x5f);
    {
        unsigned duty;
        for (duty = 0; duty <= 3000; ++duty)
        {
            unsigned right = 3000U - duty;
            motor_pwm_write((uint16)duty, (uint16)right);
            assert(((unsigned)PWMB_CCR5H * 256 + PWMB_CCR5L) == 5646UL * duty / 10000U);
            assert(((unsigned)PWMB_CCR6H * 256 + PWMB_CCR6L) == 5646UL * right / 10000U);
            assert(PWMB_CR1 == 1 && output_enable == 0x05 && update_event == 1);
        }
    }
    puts("Motor PWM startup: low GPIO latches and zero compare preloads before pin hand-off passed.");
    return 0;
}
