/* SPDX-License-Identifier: GPL-3.0-only */
/* Mewcoder Mesh: the KORG-35 filter (hq-insert-build.md §4b), fixed point, one step a sample.
 * The model (the float reference with the full Newton solve: smk37-devtools/proto/korg35proto.c): a 2-pole Sallen-Key,
 * normalised R1 1, R2 3, C1 1, C2 1/3 (C1 = 3 C2): small-signal s^2 + (7/3 - K) s + 1, K = k1 k2. The gain stage k1
 * (1 + 270k / 4.7k) has back-to-back diodes across its feedback resistor (the forward path): its gain falls towards
 * unity with level, so the whole output distorts, more with level, and the self-oscillation limits itself.
 *   LP: the input through R1.  HP (the MS-20's): R1 to ground, the input into C2's lifted end: s (s + 4/3) / (...),
 *   ~6 dB / octave.
 * One step: the gain stage's effective gain G (K35_G, of the chip's voltage) is taken at the last sample's vB, so the
 * loop is linear within the sample and solved exactly (trapezoidal, prewarped): vB = N / (c0 - c1 K), 1 / (1 - x) from
 * K35_INV. Signals: volts at the chip, Q24. Coefficients per block (k35_set), from the cutoff's table point.
 * Included by voice.c (the Mesh build) and by the host comparison (smk37-devtools/proto). */
#pragma once
#include <stdint.h>
#include "ms_k35_tab.h"

#define K35_K1 58                          /* (the gain stage's small-signal gain, rounded: the output's scale) */

typedef struct {
    int32_t su, sb;                        /* the two capacitors' trapezoidal states (sb: C2's vB in LP, its w in HP) */
    int32_t vb, vb1;                       /* the last two samples' chip voltage (the gain stage's operating point) */
} k35_t;

typedef struct {
    int32_t hh, ia, hia, c0i, r;           /* Q24, from K35_C */
    int32_t kp;                            /* K at small signal: PEAK x K35_KMAX, Q24 */
} k35c_t;

static int32_t k35_kmax = 50331648;       /* K at PEAK full, Q24 (3.0: self-oscillation from PEAK ~0.78; TUNE) */

static inline int32_t k35_m24(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b + (1 << 23)) >> 24); }   /* (rounded:
                                                           * a truncation's bias stops low cutoffs oscillating) */

/* cut: 0 .. 128 << 8 (50 Hz .. 15 kHz, exponential); peak: 0 .. 32767 */
static inline void k35_set(k35c_t *c, int32_t cut, int32_t peak)
{
    int32_t i, f, k;
    const int32_t *a, *b;
    if (cut < 0)
        cut = 0;
    if (cut > 128 << 8)
        cut = 128 << 8;
    i = cut >> 8;
    f = cut & 255;
    a = K35_C[i];
    b = K35_C[i < 128 ? i + 1 : 128];
    c->hh = a[0] + (int32_t)(((int64_t)(b[0] - a[0]) * f) >> 8);
    c->ia = a[1] + (int32_t)(((int64_t)(b[1] - a[1]) * f) >> 8);
    c->hia = a[2] + (int32_t)(((int64_t)(b[2] - a[2]) * f) >> 8);
    c->c0i = a[3] + (int32_t)(((int64_t)(b[3] - a[3]) * f) >> 8);
    c->r = a[4] + (int32_t)(((int64_t)(b[4] - a[4]) * f) >> 8);
    k = peak < 0 ? 0 : peak > 32767 ? 32767 : peak;
    c->kp = (int32_t)(((int64_t)k35_kmax * k) >> 15);
}

/* the gain stage's effective gain at chip voltage v (Q24), Q15 */
static inline int32_t k35_g(int32_t v)
{
    uint32_t a = (uint32_t)(v < 0 ? -v : v), i = a >> 13, f = a & 8191u;
    if (i >= 2048u)                        /* (past 1 V: y ~ v + 0.75 V, the diodes' drop) */
        return (int32_t)((a + 12582912u) / ((a >> 15) * K35_K1));   /* (32-bit: no 64-bit divide in the firmware) */
    return K35_G[i] + (((K35_G[i + 1] - K35_G[i]) * (int32_t)f) >> 13);
}

/* one sample: x the input (Q24 volts at the chip), hp the high-pass; returns the gain stage's output (Q24 volts) */
static inline int32_t k35_tick(k35_t *s, const k35c_t *c, int32_t x, int hp)
{
#ifndef K35_EXTRAP
#define K35_EXTRAP 1
#endif
    int32_t g = k35_g(K35_EXTRAP ? 2 * s->vb - s->vb1 : s->vb), k = (int32_t)(((int64_t)c->kp * g) >> 15), xr = k35_m24(c->r, k), inv, t, n, vb, u;
    uint32_t xi;
    if (xr < 0)
        xr = 0;
    if (xr > 15770583)                     /* (0.94: the loop never runs away within a sample) */
        xr = 15770583;
    xi = (uint32_t)xr >> 16;
    inv = K35_INV[xi] + (int32_t)(((int64_t)(K35_INV[xi + 1] - K35_INV[xi]) * (xr & 65535)) >> 16);
    if (hp) {
        t = s->su;
        n = s->sb + x + k35_m24(c->hia, t);
    } else {
        t = s->su + k35_m24(c->hh, x);
        n = s->sb + k35_m24(c->hia, t);
    }
    vb = (int32_t)(((int64_t)k35_m24(n, c->c0i) * inv) >> 20);
    if (vb > 0x7FFFFFF)                    /* (8 V: never in use; the states stay bounded whatever comes in) */
        vb = 0x7FFFFFF;
    if (vb < -0x7FFFFFF)
        vb = -0x7FFFFFF;
    u = k35_m24(c->ia, t) + k35_m24(k35_m24(c->hia, 5592405 - k35_m24(22369621, k)), vb);   /* hh/a (1/3 - 4K/3) */
    s->su = 2 * u - s->su;
    s->sb = hp ? 2 * (vb - x) - s->sb : 2 * vb - s->sb;
    s->vb1 = s->vb;
    s->vb = vb;
    return (int32_t)(((int64_t)vb * k35_g(vb) * K35_K1) >> 15);
}
