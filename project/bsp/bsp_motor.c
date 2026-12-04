#include "bsp_motor.h"

typedef struct
{
    uint16 target_duty;
    uint16 actual_duty;
    uint8  target_dir;
    uint8  actual_dir;
    uint8  deadtime;
} bsp_motor_state_t;

static bsp_motor_state_t motors[BSP_MOTOR_COUNT];
static uint16 pwmb_arr = 9999U;

static void apply_dir_pin(bsp_motor_id_t id, uint8 dir)
{
    if (id == BSP_MOTOR_LEFT)
    {
        gpio_set_level(BSP_MOTOR1_DIR_PIN,
                       (dir == BSP_MOTOR_DIR_FORWARD) ? BSP_MOTOR1_FORWARD_LEVEL
                                                      : (uint8)!BSP_MOTOR1_FORWARD_LEVEL);
    }
    else
    {
        gpio_set_level(BSP_MOTOR2_DIR_PIN,
                       (dir == BSP_MOTOR_DIR_FORWARD) ? BSP_MOTOR2_FORWARD_LEVEL
                                                      : (uint8)!BSP_MOTOR2_FORWARD_LEVEL);
    }
}

static void apply_pwm_ccr(bsp_motor_id_t id, uint16 duty)
{
    uint16 match;

    /* Fast path at 96 MHz / 9.6 kHz (pwmb_arr == 9999): 1:1 direct mapping, zero div! */
    if (pwmb_arr == (BSP_MOTOR_DUTY_MAX - 1U))
    {
        match = duty;
    }
    else if (duty >= BSP_MOTOR_DUTY_MAX)
    {
        match = (uint16)(pwmb_arr + 1U);
    }
    else
    {
        match = (uint16)(((uint32)pwmb_arr * (uint32)duty) / (uint32)BSP_MOTOR_DUTY_MAX);
    }

    if (id == BSP_MOTOR_LEFT)
    {
        PWMX_CCRXH(BSP_MOTOR1_PWM_PIN) = (uint8)(match >> 8);
        PWMX_CCRXL(BSP_MOTOR1_PWM_PIN) = (uint8)(match & 0xFFU);
    }
    else
    {
        PWMX_CCRXH(BSP_MOTOR2_PWM_PIN) = (uint8)(match >> 8);
        PWMX_CCRXL(BSP_MOTOR2_PWM_PIN) = (uint8)(match & 0xFFU);
    }
}

static void configure_pwmb_ch(pwm_channel_enum pin)
{
    uint8 ps_shift = (uint8)(((pin >> 11) & 0x03U) * 2U);

    PWMX_CCRXH(pin) = 0x00U;
    PWMX_CCRXL(pin) = 0x00U;
    PWMX_CCMRX(pin) = (uint8)((PWMX_CCMRX(pin) & ~0x73U) | (0x06U << 4) | (1U << 3));
    PWMX_CCERX(pin) |= (uint8)(1U << (((pin >> 11) & 0x01U) * 4U));
    PWMX_PS(pin) = (uint8)((PWMX_PS(pin) & ~(0x03U << ps_shift)) |
                           (((pin >> 8) & 0x03U) << ps_shift));
    PWMX_ENO(pin) |= (uint8)(1U << ((((pin >> 11) & 0x03U) * 2U) + ((pin >> 10) & 0x01U)));
}

void bsp_motor_init(void)
{
    uint32 total_ticks;
    uint16 freq_div;
    uint8 i;

    for (i = 0; i < BSP_MOTOR_COUNT; ++i)
    {
        motors[i].target_duty = 0;
        motors[i].actual_duty = 0;
        motors[i].target_dir = BSP_MOTOR_DIR_FORWARD;
        motors[i].actual_dir = BSP_MOTOR_DIR_FORWARD;
        motors[i].deadtime = 0;
    }

    gpio_init(BSP_MOTOR1_DIR_PIN, GPO, BSP_MOTOR1_FORWARD_LEVEL, GPO_PUSH_PULL);
    gpio_init(BSP_MOTOR2_DIR_PIN, GPO, BSP_MOTOR2_FORWARD_LEVEL, GPO_PUSH_PULL);
    gpio_init(BSP_MOTOR1_PWM_GPIO, GPO, GPIO_LOW, GPO_PUSH_PULL);
    gpio_init(BSP_MOTOR2_PWM_GPIO, GPO, GPIO_LOW, GPO_PUSH_PULL);

    PWMX_CR1(BSP_MOTOR1_PWM_PIN) = 0x00U;
    PWMX_BKR(BSP_MOTOR1_PWM_PIN) = 0x00U;

    total_ticks = system_clock / BSP_MOTOR_PWM_HZ;
    freq_div = (uint16)(total_ticks >> 16);
    pwmb_arr = (uint16)((total_ticks / ((uint32)freq_div + 1UL)) - 1UL);

    PWMX_PSCRH(BSP_MOTOR1_PWM_PIN) = (uint8)(freq_div >> 8);
    PWMX_PSCRL(BSP_MOTOR1_PWM_PIN) = (uint8)(freq_div & 0xFFU);
    PWMX_ARRH(BSP_MOTOR1_PWM_PIN) = (uint8)(pwmb_arr >> 8);
    PWMX_ARRL(BSP_MOTOR1_PWM_PIN) = (uint8)(pwmb_arr & 0xFFU);

    configure_pwmb_ch(BSP_MOTOR1_PWM_PIN);
    configure_pwmb_ch(BSP_MOTOR2_PWM_PIN);

    PWMX_BKR(BSP_MOTOR1_PWM_PIN) |= 0x80U;
    PWMX_CR1(BSP_MOTOR1_PWM_PIN) |= 0x01U;
}

