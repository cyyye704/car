#ifndef MOTOR_PID_H
#define MOTOR_PID_H

#define MOTOR_PID_GAIN_SCALE  256L
#define MOTOR_PID_GAIN_MAX_Q8 8192U
#define MOTOR_PID_RPM_MAX     60000L

typedef struct
{
    /* Gains are nonnegative Q8 duty units per RPM. Scale Ki by the fixed
     * sample period in seconds and divide Kd by that period before encoding.
     * Each gain must be <= MOTOR_PID_GAIN_MAX_Q8.
     */
    unsigned short kp_q8;
    unsigned short ki_q8;
    unsigned short kd_q8;
    /* Duty is in units of 0.01%. Require 0 <= feedforward <= max <= 10000. */
    unsigned short feedforward_duty;
    unsigned short max_duty;
} motor_pid_config_t;

typedef struct
{
    long integral_q8;
    long previous_rpm;
    unsigned char has_previous_rpm;
} motor_pid_state_t;

void motor_pid_reset(motor_pid_state_t *state);
/* Use one state per motor and call at a fixed period. Positive measured RPM
 * is the commanded direction. A nonpositive target clears the state.
 */
unsigned short motor_pid_step(motor_pid_state_t *state, const motor_pid_config_t *config,
                              long target_rpm, long measured_rpm);

#endif
