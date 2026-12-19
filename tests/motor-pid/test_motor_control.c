#include <assert.h>
#include <setjmp.h>
#include <string.h>

#include "zf_common_headfile.h"
#include "motor_config.h"

/* Simulate different targets and opposite encoder polarities on a second board. */
#if defined(MOTOR_PID_TEST_CONFIGURED)
#undef MOTOR1_TARGET_COUNTS
#undef MOTOR2_TARGET_COUNTS
#undef MOTOR1_ENCODER_SIGN
#undef MOTOR2_ENCODER_SIGN
#define MOTOR1_TARGET_COUNTS    18L
#define MOTOR2_TARGET_COUNTS    6L
#define MOTOR1_ENCODER_SIGN     (-1)
#define MOTOR2_ENCODER_SIGN     1
#elif defined(MOTOR_PID_TEST_ZERO_LEFT)
#undef MOTOR1_TARGET_COUNTS
#define MOTOR1_TARGET_COUNTS 0L
#elif defined(MOTOR_PID_TEST_ZERO_TARGET)
#undef MOTOR2_TARGET_COUNTS
#define MOTOR2_TARGET_COUNTS 0L
#elif defined(MOTOR_PID_TEST_SETUP)
#undef MOTOR2_ENCODER_SIGN
#define MOTOR2_ENCODER_SIGN     0
#endif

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
static uint8 left_dir_level = GPIO_HIGH;
static uint8 right_dir_level = GPIO_HIGH;
static uint32 left_pwm;
static uint32 right_pwm;

static struct
{
    char status[8];
    long target1;
    long target2;
    long delta1;
    long delta2;
    long speed1;
    long speed2;
    long raw1;
    long raw2;
    unsigned int duty1;
    unsigned int duty2;
    unsigned int fault;
} last_report;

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
        assert(left_dir_level == GPIO_LOW && right_dir_level == GPIO_LOW);
        assert(left_pwm == 0 && right_pwm == 0);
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
        if (pin == IO_P76)
        {
            left_dir_level = level;
        }
        else if (pin == IO_P77)
        {
            right_dir_level = level;
        }
        else
        {
            assert(pin == IO_P52 && level == GPIO_HIGH);
        }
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

void motor_pwm_init_stopped(void)
{
    pwm_configured = 3;
}

void motor_pwm_write(uint16 left, uint16 right)
{
    assert(left <= MOTOR_MAX_DUTY && right <= MOTOR_MAX_DUTY);
    left_pwm = left;
    right_pwm = right;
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
    assert(timer == TIM0_PIT && period_ms == 1);
    timer_callback = callback;
}

void debug_init(void)
{
    IP2 |= 0x80;
    IP2H |= 0x80;
    usb_initialized = 1;
}

/* Model the board's 64-byte bulk IN endpoint and the observed 4096-byte
 * Windows read request. Receive complete lines only after an actual delivery. */
static uint8 pending_usb[4096];
static size_t pending_used;
static char receive_line[144];
static size_t receive_used;
static char last_line[sizeof(receive_line)];
static unsigned received_reports;
static unsigned buffer_calls;

static void receive_report(const char *line)
{
    assert(sscanf(line, "%7s target=%ld,%ld delta=%ld,%ld speed=%ld,%ld raw=%ld,%ld duty=%u,%u fault=%u",
                  last_report.status, &last_report.target1, &last_report.target2,
                  &last_report.delta1, &last_report.delta2, &last_report.speed1, &last_report.speed2,
                  &last_report.raw1, &last_report.raw2, &last_report.duty1, &last_report.duty2,
                  &last_report.fault) == 12);
    /* All pairs on the wire follow H1/right then H2/left, including targets and PWM. */
    assert(last_report.target1 == MOTOR2_TARGET_COUNTS && last_report.target2 == MOTOR1_TARGET_COUNTS);
    assert(last_report.duty1 == right_pwm && last_report.duty2 == left_pwm);
    assert(receive_used >= 2 && line[receive_used - 2] == '\r' && line[receive_used - 1] == '\n');
    memcpy(last_line, line, receive_used + 1);
    ++received_reports;
}

uint16 usb_cdc_write_buffer(const uint8 *buffer, uint16 length)
{
    size_t i;
    ++buffer_calls;
    while (length) {
        size_t n = length < 64U ? length : 64U;
        assert(pending_used + n <= sizeof(pending_usb));
        memcpy(pending_usb + pending_used, buffer, n);
        pending_used += n;
        buffer += n;
        length -= (uint16)n;
        if (n == 64U && pending_used < sizeof(pending_usb)) continue;
        for (i = 0; i < pending_used; ++i) {
            assert(receive_used + 1 < sizeof(receive_line));
            receive_line[receive_used++] = (char)pending_usb[i];
            if (pending_usb[i] == '\n') {
                receive_line[receive_used] = 0;
                receive_report(receive_line);
                receive_used = 0;
            }
        }
        pending_used = 0;
    }
    return 0;
}

