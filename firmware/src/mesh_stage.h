/* SPDX-License-Identifier: GPL-3.0-only */
/* Mewcoder Mesh: the FX STAGE (smk37-devtools mesh-ui-spec.md §11), in SLOOP's tempo delay's place, on its memory (1.49 s
 * stored at 22.05 kHz, two samples a stored one, as before). Included by fx.c (the Mesh build only).
 * The sends are the tracks' DELAY SENDs (VOC / MS: track 3; the LINE: T1 / T2, ms_voice.c ms_pins); RETURN is G_DMIX,
 * FEEDBACK G_DFDBK; MODE, TIME, the EQ, FB LIMIT and RATE are Mesh IDs (ms_pins copies them into stg every block).
 * In the feedback, at the stored rate: the harmoniser's LOW / HIGH shelves (smk_harm_eq.h, made for 22.05 kHz), FB LIMIT
 * as the harmoniser's (SAFE: the loop's gain under 0.95 at the EQ's loudest; H949: up to 1.25), then its knee
 * (smk_harm.h hm_knee): a loop over unity holds its level instead of growing.
 *   DELAY    one read at TIME (synced 1/32 .. 1/2, or 25 ms .. 1 s; never past 1 s)
 *   ADT      two reads near 20 / 27 ms, each wandering +-3 ms at RATE (two LFOs a quarter turn apart): L / R doubled
 *   FLANGE   one read swept 0.5 .. 7.5 ms at RATE; FEEDBACK the resonance
 *   REVERSE  the last TIME (up to 0.72 s) played backwards, a segment at a time, 6 ms fades at the joins
 *   REPEAT   the memory held (nothing written): the last TIME looped, 6 ms fades at the join */
#if !SMK_MESH_BUILD
#error "mesh_stage.h: the Mesh build only"
#endif
enum { STG_DELAY, STG_ADT, STG_FLANGE, STG_REVERSE, STG_REPEAT, STG_NMODE };
#define STG_SYNC_N 11u                                      /* TIME: 0 .. 10 synced, 11 .. 21 milliseconds */
#define STG_TIME_N 22u
#define STG_MAX ((uint32_t)FS)                              /* 1 s */
#define STG_REV_MAX 32000u                                  /* (REVERSE reads twice its length back: 2 x 0.72 s) */
#define STG_FADE 256u
static struct {
    uint8_t mode, time, lim, rate, rret;                    /* (ms_pins) */
    int8_t low, high;                                       /* dB: -12 .. +18, -12 .. +4 */
} stg = {STG_DELAY, 8u, 0, 40u, 100u, 0, 0};
static struct {
    uint32_t ph, len, hold_w, mph;
    int32_t d0[2], d1[2];                                   /* the reads' delays, Q8 samples: the block's start, end */
    int32_t prev, eq[2][4];
    int32_t fbk;
    uint8_t mode, eqon, li, hi;
} sg;
static const uint8_t STG_NUM[STG_SYNC_N] = {1, 1, 1, 3, 1, 1, 3, 2, 1, 3, 2};   /* of a beat: 1/32 1/16T 1/16 1/16D */
static const uint8_t STG_DEN[STG_SYNC_N] = {8, 6, 4, 8, 3, 2, 4, 3, 1, 2, 1};   /* 1/8T 1/8 1/8D 1/4T 1/4 1/4D 1/2 */
static const uint16_t STG_MS[STG_TIME_N - STG_SYNC_N] = {25, 50, 75, 100, 150, 200, 300, 400, 500, 750, 1000};
/* TIME in samples at the tempo, before the ceiling (the page greys a synced time past 1 s) */
static TAILINL uint32_t stg_len_raw(uint32_t t)       /* (TAILINL: stg_block runs in .ram_hot, no calls out) */
{
    uint32_t bpm = song.g[G_BPM] > 0 ? (uint32_t)song.g[G_BPM] : 120u;
    if (t < STG_SYNC_N)
        return (uint32_t)FS * 60u * STG_NUM[t] / (STG_DEN[t] * bpm);
    return (uint32_t)FS * STG_MS[(t - STG_SYNC_N) % (STG_TIME_N - STG_SYNC_N)] / 1000u;
}
static TAILINL uint32_t stg_len(void)
{
    uint32_t s = stg_len_raw(stg.time % STG_TIME_N);
    return s < 16u ? 16u : s > STG_MAX ? STG_MAX : s;
}
/* the memory at a 44.1 kHz position (a stored sample holds two: between two stored, their mean) */
static TAILINL int32_t stg_r44(uint32_t q)
{
    int32_t s = dly_buf[(q >> 1) & (DLY_STORE - 1u)];
    return q & 1u ? (s + dly_buf[((q >> 1) + 1u) & (DLY_STORE - 1u)]) >> 1 : s;
}
static TAILINL int32_t stg_rd(uint32_t w, int32_t d)       /* d (Q8) samples back from w, linear between two */
{
    uint32_t q = w - ((uint32_t)d >> 8);
    int32_t a = stg_r44(q), b = stg_r44(q - 1u);
    return a + (((b - a) * (d & 255)) >> 8);
}
static TAILINL int32_t stg_fade(uint32_t ph, uint32_t len)   /* Q15: up over the first STG_FADE samples, down the last */
{
    uint32_t e = ph < len - ph ? ph : len - ph;
    return e >= STG_FADE ? 32767 : (int32_t)(e * (32767u / STG_FADE));
}
/* once a block, before the samples: the mode (a change starts its segment and glide afresh), the reads' delays, the
 * feedback's gain */
