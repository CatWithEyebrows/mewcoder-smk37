/* SPDX-License-Identifier: GPL-3.0-only */
/* The host's flash (tests/mesh_host_prep.py, over hal/fm1_flash.h): host_nor (fm1_xip.h), NOR rules (an erase sets
 * 4 KB to FF, a program only clears bits). Every erase / program outside FL_RANGE_OK and every touch of the protected
 * areas counts in host_fl_bad: the test fails on it. */
#pragma once
#include <stdint.h>
#include "fm1_xip.h"
#include "fm1_flash_map.h"
#define RAMFN
#define RAMINL static inline
#define FL_FAR(fn) (fn)
static uint32_t host_fl_bad, host_fl_erases, host_fl_progs;
static int host_fl_ok(uint32_t off, uint32_t n)
{
    if (!(FL_GUARD(off, n) || FL_STOCKTAG_OK(off, n)) || FL_PROTECTED(off, n)) {
        host_fl_bad++;
        return 0;
    }
    return 1;
}
static uint32_t fl_jedec_ram(void) { return 0xEB6014u; }
static void fl_uid_ram(uint8_t *dst) { uint32_t i; for (i = 0; i < 16u; i++) dst[i] = (uint8_t)i; }
static uint32_t fl_status_ram(void) { return 0; }
static int fl_erase4k_ram(uint32_t off, uint32_t *took_us)
{
    uint32_t i;
    if (took_us)
        *took_us = 40000u;
    if ((off & 0xFFFu) || !host_fl_ok(off, 0x1000u))
        return -8;
    for (i = 0; i < 0x1000u; i++)
        host_nor[off + i] = 0xFFu;
    host_fl_erases++;
    return 0;
}
static int fl_prog_ram(uint32_t off, const uint8_t *src, uint32_t n, uint32_t *took_us)
{
    uint32_t i;
    if (took_us)
        *took_us = 500u;
    if (!host_fl_ok(off, n))
        return -8;
    for (i = 0; i < n; i++)
        host_nor[off + i] &= src[i];
    host_fl_progs++;
    return 0;
}
static int fl_read_ram(uint32_t off, uint8_t *dst, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        dst[i] = host_nor[(off + i) & 0xFFFFFu];
    return 0;
}
static void fl_plain_window_init(void) {}
static inline void fl_inval(uint32_t off, uint32_t len) { (void)off, (void)len; }
static inline uint32_t irq_save(void) { return 0; }
static inline void irq_restore(uint32_t f) { (void)f; }
static int fl_erase4k(uint32_t off, uint32_t *took_us) { return fl_erase4k_ram(off, took_us); }
static int fl_write(uint32_t off, const uint8_t *src_ram, uint32_t n)
{
    while (n) {
        uint32_t chunk = 256u - (off & 0xFFu);
        int rc;
        if (chunk > n)
            chunk = n;
        rc = fl_prog_ram(off, src_ram, chunk, 0);
        if (rc)
            return rc;
        off += chunk, src_ram += chunk, n -= chunk;
    }
    return 0;
}
static int fl_verify_xip(uint32_t off, const uint8_t *ref, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        if (host_nor[off + i] != ref[i])
            return -(int)(i + 1);
    return 0;
}
