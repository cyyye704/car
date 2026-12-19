/* E15 dual-motor speed control for the Seekfree STC32G144K246 CoreBoard.
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "zf_common_headfile.h"
#include "motor_config.h"
#include "motor_pid.h"
#include "motor_pwm.h"

#define MOTOR1_DIR             IO_P76
#define MOTOR2_DIR             IO_P77
#define START_BUTTON           IO_P32
#define STATUS_LED             IO_P52

#define TIMER_MS               1U
#define TICK_MS                5U  /* Button, LED, and reporting cadence. */
#define CONTROL_MS             10U
#define FEEDBACK_LOSS_MS       600U
#define FEEDBACK_LOSS_SAMPLES  (FEEDBACK_LOSS_MS / CONTROL_MS)
#define PRESS_TICKS            (20U / TICK_MS)
#define RELEASE_TICKS          (100U / TICK_MS)
#define BOOT_TICKS             (1000U / TICK_MS)
#define REPORT_TICKS           (250U / TICK_MS)
#define CDC_IN_PACKET_BYTES    64U

/* Allow headroom above the target before a 16-bit delta becomes ambiguous. */
#if MOTOR1_TARGET_COUNTS < 0 || MOTOR1_TARGET_COUNTS > 16000L || MOTOR2_TARGET_COUNTS < 0 || MOTOR2_TARGET_COUNTS > 16000L
#error Set each target to 0 through 16000 encoder counts per control period
#endif
#if MOTOR1_ENCODER_SIGN < -1 || MOTOR1_ENCODER_SIGN > 1 || MOTOR2_ENCODER_SIGN < -1 || MOTOR2_ENCODER_SIGN > 1
#error Each encoder sign must be -1, 0, or +1
#endif
#if MOTOR_MAX_DUTY < 1 || MOTOR_MAX_DUTY > PWM_DUTY_MAX || MOTOR1_FEEDFORWARD_DUTY > MOTOR_MAX_DUTY || MOTOR2_FEEDFORWARD_DUTY > MOTOR_MAX_DUTY
#error Invalid PWM limits or feedforward
#endif
#if MOTOR_SPEED_KP_Q8 > MOTOR_TRACK_GAIN_MAX_Q8 || MOTOR_POSITION_KP_Q8 > MOTOR_TRACK_GAIN_MAX_Q8
#error PID gain exceeds the allowed range
#endif

#define CONTROL_CONFIGURED (MOTOR1_TARGET_COUNTS > 0 && MOTOR2_TARGET_COUNTS > 0 && \
                            MOTOR1_ENCODER_SIGN != 0 && MOTOR2_ENCODER_SIGN != 0)

enum { MOTORS_STOPPED, MOTORS_START_REQUESTED, MOTORS_RUNNING };
enum { FAULT_RIGHT_FEEDBACK = 1, FAULT_LEFT_FEEDBACK = 2 };

typedef struct
{
    uint16 previous_count;
    uint32 raw_total;
    int32 tick_delta;
    int32 pending_counts;
    int32 delta;
    int32 delta_filter_x4;
    uint16 duty;
    int32 net_progress;
    uint8 samples_without_progress;
    int32 track_error10;
} wheel_state_t;

/* Serial fields follow the encoder headers: first H1/right, then H2/left. */
typedef struct
{
    int32 raw1;
    int32 raw2;
    int32 delta1;
    int32 delta2;
    int32 speed1;
    int32 speed2;
    uint16 duty1;
    uint16 duty2;
    uint8 running;
    uint8 fault;
} motor_report_t;

static const motor_track_config_t right_config = {
    MOTOR_SPEED_KP_Q8, MOTOR_POSITION_KP_Q8, MOTOR2_FEEDFORWARD_DUTY, MOTOR_MAX_DUTY
};
static const motor_track_config_t left_config = {
    MOTOR_SPEED_KP_Q8, MOTOR_POSITION_KP_Q8, MOTOR1_FEEDFORWARD_DUTY, MOTOR_MAX_DUTY
};
static wheel_state_t right_wheel;
static wheel_state_t left_wheel;
static uint8 motor_state;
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

