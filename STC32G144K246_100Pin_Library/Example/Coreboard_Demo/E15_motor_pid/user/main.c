/* E15 dual-motor speed control for the Seekfree STC32G144K246 CoreBoard.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "zf_common_headfile.h"
#include "motor_config.h"
#include "motor_pid.h"

#define MOTOR1_PWM             PWMB_CH1_P74
#define MOTOR2_PWM             PWMB_CH2_P75
#define MOTOR1_DIR             IO_P76
#define MOTOR2_DIR             IO_P77
#define START_BUTTON           IO_P32
#define STATUS_LED             IO_P52
#define MOTOR_PWM_HZ           17000UL

#define TICK_MS                5U
#define CONTROL_MS             20U
#define FEEDBACK_LOSS_MS       600U
#define FEEDBACK_LOSS_SAMPLES  (FEEDBACK_LOSS_MS / CONTROL_MS)
#define PRESS_TICKS            (20U / TICK_MS)
#define RELEASE_TICKS          (100U / TICK_MS)
#define BOOT_TICKS             (1000U / TICK_MS)
#define REPORT_TICKS           (250U / TICK_MS)

#if TARGET_RPM < 0 || TARGET_RPM > MOTOR_PID_RPM_MAX
#error TARGET_RPM is outside the supported range
#endif
#if MOTOR1_COUNTS_PER_REV < 1 || MOTOR1_COUNTS_PER_REV > 65535UL || MOTOR2_COUNTS_PER_REV < 1 || MOTOR2_COUNTS_PER_REV > 65535UL
#error Set each counts-per-revolution value to 1 through 65535
#endif
#if MOTOR1_ENCODER_SIGN < -1 || MOTOR1_ENCODER_SIGN > 1 || MOTOR2_ENCODER_SIGN < -1 || MOTOR2_ENCODER_SIGN > 1
#error Each encoder sign must be -1, 0, or +1
#endif
/* Keep the expected delta below half the signed counter range per sample,
 * leaving headroom for overshoot before a 16-bit wrap becomes ambiguous. */
#if TARGET_RPM * MOTOR1_COUNTS_PER_REV > (60000UL / CONTROL_MS) * 16000UL || TARGET_RPM * MOTOR2_COUNTS_PER_REV > (60000UL / CONTROL_MS) * 16000UL
#error Target RPM and counts per revolution are too high for this control period
#endif
/* Require at least two counts per timeout at the configured target speed. */
#if TARGET_RPM > 0 && (TARGET_RPM * MOTOR1_COUNTS_PER_REV < 120000UL / FEEDBACK_LOSS_MS || TARGET_RPM * MOTOR2_COUNTS_PER_REV < 120000UL / FEEDBACK_LOSS_MS)
#error Target speed is too low for the encoder resolution and feedback timeout
#endif
#if MOTOR_MAX_DUTY < 1 || MOTOR_MAX_DUTY > PWM_DUTY_MAX || MOTOR_FEEDFORWARD_DUTY > MOTOR_MAX_DUTY
#error Invalid PWM limits or feedforward
#endif
#if MOTOR_KP_Q8 > MOTOR_PID_GAIN_MAX_Q8 || MOTOR_KI_Q8 > MOTOR_PID_GAIN_MAX_Q8 || MOTOR_KD_Q8 > MOTOR_PID_GAIN_MAX_Q8
#error PID gain exceeds the allowed range
#endif

#define CONTROL_CONFIGURED (TARGET_RPM > 0 && MOTOR1_ENCODER_SIGN != 0 && MOTOR2_ENCODER_SIGN != 0)

typedef struct
{
    uint16 previous_count;
    uint32 raw_total;
    int32 rpm_filter_x4;
    uint16 duty;
    uint8 no_feedback_samples;
    motor_pid_state_t pid;
} wheel_state_t;

typedef struct
{
    int32 raw1;
    int32 raw2;
    int32 rpm1;
    int32 rpm2;
    uint16 duty1;
    uint16 duty2;
    uint8 running;
    uint8 fault;
} motor_report_t;

static const motor_pid_config_t pid_config = {
    MOTOR_KP_Q8, MOTOR_KI_Q8, MOTOR_KD_Q8, MOTOR_FEEDFORWARD_DUTY, MOTOR_MAX_DUTY
};
static wheel_state_t wheel1;
static wheel_state_t wheel2;
static uint8 running;
static uint8 fault;
static uint8 button_armed;
static uint8 press_ticks;
static uint8 release_ticks;
static uint16 boot_ticks = BOOT_TICKS;
static uint8 control_ticks;
static uint8 report_ticks;
static uint16 led_ticks;
static volatile uint8 report_ready;
static volatile motor_report_t report;

