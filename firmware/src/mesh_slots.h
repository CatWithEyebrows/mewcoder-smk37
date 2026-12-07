/* SPDX-License-Identifier: GPL-3.0-only */
/* Mewcoder Mesh: the two filter slots (ROADMAP item 8; mesh-ui-spec.md §6a, §7 SLOTS; hq-insert-build.md §4b). Each slot
 * is the MS-20's filter section, the voice's KORG-35 (ms_k35.h, no new filter code): VCHPF -> VCLPF, each CUT / PEAK,
 * either left out while it sits open. ASSIGN puts it on one place (a stereo place runs a pair a side):
 *   EXT CARR  the external carrier, before the vocoder (voice.c, mono)
 *   INPUT     the audio in, after its TRIM and route, before the units (usb.c uin_block: each routed input, 1-2)
 *   VOC OUT   track 3's vocoded voice, before its LEVEL (fx.c mix_part_run, mono; the dry MS voice is not in it)
 *   HARM OUT  the harmoniser's voices, before the blend (fx.c hm_insert, stereo)
 *   MAIN      the mix (fx.c mix_tail, stereo)
 * PRE / POST against the FX: PRE the sends hear the slot (on MAIN: the dry mix and the STAGE's send filtered before the
 * STAGE, its repeats filtered, its tail as it is); POST they hear the place unfiltered (on MAIN: after the returns,
 * everything, a DJ filter on the outs). EXT CARR and INPUT are before everything: PRE / POST does nothing there.
 * Modulation, each slot its own, each moving both cutoffs: FOLLOW (the level of what the slot filters, in dB over 48 dB,
 * +-6 octaves at full; F TIME its attack / release) and an LFO (+-4 octaves; TRI / SQR / S/H; a tempo division or a
 * free rate). SWEEP (bank G, MID_SLOTA / B) as the MS sections': down closes the LPF, up opens the HPF; the global SWEEP
 * on top by §6a's rule (never a slot on EXT CARR, nor on INPUT while an input is the vocoder's voice; SWEEP FOLLOWS).
 * Levels: the track's full scale (~48000) at 8 mV into the chip (a VCO's level, ms_drive: grit on peaks, not on all of
 * it), back at the input's small-signal level. Included at the end of ms_voice.c; the prototypes in smk_vocoder.h. */
#if !SMK_MESH_BUILD
#error "mesh_slots.h: the Mesh build only"
#endif

_Static_assert(MSW_CARR == MSA_CARR && MSW_INPUT == MSA_INPUT && MSW_VOC == MSA_VOC && MSW_HARM == MSA_HARM &&
               MSW_MAIN == MSA_MAIN, "smk_vocoder.h MSW_*: mesh_id.h MSA_*");
typedef struct {
    k35_t hp[3], lp[3];                     /* a channel each (MAIN PRE: L, R, the STAGE's send) */
    int32_t env;                            /* FOLLOW: the level filtered, the track's scale */
    uint32_t ph;                            /* the LFO's phase */
    int32_t sh;                             /* its S/H value */
    int32_t nz;
    int32_t hc, lc;                         /* the cutoffs last block (cut points: the FX page's picture) */
    uint8_t run, at;                        /* the filters ran last block; the place they ran at (a change: clean) */
} msl_t;
typedef struct {
    k35c_t ch, cl;
    uint8_t hp, lp;                         /* the sections in */
    int32_t gi, go;                         /* into the chip, back out */
} mslc_t;
static msl_t msl[2] __attribute__((section(".pool")));   /* (zeroed in ms_init) */
static int32_t msl_cp[2][VOC_MAXN] __attribute__((section(".pool")));   /* POST: what the sends hear (a side each) */

