#include "motor_pid.h"

unsigned short motor_track_step(long *error10, const motor_track_config_t *config,
                               long target, long tick_delta, unsigned char advance)
{
    long speed_error, position_q8, correction, command;
    unsigned long magnitude, limit;

    if (target <= 0)
    {
        *error10 = 0;
        return 0;
    }
    /* target <= 16000 and signed 1 ms encoder delta is within +/-32768. */
    speed_error = target - 10L * tick_delta;
    if (advance)
    {
        *error10 += speed_error;
        if (*error10 > MOTOR_TRACK_LIMIT10) *error10 = MOTOR_TRACK_LIMIT10;
        if (*error10 < -MOTOR_TRACK_LIMIT10) *error10 = -MOTOR_TRACK_LIMIT10;
    }
    else
    {
        *error10 = 0;
    }

    /* The product fits in 32 unsigned bits even at the maximum gain.
     * Beyond the greatest opposing position term plus full duty range the
     * result can only select the same rail. Limit before signing. */
    magnitude = (unsigned long)(speed_error < 0 ? -speed_error : speed_error) *
                config->speed_kp_q8;
    limit = (unsigned long)MOTOR_TRACK_GAIN_MAX_Q8 * MOTOR_TRACK_LIMIT10 / 10UL +
            (unsigned long)config->max_duty * 256UL;
    if (magnitude > limit) magnitude = limit;
    position_q8 = ((long)config->position_kp_q8 * *error10) / 10L;
    correction = (speed_error < 0 ? -(long)magnitude : (long)magnitude) + position_q8;
    command = (long)config->feedforward_duty + correction / 256L;
    if (command < 0) return 0;
    if (command > config->max_duty) return config->max_duty;
    return (unsigned short)command;
}
