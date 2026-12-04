#include <assert.h>
#include <stdio.h>

#include "motor_pid.h"

static void test_independent_feedback(void)
{
    const motor_pid_config_t config = { 512, 0, 0, 500, 3000 };
    motor_pid_state_t first;
    motor_pid_state_t second;

    motor_pid_reset(&first);
    motor_pid_reset(&second);
    assert(motor_pid_step(&first, &config, 400, 200) == 900);
    assert(motor_pid_step(&second, &config, 400, 600) == 100);
    assert(motor_pid_step(&first, &config, 400, 400) == 500);
    assert(motor_pid_step(&second, &config, 400, 800) == 0);
}

static void test_fractional_integration_and_reset(void)
{
    const motor_pid_config_t config = { 0, 128, 0, 0, 100 };
    motor_pid_state_t state;

    motor_pid_reset(&state);
    assert(motor_pid_step(&state, &config, 100, 99) == 0);
    assert(motor_pid_step(&state, &config, 100, 99) == 1);
    assert(motor_pid_step(&state, &config, 100, 99) == 1);
    assert(motor_pid_step(&state, &config, 100, 101) == 1);
    assert(motor_pid_step(&state, &config, 0, 0) == 0);
    assert(motor_pid_step(&state, &config, 100, 99) == 0);
}

static void test_integral_windup_limits(void)
{
    const motor_pid_config_t config = { 0, 256, 0, 50, 100 };
    motor_pid_state_t state;
    int sample;

    motor_pid_reset(&state);
    for (sample = 0; sample < 50; ++sample)
    {
        assert(motor_pid_step(&state, &config, 100, 40) == 100);
    }
    assert(motor_pid_step(&state, &config, 100, 101) == 99);
    for (sample = 0; sample < 50; ++sample)
    {
        assert(motor_pid_step(&state, &config, 100, 300) == 0);
    }
    assert(motor_pid_step(&state, &config, 100, 99) == 1);
}

static void test_derivative_on_measurement(void)
{
    const motor_pid_config_t config = { 0, 0, 256, 500, 1000 };
    motor_pid_state_t state;

    motor_pid_reset(&state);
    assert(motor_pid_step(&state, &config, 100, 100) == 500);
    assert(motor_pid_step(&state, &config, 200, 100) == 500);
    assert(motor_pid_step(&state, &config, 200, 150) == 450);
    assert(motor_pid_step(&state, &config, 200, 100) == 550);
    motor_pid_reset(&state);
    assert(motor_pid_step(&state, &config, 200, 300) == 500);
}

static void test_extreme_speed_and_gains(void)
{
    const motor_pid_config_t config = { MOTOR_PID_GAIN_MAX_Q8, MOTOR_PID_GAIN_MAX_Q8,
                                        MOTOR_PID_GAIN_MAX_Q8, 10000, 10000 };
    motor_pid_state_t state;

    motor_pid_reset(&state);
    assert(motor_pid_step(&state, &config, 100000L, 100000L) == 10000);
    assert(motor_pid_step(&state, &config, 100000L, -100000L) == 10000);
    assert(motor_pid_step(&state, &config, 1, 100000L) == 0);
}

int main(void)
{
    test_independent_feedback();
    test_fractional_integration_and_reset();
    test_integral_windup_limits();
    test_derivative_on_measurement();
    test_extreme_speed_and_gains();
    puts("5 motor PID host tests passed.");
    return 0;
}
