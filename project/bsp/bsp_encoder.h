#ifndef BSP_ENCODER_H
#define BSP_ENCODER_H

#include "bsp_config.h"

typedef enum
{
    BSP_ENC_LEFT = 0,
    BSP_ENC_RIGHT = 1,
    BSP_ENC_COUNT = 2
} bsp_enc_id_t;

/* Compact dynamic state (constant pin/sign configs are resolved inline). */
typedef struct
{
    uint16 prev_raw;
    int16  delta;       /* Raw signed 20 ms pulse delta */
    int16  delta_filt;  /* Unbiased low-pass filtered delta (for upper PID) */
    int32  filt_q2;     /* Internal Q2 filter state (decays cleanly to 0) */
    int32  total;       /* Accumulated pulses: forward +, reverse - */
    uint8  ab_level;
    uint8  ab_seen_mask;
} bsp_encoder_state_t;

void bsp_encoder_init(void);
void bsp_encoder_poll_pins(void);
void bsp_encoder_sample_all(void);
void bsp_encoder_reset_all(void);

const bsp_encoder_state_t *bsp_encoder_get(bsp_enc_id_t id);

#endif
