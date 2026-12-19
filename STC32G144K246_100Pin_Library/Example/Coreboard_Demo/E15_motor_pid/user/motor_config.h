#ifndef MOTOR_CONFIG_H
#define MOTOR_CONFIG_H

/* Forward encoder counts per 10 ms. Motor 1 drives the left wheel (H2/U8,
 * second raw field); motor 2 drives the right (H1/U9, first raw field).
 * Either target set to zero leaves both motors disabled. */
#define MOTOR1_TARGET_COUNTS    85L
#define MOTOR2_TARGET_COUNTS    85L

/* Turning each wheel forward by hand increases H2 (left) and decreases H1
 * (right). These signs normalize feedback only. Zero disables both motors. */
#define MOTOR1_ENCODER_SIGN     1
#define MOTOR2_ENCODER_SIGN     (-1)

/* Duty uses 0..10000. The Q8 gains act on speed error (counts/10 ms)
 * and position error (counts), respectively. */
#define MOTOR_MAX_DUTY           3000U
#define MOTOR1_FEEDFORWARD_DUTY  260U
#define MOTOR2_FEEDFORWARD_DUTY  100U
#define MOTOR_SPEED_KP_Q8        3400U
#define MOTOR_POSITION_KP_Q8     760U

#endif