static uint16 read_encoder(encoder_index_enum encoder)
{
    vuint8 far *counter = (vuint8 far *)PWMX_CNTR_ADDR[encoder];
    uint8 high;
    uint8 low;

    /* Recheck the high byte in case the counter crossed a byte boundary. */
    do
    {
        high = counter[0];
        low = counter[1];
    } while (high != counter[0]);
    return ((uint16)high << 8) | low;
}

static int32 sample_wheel(wheel_state_t *wheel, uint16 count, uint32 counts_per_rev, int32 sign)
{
    uint16 difference = (uint16)(count - wheel->previous_count);
    int32 delta = difference;
    int32 rpm;

    if (difference >= 0x8000U)
    {
        delta -= 65536L;
    }
    wheel->previous_count = count;
    wheel->raw_total += (uint32)delta;
    /* In setup mode use the raw orientation so RPM and counts are visible. */
    if (sign < 0)
    {
        delta = -delta;
    }
    rpm = delta * (60000L / (int32)CONTROL_MS) / (int32)counts_per_rev;
    wheel->rpm_filter_x4 += rpm - wheel->rpm_filter_x4 / 4;
    return delta;
}

static void drive_wheels(uint16 duty1, uint16 duty2)
{
    pwm_set_duty(MOTOR1_PWM, duty1);
    pwm_set_duty(MOTOR2_PWM, duty2);
    wheel1.duty = duty1;
    wheel2.duty = duty2;
}

static void set_running(uint8 enabled)
{
    running = enabled;
    button_armed = 0;
    press_ticks = 0;
    release_ticks = 0;
    led_ticks = 0;
    wheel1.no_feedback_samples = 0;
    wheel2.no_feedback_samples = 0;
    motor_pid_reset(&wheel1.pid);
    motor_pid_reset(&wheel2.pid);
    if (!enabled)
    {
        drive_wheels(0, 0);
    }
}

static void update_button(void)
{
    uint8 pressed = (gpio_get_level(START_BUTTON) == GPIO_LOW);

    if (boot_ticks != 0)
    {
        --boot_ticks;
    }
    else if (!pressed)
    {
        press_ticks = 0;
        if (release_ticks < RELEASE_TICKS)
        {
            ++release_ticks;
        }
        if (release_ticks == RELEASE_TICKS)
        {
            button_armed = 1;
        }
    }
    else
    {
        release_ticks = 0;
        if (button_armed && running)
        {
            set_running(0);
        }
        else if (button_armed && CONTROL_CONFIGURED && ++press_ticks >= PRESS_TICKS)
        {
            fault = 0;
            set_running(1);
        }
    }
}

static uint8 feedback_missing(wheel_state_t *wheel, int32 delta)
{
    if (delta > 0)
    {
        wheel->no_feedback_samples = 0;
    }
    else
    {
        ++wheel->no_feedback_samples;
    }
    return wheel->no_feedback_samples >= FEEDBACK_LOSS_SAMPLES;
}

static void update_speed(void)
{
    int32 delta1 = sample_wheel(&wheel1, read_encoder(PWMA_ENCODER), MOTOR1_COUNTS_PER_REV, MOTOR1_ENCODER_SIGN);
    int32 delta2 = sample_wheel(&wheel2, read_encoder(PWMC_ENCODER), MOTOR2_COUNTS_PER_REV, MOTOR2_ENCODER_SIGN);
    uint16 duty1;
    uint16 duty2;

    if (running)
    {
        if (feedback_missing(&wheel1, delta1))
        {
            fault |= 1;
        }
        if (feedback_missing(&wheel2, delta2))
        {
            fault |= 2;
        }
        if (fault)
        {
            set_running(0);
        }
        else
        {
            duty1 = motor_pid_step(&wheel1.pid, &pid_config, TARGET_RPM, wheel1.rpm_filter_x4 / 4);
            duty2 = motor_pid_step(&wheel2.pid, &pid_config, TARGET_RPM, wheel2.rpm_filter_x4 / 4);
            drive_wheels(duty1, duty2);
        }
    }
}

