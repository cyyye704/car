#include "motor_pid.h"

static long clamp(long value, long minimum, long maximum)
{
    if (value < minimum)
    {
        return minimum;
    }
    if (value > maximum)
    {
        return maximum;
    }
    return value;
}

void motor_pid_reset(motor_pid_state_t *state)
{
    state->integral_q8 = 0;
    state->previous_rpm = 0;
    state->has_previous_rpm = 0;
}

unsigned short motor_pid_step(motor_pid_state_t *state, const motor_pid_config_t *config,
                              long target_rpm, long measured_rpm)
{
    long error_rpm;
    long limit_q8;
    long output_q8;
    long increment_q8;
    long integral_q8;

    if (target_rpm <= 0)
    {
        motor_pid_reset(state);
        return 0;
    }

    target_rpm = clamp(target_rpm, 1, MOTOR_PID_RPM_MAX);
    measured_rpm = clamp(measured_rpm, -MOTOR_PID_RPM_MAX, MOTOR_PID_RPM_MAX);
    error_rpm = target_rpm - measured_rpm;
    limit_q8 = config->max_duty * MOTOR_PID_GAIN_SCALE;
    output_q8 = config->feedforward_duty * MOTOR_PID_GAIN_SCALE + config->kp_q8 * error_rpm;
    if (state->has_previous_rpm)
    {
        /* Differentiating measurement avoids a duty spike on a target change. */
        output_q8 -= config->kd_q8 * (measured_rpm - state->previous_rpm);
    }
    state->previous_rpm = measured_rpm;
    state->has_previous_rpm = 1;

    output_q8 += state->integral_q8;
    /* Allow integration to reach a limit and unwind from it. When saturated,
     * discard the portion of the increment that pushes farther past the limit.
     */
    increment_q8 = clamp(config->ki_q8 * error_rpm,
                         output_q8 > 0 ? -output_q8 : 0,
                         output_q8 < limit_q8 ? limit_q8 - output_q8 : 0);
    integral_q8 = clamp(state->integral_q8 + increment_q8, -limit_q8, limit_q8);
    output_q8 += integral_q8 - state->integral_q8;
    state->integral_q8 = integral_q8;
    return (unsigned short)(clamp(output_q8, 0, limit_q8) / MOTOR_PID_GAIN_SCALE);
}