static void msl_init(void)
{
    memset(msl, 0, sizeof msl);
    msl[0].nz = 0x6A09E667, msl[1].nz = (int32_t)0xBB67AE85u;
}
static uint32_t msl_assign(uint32_t k) { return (uint32_t)clamp(mesh_v[MSL_ID(k, MSL_ASSIGN)], 0, MSA_N - 1); }
static uint32_t msl_post(uint32_t k) { return mesh_v[MSL_ID(k, MSL_PREPOST)] != 0; }
/* the slots on place a (bit k: slot k), PRE / POST (post < 0: either) */
static uint32_t msl_on(uint32_t a, int post)
{
    uint32_t k, m = 0;
    for (k = 0; k < 2u; k++)
        if (msl_assign(k) == a && (post < 0 || (int)msl_post(k) == post))
            m |= 1u << k;
    return m;
}
/* the global SWEEP's part of slot k on place a (§6a) */
static int32_t msl_gsweep(uint32_t a)
{
    if (mesh_v[MID_SWFOL] == 2 || a == MSA_CARR)
        return 0;
    if (a == MSA_INPUT && mesh_v[MID_VOCON] && VOC_AUDIO_ON &&
        (uin_rt_l == UD_T3 || uin_rt_r == UD_T3 || uin_rt_l == UD_VOX || uin_rt_r == UD_VOX))
        return 0;
    return mesh_v[MID_GSWEEP];
}
static int32_t msl_lg(uint32_t x)          /* log2(x), Q8 (the mantissa linear), x > 0 */
{
    int32_t e = 0;
    uint32_t f;
    while ((x >> e) > 1u)
        e++;
    f = e >= 8 ? (x >> (e - 8)) & 255u : (x << (8 - e)) & 255u;
    return (e << 8) + (int32_t)f;
}
/* the LFO's rate a sample, phase points (2^32 a cycle) */
static uint32_t msl_inc(uint32_t r)
{
    static const uint8_t BX12[MSL_RATE_SYNC] = {192, 96, 48, 24, 12, 8, 6, 4, 3};   /* a cycle in twelfths of a beat */
    static const uint32_t HZ16[MSL_RATE_N - MSL_RATE_SYNC] = {6554, 13107, 32768, 65536, 131072, 196608, 327680,
                                                             524288, 786432, 1310720};   /* 0.1 .. 20 Hz, Q16 */
    uint32_t f = r < MSL_RATE_SYNC ? (uint32_t)clamp(song.g[G_BPM], 40, 240) * 13107u / BX12[r]   /* BPM / 60 / beats */
                                   : HZ16[(r - MSL_RATE_SYNC) % (MSL_RATE_N - MSL_RATE_SYNC)];
    return (uint32_t)(((uint64_t)f * 97392u) >> 16);   /* 2^32 / 44100 a Hz */
}
/* this block's filters for slot k at place a: the knobs, SWEEP, FOLLOW (pk: the block's peak, the track's scale), the
 * LFO; q15: a place on the input's scale (Q15), not the track's */
