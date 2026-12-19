#ifndef MOTOR_PID_HOST_HEADFILE_H
#define MOTOR_PID_HOST_HEADFILE_H

#include <stdio.h>

/* Keil types and peripheral calls used by E15 main.c. */
#define far
typedef unsigned char uint8;
typedef unsigned short uint16;
typedef unsigned long uint32;
typedef signed long int32;
typedef volatile uint8 vuint8;
typedef void (*callback_function)(void);

enum {
    IO_P32 = 0x42, IO_P40 = 0x50, IO_P42 = 0x52, IO_P52 = 0x62,
    IO_P60 = 0x70, IO_P62 = 0x72,
    IO_P74 = 0x84, IO_P75, IO_P76, IO_P77,
    PWMB_CH1_P74 = 0x2384, PWMB_CH2_P75 = 0x2b85,
    GPIO_LOW = 0, GPIO_HIGH = 1, GPI = 0, GPO = 1,
    GPI_PULL_UP = 3, GPO_PUSH_PULL = 0x10,
    TIM0_PIT = 0, TIMER0_IRQn = 1
};

typedef enum { PWMA_ENCODER = 0, PWMC_ENCODER = 2 } encoder_index_enum;
typedef enum {
    PWMA_ENCODER_CH1P_P60 = 0x70, PWMA_ENCODER_CH2P_P62 = 0x72,
    PWMC_ENCODER_CH1P_P40 = 0x8250, PWMC_ENCODER_CH2P_P42 = 0x8252
} encoder_channel_enum;

#define PWM_DUTY_MAX 10000U
#define SYSTEM_CLOCK_96M 96000000UL
extern vuint8 *const PWMX_CNTR_ADDR[];
extern uint8 IP2;
extern uint8 IP2H;

void clock_init(uint32 clock);
void interrupt_global_disable(void);
void interrupt_global_enable(void);
void interrupt_set_priority(int irq, uint8 priority);
void gpio_init(int pin, int direction, uint8 level, int mode);
uint8 gpio_get_level(int pin);
void gpio_set_level(int pin, uint8 level);
void pwm_init(int pin, uint32 frequency, uint32 duty);
void pwm_set_duty(int pin, uint32 duty);
void encoder_quad_init(encoder_index_enum encoder, encoder_channel_enum channel_a,
                       encoder_channel_enum channel_b);
void pit_ms_init(int timer, uint32 period_ms, callback_function callback);
void debug_init(void);
uint16 usb_cdc_write_buffer(const uint8 *buffer, uint16 length);
uint16 usb_cdc_write_string(const char *line);

#endif
