#ifndef MOTOR_CONFIG_H
#define MOTOR_CONFIG_H

/* Common speed of the shaft used to calibrate counts per revolution. Zero
 * leaves the motors disabled while USB reports the raw encoder counts. */
#define TARGET_RPM              0L
#define MOTOR1_COUNTS_PER_REV   2048UL
#define MOTOR2_COUNTS_PER_REV   4258UL

/* After turning each wheel forward by hand, set its sign to +1 if the
 * raw count rises or -1 if it falls. Zero keeps both motors disabled. */
#define MOTOR1_ENCODER_SIGN     0
#define MOTOR2_ENCODER_SIGN     1

/* Duty uses 0..10000. Gains are Q8 and use a 20 ms control period. */
#define MOTOR_MAX_DUTY          3000U
#define MOTOR_FEEDFORWARD_DUTY  1500U
#define MOTOR_KP_Q8             128U
#define MOTOR_KI_Q8             8U
#define MOTOR_KD_Q8             0U

#endif