static void msl_prep(uint32_t k, uint32_t a, int32_t pk, uint32_t n, int q15, mslc_t *c)
{
    msl_t *s = &msl[k & 1u];
    static const uint16_t FT[4][2] = {{2, 60}, {5, 150}, {15, 400}, {40, 1000}};   /* F TIME: attack, release, ms */
    uint32_t b = MSL_ID(k, 0), ft = (uint32_t)mesh_v[b + MSL_FTIME] & 3u, shp = (uint32_t)mesh_v[b + MSL_LSHAPE];
    int32_t sw = clamp(mesh_v[k ? MID_SLOTB : MID_SLOTA] + msl_gsweep(a), -64, 63), mod = 0, hpc, lpc, lfo, t;
    uint32_t ph0 = s->ph;
    if (s->at != a) {                       /* (a new place: nothing of the old one's state) */
        memset(s->hp, 0, sizeof s->hp), memset(s->lp, 0, sizeof s->lp);
        s->env = 0, s->at = (uint8_t)a;
    }
    if (q15)
        pk = (int32_t)(((int64_t)pk * 48000) >> 15);
    t = (int32_t)(n * 743u);                /* a block in Q15 ms (32768 x 1000 / 44100) */
    if (pk > s->env)
        s->env += (int32_t)(((int64_t)(pk - s->env) * clamp(t / FT[ft][0], 1, 32767)) >> 15);
    else
        s->env -= (int32_t)(((int64_t)(s->env - pk) * clamp(t / FT[ft][1], 1, 32767)) >> 15);
    if (mesh_v[b + MSL_FOLLOW] && s->env > 0) {   /* the level over 48 dB below full scale (log2 48000 = 3981, Q8) */
        int32_t pos = clamp(msl_lg((uint32_t)s->env) - (3981 - 2048), 0, 2048);
        mod += (int32_t)(((int64_t)mesh_v[b + MSL_FOLLOW] * pos * 6 * MS_OCT) >> 17);
    }
    s->ph += msl_inc((uint32_t)mesh_v[b + MSL_LRATE]) * n;
    if (s->ph < ph0)                        /* (a cycle done: S/H takes a new value) */
        s->sh = (int32_t)(noise32(&s->nz) >> 17) - 16384, s->sh *= 2;
    lfo = shp == 0 ? osc_tri(s->ph) : shp == 1 ? (s->ph & 0x80000000u ? 32767 : -32767) : s->sh;
    if (mesh_v[b + MSL_LAMT])
        mod += (int32_t)(((int64_t)lfo * mesh_v[b + MSL_LAMT] * 4 * MS_OCT) >> 21);
    hpc = mesh_v[b + MSL_HPCUT] * 258 + mod + (sw > 0 ? sw * 520 : 0);
    lpc = mesh_v[b + MSL_LPCUT] * 258 + mod + (sw < 0 ? sw * 520 : 0);
    s->hc = hpc, s->lc = lpc;
    {   /* a section fully open by its OWN controls (CUT, PEAK, FOLLOW, LFO, the slot's SWEEP), no PEAK: left out, its
         * cost saved, whatever the global SWEEP does (2026-12-07, the owner's unit: two open slots on HARM OUT and MAIN
         * ran every block because the global SWEEP at HP 11 % pushed their HPF in: 1.44 ms a half, ~26 % CPU) */
        int32_t so = clamp(mesh_v[k ? MID_SLOTB : MID_SLOTA], -64, 63);
        c->hp = mesh_v[b + MSL_HPCUT] * 258 + mod + (so > 0 ? so * 520 : 0) > 0 || mesh_v[b + MSL_HPPEAK] > 0;
        c->lp = mesh_v[b + MSL_LPCUT] * 258 + mod + (so < 0 ? so * 520 : 0) < 127 * 258 || mesh_v[b + MSL_LPPEAK] > 0;
    }
    if (c->hp)
        k35_set(&c->ch, hpc, mesh_v[b + MSL_HPPEAK] * 258);
    if (c->lp)
        k35_set(&c->cl, lpc, mesh_v[b + MSL_LPPEAK] * 258);
    c->gi = q15 ? 105714 : 72160;           /* full scale at 8 mV, Q24 a sample >> 15 (Q15: x 48000 / 32768) */
    c->go = q15 ? 10157 : 14880;            /* (2^30 / gi: each section's output / 58, so the small-signal level is the
                                                         * input's; the host test checks it) */
    if (!c->hp && !c->lp && s->run) {       /* (both open: out, its states clean for the next time it is in) */
        memset(s->hp, 0, sizeof s->hp), memset(s->lp, 0, sizeof s->lp);
    }
    s->run = c->hp || c->lp;
}
static void msl_cuts(uint32_t k, int32_t *hc, int32_t *lc)
{
    const msl_t *s = &msl[k & 1u];
    uint32_t b = MSL_ID(k, 0);
    int32_t sw = clamp(mesh_v[k ? MID_SLOTB : MID_SLOTA] + msl_gsweep(msl_assign(k)), -64, 63);
    if (s->run && s->at == msl_assign(k)) {             /* (running: as it is, modulation and all) */
        *hc = s->hc, *lc = s->lc;
        return;
    }
    *hc = mesh_v[b + MSL_HPCUT] * 258 + (sw > 0 ? sw * 520 : 0);   /* (else the knobs and SWEEP) */
    *lc = mesh_v[b + MSL_LPCUT] * 258 + (sw < 0 ? sw * 520 : 0);
}
static int32_t msl_peak(const int32_t *x, uint32_t n)
{
    uint32_t i;
    int32_t p = 0;
    for (i = 0; i < n; i++) {
        int32_t a = x[i] < 0 ? -x[i] : x[i];
        p = a > p ? a : p;
    }
    return p;
}
/* channel ch of slot k through its sections (msl_prep first) */
static void msl_ch(uint32_t k, uint32_t ch, const mslc_t *c, int32_t *x, uint32_t n)
{
    msl_t *s = &msl[k & 1u];
    k35_t *hp = &s->hp[ch % 3u], *lp = &s->lp[ch % 3u];
    uint32_t i;
    if (!c->hp && !c->lp)
        return;
    for (i = 0; i < n; i++) {
        int32_t v = (int32_t)(((int64_t)x[i] * c->gi) >> 15);
        if (c->hp)
            v = k35_m24(k35_tick(hp, &c->ch, v, 1), MS_K24_58);
        if (c->lp)
            v = k35_m24(k35_tick(lp, &c->cl, v, 0), MS_K24_58);
        x[i] = (int32_t)(((int64_t)v * c->go) >> 15);
    }
}
/* the slots on place a (mask m) through one or two channels (b: the second, or 0), in turn A then B; FOLLOW hears the
 * louder side */