uint16 usb_cdc_write_string(const char *line)
{
    return usb_cdc_write_buffer((const uint8 *)line, (uint16)strlen(line));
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

#if !defined(MOTOR_PID_TEST_SETUP) && !defined(MOTOR_PID_TEST_ZERO_TARGET) && !defined(MOTOR_PID_TEST_ZERO_LEFT)
static void start_test(void)
{
    unsigned i;
    tick(120, 0, 0, 0);
    tick(15, 1, 0, 0);
    assert(motor_state == MOTORS_STOPPED && !left_pwm && !right_pwm);
    for (i = 0; i < 15 && motor_state != MOTORS_RUNNING; ++i) tick(1, 1, 0, 0);
    assert(motor_state == MOTORS_RUNNING && !fault);
    {
        unsigned long right_at_rest = MOTOR2_FEEDFORWARD_DUTY + MOTOR_SPEED_KP_Q8 * MOTOR2_TARGET_COUNTS / 256L;
        unsigned long left_at_rest = MOTOR1_FEEDFORWARD_DUTY + MOTOR_SPEED_KP_Q8 * MOTOR1_TARGET_COUNTS / 256L;
        assert(right_pwm == (right_at_rest > MOTOR_MAX_DUTY ? MOTOR_MAX_DUTY : right_at_rest));
        assert(left_pwm == (left_at_rest > MOTOR_MAX_DUTY ? MOTOR_MAX_DUTY : left_at_rest));
    }
}

#ifndef MOTOR_PID_PARITY_TRACE
static void stop_test(void)
{
    tick(105, 0, 8 * MOTOR2_ENCODER_SIGN, 8 * MOTOR1_ENCODER_SIGN);
    tick(5, 1, 0, 0);
    assert(motor_state == MOTORS_STOPPED && !left_pwm && !right_pwm);
}

static void check_stall(unsigned expected)
{
    unsigned i;
    const int right_sign = MOTOR2_ENCODER_SIGN;
    const int left_sign = MOTOR1_ENCODER_SIGN;
    start_test();
    for (i = 0; i < 700; ++i) tick(1, 0, 2 * right_sign, 2 * left_sign);
    for (i = 0; i < 600; ++i) {
        /* The stopped right wheel chatters. The left wheel moves backward. */
        int right = (expected & 1) ? ((i % 2) ? -1 : 1) : 2;
        int left = (expected & 2) ? -2 : 2;
        tick(1, 0, right * right_sign, left * left_sign);
        if (i < 599) assert(motor_state == MOTORS_RUNNING && !fault);
    }
    assert(fault == expected && !right_pwm && !left_pwm);
    tick(250, 0, 0, 0);
    assert(strcmp(last_report.status, "FAULT") == 0 && last_report.fault == expected);
}
#endif
#endif

#ifdef MOTOR_PID_PARITY_TRACE
/* Drive real production button and timer callbacks with raw H1,H2 counts. */
int main(void)
{
    int right, left;
    if (setjmp(initialization_complete) == 0) firmware_main();
    tick(1200, 0, 0, 0);
    start_test();
    printf("%lu %lu %u\n", right_pwm, left_pwm, (unsigned)fault);
    while (scanf("%d %d", &right, &left) == 2)
    {
        tick(1, 0, right, left);
        printf("%lu %lu %u\n", right_pwm, left_pwm, (unsigned)fault);
    }
    return 0;
}
#else
int main(void)
{
    if (setjmp(initialization_complete) == 0) firmware_main();
    /* A button held through boot cannot arm or drive either motor. */
    char expected[sizeof(last_line)];
    unsigned previous_calls;
    tick(249, 1, 0, 0);
    assert(received_reports == 0);
    tick(1, 1, 0, 0);
    snprintf(expected, sizeof(expected),
             "%s target=%ld,%ld delta=0,0 speed=0,0 raw=0,0 duty=0,0 fault=0\r\n",
             CONTROL_CONFIGURED ? "STOP" : "SETUP", (long)MOTOR2_TARGET_COUNTS, (long)MOTOR1_TARGET_COUNTS);
    assert(received_reports == 1 && strcmp(last_line, expected) == 0);
    assert(!pending_used && !receive_used);
    if (strlen(expected) == 64U) assert(buffer_calls == 2);
    tick(1000, 1, 0, 0);
    assert(motor_state == MOTORS_STOPPED && !left_pwm && !right_pwm);
    previous_calls = buffer_calls;
    tick(250, 0, -2, 3);
    assert(received_reports == 6 && !pending_used && !receive_used);
    assert(strlen(last_line) > 64 && strlen(last_line) % 64 != 0);
    assert(buffer_calls == previous_calls + 1);
    assert(last_report.raw1 == -500 && last_report.raw2 == 750);
    assert(last_report.delta1 == (MOTOR2_ENCODER_SIGN < 0 ? 20 : -20));
    assert(last_report.delta2 == (MOTOR1_ENCODER_SIGN < 0 ? -30 : 30));
#if defined(MOTOR_PID_TEST_SETUP) || defined(MOTOR_PID_TEST_ZERO_TARGET) || defined(MOTOR_PID_TEST_ZERO_LEFT)
    tick(250, 1, 0, 0);
    assert(!left_pwm && !right_pwm && strcmp(last_report.status, "SETUP") == 0);
    puts("Disabled target/encoder setup, signed telemetry and physical counter wrap passed.");
#else
    start_test();
    assert(right_pwm <= MOTOR_MAX_DUTY && left_pwm <= MOTOR_MAX_DUTY);
    tick(105, 1, 8 * MOTOR2_ENCODER_SIGN, 8 * MOTOR1_ENCODER_SIGN);
    assert(motor_state == MOTORS_RUNNING);
    stop_test();
    check_stall(1); check_stall(2); check_stall(3);
    puts("P3.2 press, release and restart; bilateral mapping and 600-ms wheel faults passed.");
#endif
    return 0;
}
#endif
