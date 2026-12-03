/* SPDX-License-Identifier: GPL-3.0-only */
/* The host's LCD (tests/mesh_host_prep.py puts it over hal/fm1_lcd_hw.h): an ST7789 that keeps what is drawn in
 * host_screen (RGB565, as the panel shows it), read back by tests/mesh_ui_test.c. CASET / RASET / RAMWR only. */
#pragma once
#include <stdint.h>
#include "fm1_cc.h"
static uint16_t host_screen[240 * 240];
static uint8_t host_lcd_cmd;
static uint32_t host_lcd_x0, host_lcd_x1, host_lcd_y0, host_lcd_y1, host_lcd_x, host_lcd_y, host_lcd_bad;
static uint32_t fm1_lcd_timeouts;
static uint8_t fm1_lcd_cur_baud = 4u;
FM1_INLINE void fm1_lcd_backlight_on(void) {}
FM1_INLINE void fm1_lcd_hw_init(void) {}
FM1_INLINE void fm1_lcd_baud(uint32_t b) { fm1_lcd_cur_baud = (uint8_t)b; }
static void fm1_lcd_wait(void) {}
FM1_INLINE void fm1_lcd_deselect(void) {}
FM1_INLINE void fm1_lcd_send_cmd(uint8_t c)
{
    host_lcd_cmd = c;
    if (c == 0x2Cu)
        host_lcd_x = host_lcd_x0, host_lcd_y = host_lcd_y0;
}
FM1_INLINE void fm1_lcd_send_data(const void *p, uint32_t n)
{
    const uint8_t *b = p;
    uint32_t i;
    if (host_lcd_cmd == 0x2Au && n >= 4u) {
        host_lcd_x0 = (uint32_t)b[0] << 8 | b[1], host_lcd_x1 = (uint32_t)b[2] << 8 | b[3];
        if (host_lcd_x1 >= 240u || host_lcd_x0 > host_lcd_x1)
            host_lcd_bad++;
    } else if (host_lcd_cmd == 0x2Bu && n >= 4u) {
        host_lcd_y0 = (uint32_t)b[0] << 8 | b[1], host_lcd_y1 = (uint32_t)b[2] << 8 | b[3];
        if (host_lcd_y1 >= 240u || host_lcd_y0 > host_lcd_y1)
            host_lcd_bad++;
    } else if (host_lcd_cmd == 0x2Cu) {                     /* (a RAMWR may come in several transfers) */
        for (i = 0; i + 1u < n; i += 2u) {
            if (host_lcd_y <= host_lcd_y1 && host_lcd_x < 240u && host_lcd_y < 240u)
                host_screen[host_lcd_y * 240u + host_lcd_x] = (uint16_t)(b[i] << 8 | b[i + 1u]);
            else
                host_lcd_bad++;
            if (++host_lcd_x > host_lcd_x1)
                host_lcd_x = host_lcd_x0, host_lcd_y++;
        }
    }
}
#if BOARD_SMK37
FM1_INLINE void fm1_padled_send(const void *p, uint32_t n) { (void)p, (void)n; }
FM1_INLINE void fm1_padled_done(void) {}
#endif
