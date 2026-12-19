#include "zf_common_headfile.h"
#include "motor_pwm.h"

#define MOTOR_PWM_HZ 17000UL

static uint16 active_reload;

void motor_pwm_init_stopped(void)
{
    uint16 reload;

    /* gpio_init enables push-pull before writing the latch. Preload both
     * latches low while the pins are still inputs. */
    gpio_set_level(IO_P74, GPIO_LOW);
    gpio_set_level(IO_P75, GPIO_LOW);
    PWMB_ENO = 0;
    gpio_init(IO_P74, GPO, GPIO_LOW, GPO_PUSH_PULL);
    gpio_init(IO_P75, GPO, GPIO_LOW, GPO_PUSH_PULL);

    PWMB_BKR = 0;
    PWMB_CR1 = 0;
    PWMB_CCER1 = 0;
    reload = (uint16)(system_clock / MOTOR_PWM_HZ - 1UL);
    active_reload = reload;
    PWMB_PSCRH = 0;
    PWMB_PSCRL = 0;
    PWMB_ARRH = (uint8)(reload >> 8);
    PWMB_ARRL = (uint8)reload;

    /* Library channels 1 and 2 are hardware outputs PWMB5 and PWMB6.
     * PWM mode 1, active high, with both compare preloads set to zero. */
    PWMB_CCMR1 = 0x68;
    PWMB_CCMR2 = 0x68;
    PWMB_CCR5H = 0;
    PWMB_CCR5L = 0;
    PWMB_CCR6H = 0;
    PWMB_CCR6L = 0;
    PWMB_EGR = 0x01;          /* Latch the preloads and reset the counter. */
    PWMB_PS |= 0x0F;          /* Pin group 4 for both channels: P7.4/P7.5. */
    PWMB_CCER1 = 0x11;
    PWMB_BKR = 0x80;
    PWMB_CR1 = 0x01;
    PWMB_ENO = 0x05;          /* Connect both zero-duty outputs last. */
}

void motor_pwm_write(uint16 left_duty, uint16 right_duty)
{
    uint16 left = (uint16)((uint32)active_reload * left_duty / 10000UL);
    uint16 right = (uint16)((uint32)active_reload * right_duty / 10000UL);
    /* Hold update events until both compare preloads are complete. */
    PWMB_CR1 |= 0x02;
    PWMB_CCR5H = (uint8)(left >> 8);
    PWMB_CCR5L = (uint8)left;
    PWMB_CCR6H = (uint8)(right >> 8);
    PWMB_CCR6L = (uint8)right;
    PWMB_CR1 &= 0xfd;
}
