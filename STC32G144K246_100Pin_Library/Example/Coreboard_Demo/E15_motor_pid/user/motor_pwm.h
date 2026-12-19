#ifndef MOTOR_PWM_H
#define MOTOR_PWM_H

void motor_pwm_init_stopped(void);
void motor_pwm_write(uint16 left_duty, uint16 right_duty);

#endif