static void update_led(void)
{
    uint16 period = fault ? (250U / TICK_MS) : (1000U / TICK_MS);
    uint8 active = running;

    if (fault || button_armed)
    {
        if (++led_ticks >= period)
        {
            led_ticks = 0;
        }
        active |= led_ticks < (100U / TICK_MS);
    }
    gpio_set_level(STATUS_LED, active ? GPIO_LOW : GPIO_HIGH);
}

static void motor_tick(void)
{
    update_button();
    if (++control_ticks == CONTROL_MS / TICK_MS)
    {
        control_ticks = 0;
        update_speed();
    }
    update_led();
    if (++report_ticks == REPORT_TICKS)
    {
        report_ticks = 0;
        report.raw1 = (int32)wheel1.raw_total;
        report.raw2 = (int32)wheel2.raw_total;
        report.rpm1 = wheel1.rpm_filter_x4 / 4;
        report.rpm2 = wheel2.rpm_filter_x4 / 4;
        report.duty1 = wheel1.duty;
        report.duty2 = wheel2.duty;
        report.running = running;
        report.fault = fault;
        report_ready = 1;
    }
}

static void send_report(void)
{
    static char line[144];
    motor_report_t snapshot;
    const char *status;

    interrupt_global_disable();
    snapshot = report;
    report_ready = 0;
    interrupt_global_enable();

    status = "STOP";
    if (snapshot.fault)
    {
        status = "FAULT";
    }
    else if (snapshot.running)
    {
        status = "RUN";
    }
    else if (!CONTROL_CONFIGURED)
    {
        status = "SETUP";
    }
    sprintf(line, "%s target=%ld rpm=%ld,%ld raw=%ld,%ld duty=%u,%u fault=%u\r\n",
            status, TARGET_RPM, snapshot.rpm1, snapshot.rpm2, snapshot.raw1, snapshot.raw2,
            snapshot.duty1, snapshot.duty2, (unsigned int)snapshot.fault);
    usb_cdc_write_string(line);
}

void main(void)
{
    clock_init(SYSTEM_CLOCK_96M);
    interrupt_global_disable();

    /* Leave the driver physically OFF through reset and PWM initialization. */
    gpio_init(MOTOR1_DIR, GPO, GPIO_LOW, GPO_PUSH_PULL);
    gpio_init(MOTOR2_DIR, GPO, GPIO_HIGH, GPO_PUSH_PULL);
    gpio_init(IO_P74, GPO, GPIO_LOW, GPO_PUSH_PULL);
    gpio_init(IO_P75, GPO, GPIO_LOW, GPO_PUSH_PULL);
    gpio_init(START_BUTTON, GPI, GPIO_HIGH, GPI_PULL_UP);
    gpio_init(STATUS_LED, GPO, GPIO_HIGH, GPO_PUSH_PULL);
    pwm_init(MOTOR1_PWM, MOTOR_PWM_HZ, 0);
    pwm_init(MOTOR2_PWM, MOTOR_PWM_HZ, 0);

    /* H1 from U9: A1 P6.0, B1 P6.2. H2 from U8: A2 P4.0, B2 P4.2. */
    encoder_quad_init(PWMA_ENCODER, PWMA_ENCODER_CH1P_P60, PWMA_ENCODER_CH2P_P62);
    encoder_quad_init(PWMC_ENCODER, PWMC_ENCODER_CH1P_P40, PWMC_ENCODER_CH2P_P42);
    /* Keep open encoder inputs at a defined level if a cable is removed. */
    gpio_init(IO_P60, GPI, GPIO_HIGH, GPI_PULL_UP);
    gpio_init(IO_P62, GPI, GPIO_HIGH, GPI_PULL_UP);
    gpio_init(IO_P40, GPI, GPIO_HIGH, GPI_PULL_UP);
    gpio_init(IO_P42, GPI, GPIO_HIGH, GPI_PULL_UP);
    wheel1.previous_count = read_encoder(PWMA_ENCODER);
    wheel2.previous_count = read_encoder(PWMC_ENCODER);

    usb_cdc_init();
    /* The USB library sets both USB priority bits by default. Allow the
     * speed and button timer to preempt USB diagnostics. */
    IP2 &= 0x7FU;
    IP2H &= 0x7FU;
    pit_ms_init(TIM0_PIT, TICK_MS, motor_tick);
    interrupt_set_priority(TIMER0_IRQn, 3);
    interrupt_global_enable();
    while (1)
    {
        if (report_ready)
        {
            send_report();
        }
    }
}