static void sample_wheel(wheel_state_t *wheel, uint16 count, int32 sign, uint8 full_sample)
{
    uint16 difference = (uint16)(count - wheel->previous_count);
    int32 delta = difference;

    if (difference >= 0x8000U)
    {
        delta -= 65536L;
    }
    wheel->previous_count = count;
    wheel->raw_total += (uint32)delta;
    /* An unset direction reports the encoder's raw sign for calibration. */
    if (sign < 0)
    {
        delta = -delta;
    }
    wheel->tick_delta = delta;
    wheel->pending_counts += delta;
    if (full_sample)
    {
        wheel->delta = wheel->pending_counts;
        wheel->pending_counts = 0;
        wheel->delta_filter_x4 += wheel->delta - wheel->delta_filter_x4 / 4;
    }
}

static void drive_wheels(uint16 right_duty, uint16 left_duty)
{
    motor_pwm_write(left_duty, right_duty);
    right_wheel.duty = right_duty;
    left_wheel.duty = left_duty;
}

static void reset_wheel_control(wheel_state_t *wheel)
{
    wheel->net_progress = 0;
    wheel->samples_without_progress = 0;
    wheel->track_error10 = 0;
}

static void set_running(uint8 enabled)
{
    motor_state = enabled ? MOTORS_START_REQUESTED : MOTORS_STOPPED;
    button_armed = 0;
    press_ticks = 0;
    release_ticks = 0;
    led_ticks = 0;
    reset_wheel_control(&right_wheel);
    reset_wheel_control(&left_wheel);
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
        if (button_armed && motor_state != MOTORS_STOPPED)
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

static void check_feedback(wheel_state_t *wheel, int32 target, uint8 fault_bit)
{
    int32 minimum_progress = target;
    if (minimum_progress < 2) minimum_progress = 2;
    if (minimum_progress > 8) minimum_progress = 8;

    /* Count net forward movement in full 10 ms windows. A reversal must
     * be recovered before this wheel refreshes its 600 ms timeout. */
    wheel->net_progress += wheel->delta;
    if (wheel->net_progress >= minimum_progress)
    {
        wheel->net_progress = 0;
        wheel->samples_without_progress = 0;
    }
    else if (++wheel->samples_without_progress >= FEEDBACK_LOSS_SAMPLES)
    {
        fault |= fault_bit;
    }
}

static void update_speed(uint8 full_sample)
{
    uint16 right_duty, left_duty;
    uint8 advance;

    sample_wheel(&right_wheel, read_encoder(PWMA_ENCODER), MOTOR2_ENCODER_SIGN, full_sample);
    sample_wheel(&left_wheel, read_encoder(PWMC_ENCODER), MOTOR1_ENCODER_SIGN, full_sample);
    if (motor_state == MOTORS_STOPPED) return;
    advance = (motor_state == MOTORS_RUNNING);
    if (!advance && !full_sample) return;
    if (advance && full_sample)
    {
        check_feedback(&right_wheel, MOTOR2_TARGET_COUNTS, FAULT_RIGHT_FEEDBACK);
        check_feedback(&left_wheel, MOTOR1_TARGET_COUNTS, FAULT_LEFT_FEEDBACK);
        if (fault)
        {
            set_running(0);
            return;
        }
    }
    /* Align the first output with a 10 ms boundary. Its instantaneous
     * velocity is valid; position tracking starts from this wheel position. */
    right_duty = motor_track_step(&right_wheel.track_error10, &right_config,
                    MOTOR2_TARGET_COUNTS, right_wheel.tick_delta, advance);
    left_duty = motor_track_step(&left_wheel.track_error10, &left_config,
                    MOTOR1_TARGET_COUNTS, left_wheel.tick_delta, advance);
    drive_wheels(right_duty, left_duty);
    motor_state = MOTORS_RUNNING;
}

static void update_led(void)
{
    uint16 period = fault ? (250U / TICK_MS) : (1000U / TICK_MS);
    uint8 active = (motor_state != MOTORS_STOPPED);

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
    uint8 supervisory_tick;
    if (++control_ticks == CONTROL_MS / TIMER_MS) control_ticks = 0;
    supervisory_tick = (control_ticks == 0 || control_ticks == TICK_MS / TIMER_MS);
    if (supervisory_tick) update_button();
    update_speed(control_ticks == 0);
    if (!supervisory_tick) return;
    update_led();
    if (++report_ticks == REPORT_TICKS)
    {
        report_ticks = 0;
        report.raw1 = (int32)right_wheel.raw_total;
        report.raw2 = (int32)left_wheel.raw_total;
        report.delta1 = right_wheel.delta;
        report.delta2 = left_wheel.delta;
        report.speed1 = right_wheel.delta_filter_x4 / 4;
        report.speed2 = left_wheel.delta_filter_x4 / 4;
        report.duty1 = right_wheel.duty;
        report.duty2 = left_wheel.duty;
        report.running = (motor_state != MOTORS_STOPPED);
        report.fault = fault;
        report_ready = 1;
    }
}

static void send_report(void)
{
    static char line[144];
    motor_report_t snapshot;
    const char *status;
    int length;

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
    /* Keep each formatting call within C251's argument area. */
    length = sprintf(line, "%s target=%ld,%ld delta=%ld,%ld speed=%ld,%ld",
                     status, (long)MOTOR2_TARGET_COUNTS, (long)MOTOR1_TARGET_COUNTS,
                     snapshot.delta1, snapshot.delta2, snapshot.speed1, snapshot.speed2);
    length += sprintf(line + length, " raw=%ld,%ld duty=%u,%u fault=%u\r\n",
                      snapshot.raw1, snapshot.raw2,
                      snapshot.duty1, snapshot.duty2, (unsigned int)snapshot.fault);
    /* End every report with a short USB packet so a pending host read completes. */
    if (length % CDC_IN_PACKET_BYTES == 0)
    {
        if (usb_cdc_write_buffer((const uint8 *)line, length - 1) == 0)
            usb_cdc_write_buffer((const uint8 *)line + length - 1, 1);
    }
    else
    {
        usb_cdc_write_buffer((const uint8 *)line, length);
    }
}

void main(void)
{
    clock_init(SYSTEM_CLOCK_96M);
    interrupt_global_disable();

    motor_pwm_init_stopped();
    gpio_init(MOTOR1_DIR, GPO, GPIO_LOW, GPO_PUSH_PULL);
    /* DIR2 high drove H1 counts upward; forward travel on the right counts down. */
    gpio_init(MOTOR2_DIR, GPO, GPIO_LOW, GPO_PUSH_PULL);
    gpio_init(START_BUTTON, GPI, GPIO_HIGH, GPI_PULL_UP);
    gpio_init(STATUS_LED, GPO, GPIO_HIGH, GPO_PUSH_PULL);

    /* Right (H1/U9): P6.0/P6.2. Left (H2/U8): P4.0/P4.2. */
    encoder_quad_init(PWMA_ENCODER, PWMA_ENCODER_CH1P_P60, PWMA_ENCODER_CH2P_P62);
    encoder_quad_init(PWMC_ENCODER, PWMC_ENCODER_CH1P_P40, PWMC_ENCODER_CH2P_P42);
    /* Keep open encoder inputs at a defined level if a cable is removed. */
    gpio_init(IO_P60, GPI, GPIO_HIGH, GPI_PULL_UP);
    gpio_init(IO_P62, GPI, GPIO_HIGH, GPI_PULL_UP);
    gpio_init(IO_P40, GPI, GPIO_HIGH, GPI_PULL_UP);
    gpio_init(IO_P42, GPI, GPIO_HIGH, GPI_PULL_UP);
    right_wheel.previous_count = read_encoder(PWMA_ENCODER);
    left_wheel.previous_count = read_encoder(PWMC_ENCODER);

    debug_init();  /* Enable USB CDC telemetry and the @STCISP# reset command. */
    /* The USB library sets both USB priority bits by default. Allow the
     * speed and button timer to preempt USB diagnostics. */
    IP2 &= 0x7FU;
    IP2H &= 0x7FU;
    pit_ms_init(TIM0_PIT, TIMER_MS, motor_tick);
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
