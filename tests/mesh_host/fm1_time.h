/* SPDX-License-Identifier: GPL-3.0-only */
/* The host's clock (tests/mesh_host_prep.py, over hal/fm1_time.h): host_ticks, 24 a microsecond, moved by the test
 * (a delay moves it too, so a wait always ends). */
#pragma once
#include <stdint.h>
#define FM1_TICKS_PER_US 24u
static uint32_t host_ticks;
static inline void fm1_time_init(void) {}
static inline uint32_t fm1_ticks(void) { return host_ticks; }
static inline uint32_t fm1_ticks_inl(void) { return host_ticks; }
static inline uint32_t fm1_micros(void) { return host_ticks / FM1_TICKS_PER_US; }
static inline void fm1_delay_us(uint32_t us) { host_ticks += us * FM1_TICKS_PER_US; }
static inline void fm1_delay_ms(uint32_t ms) { host_ticks += ms * 1000u * FM1_TICKS_PER_US; }
