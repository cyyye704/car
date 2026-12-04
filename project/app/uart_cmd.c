#include "uart_cmd.h"
#include "bsp_motor.h"
#include "bsp_encoder.h"
#include "bsp_uart_dma.h"

static char cmd_buf[UART_CMD_LINE_MAX];
static uint8 cmd_len = 0;
static uint8 cmd_overflow = 0;

char *fmt_str(char *dst, const char *s)
{
    while (*s != '\0')
    {
        *dst++ = *s++;
    }
    return dst;
}

char *fmt_u16(char *dst, uint16 val)
{
    char tmp[5];
    uint8 n = 0;

    if (val == 0)
    {
        *dst++ = '0';
        return dst;
    }
    while (val != 0)
    {
        tmp[n++] = (char)('0' + (val % 10U));
        val /= 10U;
    }
    while (n != 0)
    {
        *dst++ = tmp[--n];
    }
    return dst;
}

char *fmt_i32_signed(char *dst, int32 val)
{
    char tmp[10];
    uint32 u;
    uint8 n = 0;

    if (val < 0)
    {
        *dst++ = '-';
        u = (uint32)(-(val + 1L)) + 1UL;
    }
    else
    {
        *dst++ = '+';
        u = (uint32)val;
    }
    if (u == 0)
    {
        *dst++ = '0';
        return dst;
    }
    while (u != 0)
    {
        tmp[n++] = (char)('0' + (uint8)(u % 10UL));
        u /= 10UL;
    }
    while (n != 0)
    {
        *dst++ = tmp[--n];
    }
    return dst;
}

char *fmt_hex4(char *dst, uint8 val)
{
    uint8 nib = (uint8)(val & 0x0FU);
    *dst++ = (nib < 10U) ? (char)('0' + nib) : (char)('A' + nib - 10U);
    return dst;
}

static char to_lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static const char *skip_ws(const char *p)
{
    while (*p == ' ' || *p == '\t')
    {
        ++p;
    }
    return p;
}

static uint8 match_kw(const char *p, const char *kw, const char **rest)
{
    while (*kw != '\0')
    {
        if (to_lower(*p) != *kw)
        {
            return 0;
        }
        ++p;
        ++kw;
    }
    if (*p != '\0' && *p != ' ' && *p != '\t')
    {
        return 0;
    }
    *rest = skip_ws(p);
    return 1;
}

/* Parse unsigned percentage 0..100; advances *next past trailing spaces. */
static uint8 parse_pct(const char *p, uint16 *out_pct, const char **next)
{
    uint16 v = 0;
    uint8 digits = 0;

    while (*p >= '0' && *p <= '9')
    {
        v = (uint16)(v * 10U + (uint16)(*p - '0'));
        if (v > 100U)
        {
            return 0;
        }
        ++p;
        ++digits;
    }
    if (digits == 0 || (*p != '\0' && *p != ' ' && *p != '\t'))
    {
        return 0;
    }
    *out_pct = v;
    *next = skip_ws(p);
    return 1;
}

static void handle_pwm(const char *args)
{
    char out[32];
    char *w = out;
    char target = to_lower(*args);
    uint16 pct1;
    uint16 pct2;
    const char *rest;

    /* Form 1: "pwm <0-100> <0-100>" (dual-wheel differential shortcut) */
    if (*args >= '0' && *args <= '9')
    {
        if (!parse_pct(args, &pct1, &rest) || !parse_pct(rest, &pct2, &rest) || *rest != '\0')
        {
            bsp_uart_dma_write_string("ERR: pwm\r\n");
            return;
        }
        bsp_motor_set_duty(BSP_MOTOR_LEFT, (uint16)(pct1 * 100U));
        bsp_motor_set_duty(BSP_MOTOR_RIGHT, (uint16)(pct2 * 100U));
        w = fmt_str(w, "OK: PWM ");
        w = fmt_u16(w, pct1);
        *w++ = ',';
        w = fmt_u16(w, pct2);
        w = fmt_str(w, "%\r\n");
        bsp_uart_dma_write((const uint8 *)out, (uint16)(w - out));
        return;
    }

    /* Form 2: "pwm <l|r|b> <0-100>" */
    if ((target != 'l' && target != 'r' && target != 'b') ||
        (args[1] != ' ' && args[1] != '\t'))
    {
        bsp_uart_dma_write_string("ERR: pwm\r\n");
        return;
    }
    rest = skip_ws(args + 1);
    if (!parse_pct(rest, &pct1, &rest) || *rest != '\0')
    {
        bsp_uart_dma_write_string("ERR: pwm 0..100\r\n");
        return;
    }

    if (target != 'r')
    {
        bsp_motor_set_duty(BSP_MOTOR_LEFT, (uint16)(pct1 * 100U));
    }
    if (target != 'l')
    {
        bsp_motor_set_duty(BSP_MOTOR_RIGHT, (uint16)(pct1 * 100U));
    }

    w = fmt_str(w, "OK: PWM ");
    *w++ = (char)(target - ('a' - 'A'));
    *w++ = '=';
    w = fmt_u16(w, pct1);
    w = fmt_str(w, "%\r\n");
    bsp_uart_dma_write((const uint8 *)out, (uint16)(w - out));
}