static TAILINL void stg_block(void)
{
    uint32_t m = stg.mode % STG_NMODE, k;
    int32_t li = clamp(stg.low + HM_LOW_0, 0, HM_LOW_N - 1), hi = clamp(stg.high + HM_HIGH_0, 0, HM_HIGH_N - 1), fb;
    int32_t t[2];
    if (m != sg.mode) {
        sg.mode = (uint8_t)m;
        sg.ph = sg.len = 0;                                 /* (REVERSE / REPEAT: a new segment at the next sample) */
        sg.d0[0] = sg.d0[1] = -1;
    }
    sg.mph += LFO_INC[stg.rate & 127u];
    if (m == STG_ADT) {                                     /* 20 / 27 ms, +-3 ms */
        t[0] = (882 << 8) + (osc_sine(sg.mph) * 132 >> 7);
        t[1] = (1191 << 8) + (osc_sine(sg.mph + 0x40000000u) * 132 >> 7);
    } else if (m == STG_FLANGE) {                           /* 0.5 .. 7.5 ms */
        t[0] = t[1] = (176 << 8) + (osc_sine(sg.mph) * 154 >> 7);
    } else {
        t[0] = t[1] = (int32_t)(stg_len() << 8);
    }
    for (k = 0; k < 2u; k++) {
        if (sg.d0[k] < 0)
            sg.d0[k] = t[k];                                /* (a new mode: no glide from the old one's delay) */
        else
            sg.d0[k] = sg.d1[k];
        sg.d1[k] = t[k];
    }
    fb = clamp(song.g[G_DFDBK], 0, 127);
    if (stg.lim & 1u) {                                     /* H949: to 1.25 */
        fb *= 323;
    } else {                                                /* SAFE: to 0.95, under the EQ's loudest gain */
        fb *= 246;
        if (li != HM_LOW_0)
            fb = fb * 4096 / HM_LOW_PK[li];
        if (hi != HM_HIGH_0)
            fb = fb * 4096 / HM_HIGH_PK[hi];
    }
    if (m == STG_REPEAT)
        fb = 0;
    sg.fbk = fb;
    sg.eqon = (uint8_t)(li != HM_LOW_0 || hi != HM_HIGH_0), sg.li = (uint8_t)li, sg.hi = (uint8_t)hi;
}
/* sample i of the block: the send in, the return (RETURN applied) added into yl / yr */
static TAILINL void stg_sample(const int32_t *in, int32_t *yl, int32_t *yr, uint32_t i, uint32_t *loud, int32_t dmix)
{
    uint32_t w = fx.dly_w, m = sg.mode;
    int32_t xa, xb, src;
    if (m == STG_REVERSE || m == STG_REPEAT) {
        if (sg.ph >= sg.len) {
            sg.ph = 0;
            sg.len = stg_len();
            if (m == STG_REVERSE && sg.len > STG_REV_MAX)
                sg.len = STG_REV_MAX;
            if (m == STG_REPEAT)
                sg.hold_w = w;                              /* (REPEAT: the loop is what was last heard) */
        }
        xa = m == STG_REVERSE ? stg_rd(w, (int32_t)(2u * sg.ph + 2u) << 8) : stg_rd(sg.hold_w, (int32_t)(sg.len - sg.ph) << 8);
        xa = mulq15(xa, stg_fade(sg.ph, sg.len));
        sg.ph++;
        xb = xa;
    } else {
        xa = stg_rd(w, sg.d0[0] + (((sg.d1[0] - sg.d0[0]) >> CTL_LOG2) * (int32_t)i));
        xb = m == STG_ADT ? stg_rd(w, sg.d0[1] + (((sg.d1[1] - sg.d0[1]) >> CTL_LOG2) * (int32_t)i)) : xa;
    }
    src = (xa + xb) >> 1;
    if (m != STG_REPEAT) {                                  /* (REPEAT writes nothing: the loop stays as it was) */
        if (w & 1u) {                                       /* a pair: one stored sample, the feedback in, knee'd */
            int32_t f = (sg.prev + src) >> 1, v;
            if (sg.eqon) {
                f = hm_bq(sg.eq[0], HM_LOW[sg.li], f);
                f = hm_bq(sg.eq[1], HM_HIGH[sg.hi], f);
            }
            v = ((fx.dly_acc + (in[i] >> 1)) >> 1) + (int32_t)(((int64_t)f * sg.fbk) >> 15);
            dly_buf[(w >> 1) & (DLY_STORE - 1u)] = (int16_t)clamp(hm_knee(v), -32768, 32767);
        } else {
            fx.dly_acc = in[i] >> 1;
            sg.prev = src;
        }
        fx.dly_w = w + 1u;
    }
    FXB_LOUD(*loud, xa);
    *yl += mulq15(xa << 1, dmix);
    *yr += mulq15(xb << 1, dmix);
}
