#include <assert.h>
#include <stdio.h>
#include "motor_pid.h"

/* Compute an independent, wide reference for the measured 1-ms tracking law. */
static unsigned short reference(long *error10, const motor_track_config_t *cfg,
                                long target, long delta, unsigned char advance)
{
    long long command;
    if (target <= 0) { *error10 = 0; return 0; }
    if (advance) {
        *error10 += target - 10L * delta;
        if (*error10 > 3500) *error10 = 3500;
        if (*error10 < -3500) *error10 = -3500;
    }
    command = cfg->feedforward_duty +
              ((long long)cfg->speed_kp_q8 * (target - 10L * delta) +
               (long long)cfg->position_kp_q8 * (*error10) / 10) / 256;
    if (command < 0) return 0;
    if (command > cfg->max_duty) return cfg->max_duty;
    return (unsigned short)command;
}

int main(void)
{
    const unsigned short gains[] = {0, 1, 256, 3400, 8192};
    const long deltas[] = {-32768, -101, -1, 0, 8, 9, 15, 900, 32767, 32768};
    const long positions[] = {-3500, -913, -1, 0, 9, 3500};
    motor_track_config_t cfg = {0, 0, 260, 3000};
    unsigned i, j, d, e, advance;
    for (i=0; i<sizeof(gains)/sizeof(gains[0]); ++i)
        for (j=0; j<sizeof(gains)/sizeof(gains[0]); ++j)
            for (d=0; d<sizeof(deltas)/sizeof(deltas[0]); ++d)
                for (e=0; e<sizeof(positions)/sizeof(positions[0]); ++e)
                    for (advance=0; advance<2; ++advance) {
                        long actual = advance ? positions[e] : 0;
                        long expected = actual;
                        cfg.speed_kp_q8 = gains[i]; cfg.position_kp_q8 = gains[j];
                        assert(motor_track_step(&actual,&cfg,85,deltas[d],(unsigned char)advance) ==
                               reference(&expected,&cfg,85,deltas[d],(unsigned char)advance));
                        assert(actual == expected);
                    }
    puts("1-ms position tracking, signed fractional correction, capped PWM and Q8 extrema passed.");
    return 0;
}