static uint16 step_toward(uint16 current, uint16 target)
{
    if (current < target)
    {
        uint16 diff = (uint16)(target - current);
        return (diff > BSP_MOTOR_RAMP_STEP) ? (uint16)(current + BSP_MOTOR_RAMP_STEP) : target;
    }
    if (current > target)
    {
        uint16 diff = (uint16)(current - target);
        return (diff > BSP_MOTOR_RAMP_STEP) ? (uint16)(current - BSP_MOTOR_RAMP_STEP) : target;
    }
    return current;
}

void bsp_motor_tick_5ms(void)
{
    uint8 i;

    for (i = 0; i < BSP_MOTOR_COUNT; ++i)
    {
        bsp_motor_state_t *m = &motors[i];
        uint16 next_duty = m->actual_duty;

        if (m->actual_dir != m->target_dir)
        {
            /* Reversing: ramp down to 0 -> hold 0% for deadtime -> flip DIR. */
            if (m->actual_duty != 0)
            {
                next_duty = step_toward(m->actual_duty, 0);
                if (next_duty == 0)
                {
                    m->deadtime = BSP_MOTOR_DEADTIME_TICKS;
                }
            }
            else if (m->deadtime != 0)
            {
                --m->deadtime;
            }
            if (next_duty == 0 && m->deadtime == 0)
            {
                apply_dir_pin((bsp_motor_id_t)i, m->target_dir);
                m->actual_dir = m->target_dir;
            }
        }
        else
        {
            next_duty = step_toward(m->actual_duty, m->target_duty);
        }

        if (next_duty != m->actual_duty)
        {
            m->actual_duty = next_duty;
            apply_pwm_ccr((bsp_motor_id_t)i, next_duty);
        }
    }
}

void bsp_motor_set_dir(bsp_motor_id_t id, bsp_motor_dir_t dir)
{
    bsp_motor_state_t *m;

    if (id >= BSP_MOTOR_COUNT)
    {
        return;
    }
    m = &motors[id];
    m->target_dir = (uint8)dir;
    /* If already stopped and no deadtime active, flip DIR pin immediately. */
    if (m->actual_dir != (uint8)dir && m->actual_duty == 0 && m->deadtime == 0)
    {
        apply_dir_pin(id, (uint8)dir);
        m->actual_dir = (uint8)dir;
    }
}

void bsp_motor_set_duty(bsp_motor_id_t id, uint16 duty)
{
    if (id >= BSP_MOTOR_COUNT)
    {
        return;
    }
    if (duty > BSP_MOTOR_DUTY_MAX)
    {
        duty = BSP_MOTOR_DUTY_MAX;
    }
    motors[id].target_duty = duty;
}

void bsp_motor_set_signed(bsp_motor_id_t id, int16 signed_duty)
{
    if (id >= BSP_MOTOR_COUNT)
    {
        return;
    }
    if (signed_duty == 0)
    {
        bsp_motor_stop(id);
    }
    else if (signed_duty > 0)
    {
        bsp_motor_set_dir(id, BSP_MOTOR_DIR_FORWARD);
        bsp_motor_set_duty(id, (uint16)signed_duty);
    }
    else
    {
        bsp_motor_set_dir(id, BSP_MOTOR_DIR_REVERSE);
        bsp_motor_set_duty(id, (uint16)(-(int32)signed_duty));
    }
}

void bsp_motor_set_both(int16 left_duty, int16 right_duty)
{
    bsp_motor_set_signed(BSP_MOTOR_LEFT, left_duty);
    bsp_motor_set_signed(BSP_MOTOR_RIGHT, right_duty);
}

void bsp_motor_stop(bsp_motor_id_t id)
{
    bsp_motor_state_t *m;

    if (id >= BSP_MOTOR_COUNT)
    {
        return;
    }
    m = &motors[id];
    if (m->actual_duty != 0)
    {
        m->deadtime = BSP_MOTOR_DEADTIME_TICKS;
    }
    m->target_duty = 0;
    m->actual_duty = 0;
    apply_pwm_ccr(id, 0);
}

void bsp_motor_stop_all(void)
{
    bsp_motor_stop(BSP_MOTOR_LEFT);
    bsp_motor_stop(BSP_MOTOR_RIGHT);
}

uint16 bsp_motor_get_target_duty(bsp_motor_id_t id)
{
    return (id < BSP_MOTOR_COUNT) ? motors[id].target_duty : 0;
}

uint16 bsp_motor_get_actual_duty(bsp_motor_id_t id)
{
    return (id < BSP_MOTOR_COUNT) ? motors[id].actual_duty : 0;
}

bsp_motor_dir_t bsp_motor_get_dir(bsp_motor_id_t id)
{
    return (id < BSP_MOTOR_COUNT) ? (bsp_motor_dir_t)motors[id].target_dir : BSP_MOTOR_DIR_FORWARD;
}
