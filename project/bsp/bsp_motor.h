#ifndef BSP_MOTOR_H
#define BSP_MOTOR_H

#include "bsp_config.h"

typedef enum
{
    BSP_MOTOR_LEFT = 0,
    BSP_MOTOR_RIGHT = 1,
    BSP_MOTOR_COUNT = 2
} bsp_motor_id_t;

typedef enum
{
    BSP_MOTOR_DIR_FORWARD = 0,
    BSP_MOTOR_DIR_REVERSE = 1
} bsp_motor_dir_t;

/* Initialize PWMB (9.6 kHz, 1:1 CCR mapping) and DIR pins; outputs stay LOW. */
void bsp_motor_init(void);

/* 5 ms non-blocking ramp & safe deadtime direction-switch state machine. */
void bsp_motor_tick_5ms(void);

/* Set target direction (preserves target_duty; ramps down -> 30 ms deadtime ->
 * flips DIR -> ramps back up automatically via bsp_motor_tick_5ms).
 */
void bsp_motor_set_dir(bsp_motor_id_t id, bsp_motor_dir_t dir);

/* Set target unsigned PWM duty (0..BSP_MOTOR_DUTY_MAX). */
void bsp_motor_set_duty(bsp_motor_id_t id, uint16 duty);

/* Unified signed interface for upper-layer PID: >0 fwd, <0 rev, 0 immediate stop. */
void bsp_motor_set_signed(bsp_motor_id_t id, int16 signed_duty);
void bsp_motor_set_both(int16 left_duty, int16 right_duty);

/* Immediate emergency stop (bypasses ramp, sets target & actual PWM to 0 now). */
void bsp_motor_stop(bsp_motor_id_t id);
void bsp_motor_stop_all(void);

/* Readback helpers (target duty/dir and actual hardware duty/dir). */
uint16 bsp_motor_get_target_duty(bsp_motor_id_t id);
uint16 bsp_motor_get_actual_duty(bsp_motor_id_t id);
bsp_motor_dir_t bsp_motor_get_dir(bsp_motor_id_t id);

#endif
