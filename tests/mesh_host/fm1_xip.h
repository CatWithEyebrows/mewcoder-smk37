/* SPDX-License-Identifier: GPL-3.0-only */
/* The host's XIP window (tests/mesh_host_prep.py, over hal/fm1_xip.h): the flash is host_nor, a RAM image. */
#pragma once
#include <stdint.h>
#include "fm1_cc.h"
static uint8_t host_nor[0x100000] __attribute__((aligned(4096)));
static inline const uint8_t *fm1_xip_ptr(uint32_t off) { return host_nor + (off & 0xFFFFFu); }
static inline const uint8_t *fm1_opaque_ptr(const uint8_t *p) { return p; }