static void msl_run(uint32_t m, uint32_t a, int32_t *l, int32_t *r, uint32_t n, int q15)
{
    uint32_t k;
    TIM_VOC_T(ts);
    for (k = 0; k < 2u; k++)
        if ((m >> k) & 1u) {
            mslc_t c;
            int32_t pl = msl_peak(l, n), pr = r ? msl_peak(r, n) : 0;
            msl_prep(k, a, pl > pr ? pl : pr, n, q15, &c);
            msl_ch(k, 0, &c, l, n);
            if (r)
                msl_ch(k, 1, &c, r, n);
        }
    TIM_ADD(TS_SLOT, TIM_NOW() - ts);
}

/* ---- the places (the callers' hooks; nothing at all while no slot is there) */
static void msl_carrier(int32_t *x, uint32_t n)          /* voice.c: the external carrier, before the vocoder */
{
    uint32_t m = msl_on(MSA_CARR, -1);
    if (m)
        msl_run(m, MSA_CARR, x, 0, n, 0);
}
static void msl_input(uint32_t n)                       /* usb.c uin_block: each routed input (int16, the Q15 scale) */
{
    uint32_t m = msl_on(MSA_INPUT, -1), d[2] = {uin_rt_l, uin_rt_r}, c, i;
    int32_t b[2][VOC_MAXN];
    if (!m || n > VOC_MAXN)
        return;
    if (d[1] == d[0])
        d[1] = UD_N;                        /* (both inputs to one place: averaged there, one channel) */
    for (c = 0; c < 2u; c++)
        for (i = 0; i < n; i++)
            b[c][i] = d[c] < UD_N ? uin_dst[d[c]][i] : 0;
    msl_run(m, MSA_INPUT, b[0], b[1], n, 1);
    for (c = 0; c < 2u; c++)
        if (d[c] < UD_N)
            for (i = 0; i < n; i++)
                uin_dst[d[c]][i] = (int16_t)clamp(b[c][i], -32768, 32767);
}
/* fx.c, a mono place (VOC OUT): PRE in place; POST: the unfiltered copy for the sends (returned), x filtered; 0: none */
static const int32_t *msl_mono(uint32_t a, int32_t *x, uint32_t n)
{
    uint32_t pre = msl_on(a, 0), post = msl_on(a, 1), i;
    if (!(pre | post) || n > VOC_MAXN)
        return 0;
    if (pre)
        msl_run(pre, a, x, 0, n, 0);
    if (!post)
        return 0;
    for (i = 0; i < n; i++)
        msl_cp[0][i] = x[i];
    msl_run(post, a, x, 0, n, 0);
    return msl_cp[0];
}
/* fx.c hm_insert, HARM OUT (the voices, Q15): as msl_mono, a pair; POST returns the unfiltered left (the right: msl_cp[1]) */
static const int32_t *msl_stereo(uint32_t a, int32_t *l, int32_t *r, uint32_t n, int q15)
{
    uint32_t pre = msl_on(a, 0), post = msl_on(a, 1), i;
    if (!(pre | post) || n > VOC_MAXN)
        return 0;
    if (pre)
        msl_run(pre, a, l, r, n, q15);
    if (!post)
        return 0;
    for (i = 0; i < n; i++)
        msl_cp[0][i] = l[i], msl_cp[1][i] = r[i];
    msl_run(post, a, l, r, n, q15);
    return msl_cp[0];
}
/* fx.c mix_tail, MAIN: PRE (before the buses: the dry mix and the STAGE's send, its third channel), POST (after the
 * returns: the mix) */
static void msl_main(int post, int32_t *l, int32_t *r, int32_t *sd, uint32_t n)
{
    uint32_t m = msl_on(MSA_MAIN, post), k;
    if (!m)
        return;
    TIM_VOC_T(ts);
    for (k = 0; k < 2u; k++)
        if ((m >> k) & 1u) {
            mslc_t c;
            int32_t pl = msl_peak(l, n), pr = msl_peak(r, n);
            msl_prep(k, MSA_MAIN, pl > pr ? pl : pr, n, 0, &c);
            msl_ch(k, 0, &c, l, n);
            msl_ch(k, 1, &c, r, n);
            if (!post && sd)
                msl_ch(k, 2, &c, sd, n);
        }
    TIM_ADD(TS_SLOT, TIM_NOW() - ts);
}
