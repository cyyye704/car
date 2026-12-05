#ifndef UART_CMD_H
#define UART_CMD_H

#include "bsp_config.h"

#define UART_CMD_DEFAULT_DUTY_PCT   30U
#define UART_CMD_LINE_MAX           32U

void uart_cmd_init(void);
void uart_cmd_poll(void);
void uart_cmd_exec_line(const char *line);

/* Lightweight sprintf-free formatting helpers (saves ~2 KB Flash in C251). */
char *fmt_str(char *dst, const char *s);
char *fmt_u16(char *dst, uint16 val);
char *fmt_i32_signed(char *dst, int32 val);
char *fmt_hex4(char *dst, uint8 val);

#endif