static void handle_dir(const char *args)
{
    char out[24];
    char *w = out;
    char target = to_lower(*args);
    const char *p;
    bsp_motor_dir_t dir;

    if (target != 'l' && target != 'r' && target != 'b')
    {
        bsp_uart_dma_write_string("ERR: dir\r\n");
        return;
    }
    p = skip_ws(args + 1);
    if ((*p != '0' && *p != '1') || *skip_ws(p + 1) != '\0')
    {
        bsp_uart_dma_write_string("ERR: dir 1/0\r\n");
        return;
    }

    dir = (*p == '1') ? BSP_MOTOR_DIR_FORWARD : BSP_MOTOR_DIR_REVERSE;
    if (target != 'r')
    {
        bsp_motor_set_dir(BSP_MOTOR_LEFT, dir);
    }
    if (target != 'l')
    {
        bsp_motor_set_dir(BSP_MOTOR_RIGHT, dir);
    }

    w = fmt_str(w, "OK: DIR ");
    *w++ = (char)(target - ('a' - 'A'));
    *w++ = '=';
    w = fmt_str(w, (dir == BSP_MOTOR_DIR_FORWARD) ? "FWD\r\n" : "REV\r\n");
    bsp_uart_dma_write((const uint8 *)out, (uint16)(w - out));
}

void uart_cmd_init(void)
{
    cmd_len = 0;
    cmd_overflow = 0;
}

void uart_cmd_exec_line(const char *line)
{
    const char *p;
    const char *args;

    if (line == NULL)
    {
        return;
    }
    p = skip_ws(line);
    if (*p == '\0')
    {
        return;
    }

    if (match_kw(p, "start", &args) && *args == '\0')
    {
        uint16 d = (uint16)(UART_CMD_DEFAULT_DUTY_PCT * 100U);
        bsp_motor_set_duty(BSP_MOTOR_LEFT, d);
        bsp_motor_set_duty(BSP_MOTOR_RIGHT, d);
        bsp_uart_dma_write_string("OK: START 30%\r\n");
    }
    else if ((match_kw(p, "stop", &args) || match_kw(p, "s", &args)) && *args == '\0')
    {
        bsp_motor_stop_all();
        bsp_uart_dma_write_string("OK: STOP\r\n");
    }
    else if (match_kw(p, "pwm", &args))
    {
        handle_pwm(args);
    }
    else if (match_kw(p, "dir", &args))
    {
        handle_dir(args);
    }
    else if (match_kw(p, "zero", &args) && *args == '\0')
    {
        bsp_encoder_reset_all();
        bsp_uart_dma_write_string("OK: ZERO\r\n");
    }
    else if (match_kw(p, "help", &args) && *args == '\0')
    {
        bsp_uart_dma_write_string(
            "CMDS: start | stop(s) | pwm <l|r|b> <0-100> | pwm <L> <R> | dir <l|r|b><1|0> | zero\r\n");
    }
    else
    {
        bsp_uart_dma_write_string("ERR: cmd\r\n");
    }
}

void uart_cmd_poll(void)
{
    uint8 ch;

    while (bsp_uart_dma_read_byte(&ch))
    {
        if (ch == '\r' || ch == '\n')
        {
            if (cmd_overflow)
            {
                cmd_overflow = 0;
                cmd_len = 0;
                bsp_uart_dma_write_string("ERR: len\r\n");
            }
            else if (cmd_len > 0)
            {
                cmd_buf[cmd_len] = '\0';
                cmd_len = 0;
                uart_cmd_exec_line(cmd_buf);
            }
        }
        else if (!cmd_overflow)
        {
            if (cmd_len < (UART_CMD_LINE_MAX - 1U))
            {
                cmd_buf[cmd_len++] = (char)ch;
            }
            else
            {
                cmd_overflow = 1;
            }
        }
    }
}
