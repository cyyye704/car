#ifndef MOTOR_PID_H
#define MOTOR_PID_H

#define MOTOR_TRACK_GAIN_MAX_Q8 8192U
#define MOTOR_TRACK_LIMIT10     3500L

typedef struct
{
    unsigned short speed_kp_q8;
    unsigned short position_kp_q8;
    unsigned short feedforward_duty;
    unsigned short max_duty;
} motor_track_config_t;

/* Each tick is 1 ms. target is forward counts/10 ms, tick_delta is the
 * signed forward count from the 16-bit counter in this tick. error10 is
 * the per-wheel position error in tenths of a count. Pass advance=0 at
 * the first PWM command to set the reference at the current wheel position. */
unsigned short motor_track_step(long *error10, const motor_track_config_t *config,
                               long target, long tick_delta, unsigned char advance);

#endif
