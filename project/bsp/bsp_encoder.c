#include "bsp_encoder.h"

static bsp_encoder_state_t encoders[BSP_ENC_COUNT];

static uint16 read_hw_counter(encoder_index_enum encoder)
{
    vuint8 far *cntr = (vuint8 far *)PWMX_CNTR_ADDR[encoder];
    uint8 high;
    uint8 low;

    do
    {
        high = cntr[0];
        low = cntr[1];
    } while (high != cntr[0]);

    return (uint16)(((uint16)high << 8) | low);
}

static void init_hw_quad(encoder_index_enum encoder,
                         encoder_channel_enum ch1_pin,
                         encoder_channel_enum ch2_pin)
{
    vuint8 far *cntr;
    uint8 ch1_shift = (uint8)(((ch1_pin >> 11) & 0x03U) * 2U);
    uint8 ch2_shift = (uint8)(((ch2_pin >> 11) & 0x03U) * 2U);
    uint8 ccmr_val = (uint8)((BSP_ENC_INPUT_FILTER & 0xF0U) | 0x01U);

    gpio_init((gpio_pin_enum)(ch1_pin & 0xFFU), GPI, GPIO_HIGH, GPI_PULL_UP);
    gpio_init((gpio_pin_enum)(ch2_pin & 0xFFU), GPI, GPIO_HIGH, GPI_PULL_UP);

    PWMX_CR1(ch1_pin) = 0x00U;
    PWMX_CCERX(ch1_pin) = 0x00U;
    PWMX_CCERX(ch2_pin) = 0x00U;

    PWMX_PS(ch1_pin) = (uint8)((PWMX_PS(ch1_pin) & ~(0x03U << ch1_shift)) |
                               (((ch1_pin >> 8) & 0x03U) << ch1_shift));
    PWMX_PS(ch2_pin) = (uint8)((PWMX_PS(ch2_pin) & ~(0x03U << ch2_shift)) |
                               (((ch2_pin >> 8) & 0x03U) << ch2_shift));

    PWMX_ARRH(ch1_pin) = 0xFFU;
    PWMX_ARRL(ch1_pin) = 0xFFU;
    PWMX_PSCRH(ch1_pin) = 0x00U;
    PWMX_PSCRL(ch1_pin) = 0x00U;
    PWMX_SMCR(ch1_pin) = 0x03U;

    PWMX_CCMRX(ch1_pin) = ccmr_val;
    PWMX_CCMRX(ch2_pin) = ccmr_val;

    cntr = (vuint8 far *)PWMX_CNTR_ADDR[encoder];
    cntr[0] = 0x00U;
    cntr[1] = 0x00U;

    PWMX_CR1(ch1_pin) = 0x01U;
}

static void poll_one(bsp_encoder_state_t *s, gpio_pin_enum pin_a, gpio_pin_enum pin_b)
{
    uint8 ab = (uint8)(((gpio_get_level(pin_a) ? 1U : 0U) << 1) |
                        (gpio_get_level(pin_b) ? 1U : 0U));
    s->ab_level = ab;
    s->ab_seen_mask |= (uint8)(1U << ab);
}

/* Symmetric round-away-from-zero shift ensures filter state decays to exact 0. */
static int32 div4_round_sym(int32 v)
{
    if (v >= 0)
    {
        return (v + 3L) >> 2;
    }
    return -((-v + 3L) >> 2);
}

static void sample_one(bsp_encoder_state_t *s, encoder_index_enum enc, int8 sign)
{
    uint16 raw = read_hw_counter(enc);
    uint16 diff = (uint16)(raw - s->prev_raw);
    int32 d = (diff >= 0x8000U) ? ((int32)diff - 65536L) : (int32)diff;
    int32 fq2;

    if (sign < 0)
    {
        d = -d;
    }

    s->prev_raw = raw;
    s->delta = (int16)d;
    s->total += d;

    /* Unbiased Q2 IIR filter (alpha = 1/4): converges to exact 0 when d == 0. */
    fq2 = s->filt_q2 + (d << 2) - div4_round_sym(s->filt_q2);
    s->filt_q2 = fq2;
    s->delta_filt = (int16)((fq2 >= 0) ? ((fq2 + 2L) >> 2) : -((-fq2 + 2L) >> 2));
}

void bsp_encoder_init(void)
{
    uint8 i;

    init_hw_quad(BSP_ENC1_INDEX, BSP_ENC1_CH1_PIN, BSP_ENC1_CH2_PIN);
    init_hw_quad(BSP_ENC2_INDEX, BSP_ENC2_CH1_PIN, BSP_ENC2_CH2_PIN);

    for (i = 0; i < BSP_ENC_COUNT; ++i)
    {
        encoders[i].delta = 0;
        encoders[i].delta_filt = 0;
        encoders[i].filt_q2 = 0;
        encoders[i].total = 0;
        encoders[i].ab_level = 0;
        encoders[i].ab_seen_mask = 0;
    }
    encoders[BSP_ENC_LEFT].prev_raw = read_hw_counter(BSP_ENC1_INDEX);
    encoders[BSP_ENC_RIGHT].prev_raw = read_hw_counter(BSP_ENC2_INDEX);
    bsp_encoder_poll_pins();
}

void bsp_encoder_poll_pins(void)
{
    poll_one(&encoders[BSP_ENC_LEFT], BSP_ENC1_GPIO_A, BSP_ENC1_GPIO_B);
    poll_one(&encoders[BSP_ENC_RIGHT], BSP_ENC2_GPIO_A, BSP_ENC2_GPIO_B);
}

void bsp_encoder_sample_all(void)
{
    sample_one(&encoders[BSP_ENC_LEFT], BSP_ENC1_INDEX, BSP_ENC1_SIGN);
    sample_one(&encoders[BSP_ENC_RIGHT], BSP_ENC2_INDEX, BSP_ENC2_SIGN);
}

void bsp_encoder_reset_all(void)
{
    uint8 i;

    for (i = 0; i < BSP_ENC_COUNT; ++i)
    {
        encoders[i].total = 0;
        encoders[i].delta = 0;
        encoders[i].delta_filt = 0;
        encoders[i].filt_q2 = 0;
        encoders[i].ab_seen_mask = (uint8)(1U << encoders[i].ab_level);
    }
}

const bsp_encoder_state_t *bsp_encoder_get(bsp_enc_id_t id)
{
    return (id < BSP_ENC_COUNT) ? &encoders[id] : &encoders[BSP_ENC_LEFT];
}
