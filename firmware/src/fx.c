/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Effects: per-track DIST insert, then sends into three shared buses (chorus, tempo delay, reverb).
 * Stereo dry mix; the chorus and the reverb come back in stereo, the delay in the middle. */
#ifndef MIX_PIPE                                /* the block's tail on core 1 while the next block starts (mix_block); the
                                                 * vocoder build (tests/mix_split_test.c: on the host, one core or two) */
#define MIX_PIPE (BOARD_SMK37 && SMK_UAC_IN_PROBE)
#endif
#ifndef RAM_HOT                                 /* the tail's code in RAM: the lean vocoder build (the probes' full builds
                                                 * have neither the pool nor the flash to spare) */
#define RAM_HOT (MIX_PIPE && SMK_VOC_LEAN)
#endif
#if RAM_HOT
/* the tail's code in RAM (smk37-devtools vocoder-ui-spec.md §7e): mix_tail and its whole call tree in .ram_hot
 * (app.ld; copied at boot, main.c), out of the flash and of the cache the cores share. RAM and the flash are beyond a
 * call's reach of each other: the calls in go through tail_far, the helpers it calls are inlined into it (TAILINL:
 * their flash callers keep their own copies), and build.py checks every call in .ram_hot stays in .ram_hot. The
 * reverb's lines go to the pool (67 KB free) for the room */
#define RAMHOT __attribute__((section(".ram_hot"), noinline, used, flatten))   /* (flatten: every call in it inlined,
                                                 * whatever the compiler would choose: the chip's left master_pre out) */
#define TAILINL inline __attribute__((always_inline))
#define REV_LINE_SEC __attribute__((section(".pool")))
static inline void *tail_far(void *p) { void *volatile q = p; return q; }   /* (as fm1_flash.h FL_FAR) */
#define TAIL_FAR(fn) ((__typeof__(&fn))tail_far((void *)&fn))
#else
#define RAMHOT
#define TAILINL
#define REV_LINE_SEC __attribute__((section(".lowram")))
#define TAIL_FAR(fn) (fn)
#endif
#define DLY_LEN 65536u           /* 1.49 s: 1/4 down to 41 BPM, 1/8 dotted down to 31, 1/4 dotted down to 61 (clamped below) */
#define CHO_LEN 2048u
#if SMK_VOC_LEAN
/* the vocoder build: the line stored at 22.05 kHz, half the RAM for the same 1.49 s (the repeats are low-passed by
 * COLOR anyway): two samples averaged into one, a sample read between two (fx_buses) */
#define DLY_STORE (DLY_LEN / 2u)
#else
#define DLY_STORE DLY_LEN
#endif
static int16_t dly_buf[DLY_STORE] __attribute__((section(".pool")));
#if !SMK_MESH_BUILD
static int16_t cho_buf[CHO_LEN] __attribute__((section(".pool")));
#else
#define cho_buf ((int16_t *)0)                          /* (Mewcoder Mesh: no chorus, mesh-ui-spec.md §11: never run) */
#endif
/* the reverb: two input diffusers, then four delay lines mixed by a Hadamard matrix (a feedback delay
 * network: every echo feeds all four, so it thickens instead of ringing like a comb), damped in the
 * loop, one line slowly modulated (no metallic tone on long tails); left and right take different lines */
#define REV_MOD 12               /* samples the modulated line moves (+-) */
static const uint16_t REV_LINE[4] = {1559, 1931, 2389, 2791};   /* 35..63 ms, coprime */
static const uint16_t REV_AP[2] = {556, 441};
static int16_t rev_line[1559 + 1931 + 2389 + 2791 + REV_MOD + 2] REV_LINE_SEC;   /* (the pool was full; .lowram: the
                                                                      * SRAM below the RAM region, app.ld; the vocoder build:
                                                                      * the pool again, the room for .ram_hot) */
static int16_t rev_ap[556 + 441] __attribute__((section(".pool")));
static struct {
    uint32_t dly_w, cho_w, cho_ph, rev_ph;
    int32_t dly_lp;
#if SMK_VOC_LEAN
    int32_t dly_acc;                                    /* the first of the pair to store (DLY_STORE) */
#endif
    uint16_t line_i[4], ap_i[2];
    int32_t line_lp[4];
#if SMK_VOC_LEAN
    uint32_t idle_n[3];                                 /* the buses' quiet run: samples in silence, the output quiet */
#endif
} fx;
static volatile uint8_t rev_frz;         /* punch-in FREEZE (punch.c): the reverb holds, no loss, no damping */
static int32_t rev_l[CTL], rev_r[CTL];   /* the reverb's own return of this block (FREEZE plays it) */

/* DIST: low cut -> drive (1x..8x, exponential) -> asymmetric soft clip
 * (a little bias = even harmonics) -> tone low-pass that closes with drive ->
 * make-up gain. State per part (track_t dist_*). */
static void track_dist(track_t *t, int32_t *b, uint32_t n)
{
    int32_t d = t->p[P_DIST], i, g, k, mk, bias = 2400, b0;
    if (!d) {
        t->dist_on = 0;
        return;
    }
    if (!t->dist_on) {                                  /* coming on: no stale high-pass state (a thump) */
        t->dist_on = 1;
        t->dist_hp = b[0];
        t->dist_lp1 = t->dist_lp2 = 0;
    }
    g = 4096 + d * d * 2;                                /* Q12: 1x .. ~9x, gentle at first */
    k = 32000 - d * 95;                                  /* tone: transparent at low drive .. ~3 kHz, Q15 */
    mk = 30000 - d * 120;                                /* make-up */
    b0 = softclip(bias);
    for (i = 0; i < (int32_t)n; i++) {
        int32_t x = b[i], y;
        t->dist_hp += (x - t->dist_hp + 64) >> 7;           /* ~55 Hz low cut: keep the bass out of the clipper */
        x = clamp(x - t->dist_hp, -230000, 230000);         /* (x >> 2) * g fits 32 bits; the clip is flat out there */
        y = softclip(MULQ12R(x, g, 2) + bias) - b0;         /* (as (x >> 2) * g >> 10 in 32 bits: no overflow for loud
                                                             * poly; #4: rounded, no step of 4 x the drive) */
        t->dist_lp1 += mulq15(y - t->dist_lp1, k);         /* two poles: tames the fizz */
        t->dist_lp2 += mulq15(t->dist_lp1 - t->dist_lp2, k);
        b[i] = mulq15(t->dist_lp2, mk);
    }
}

/* master: peak limiter in front of the soft clipper, a 35 ms hold then ~46 ms release (2.6), threshold where tanh is still nearly linear,
 * so chords get quieter instead of crushed. SLOOP 2.6: it looks one block ahead (lim_block): the output is the mix
 * CTL samples late (0.73 ms) and the gain glides over each block to what the loudest sample of it and of the next one
 * needs, so a hot kick or bass is already turned down when it comes. Before, the gain caught up in ~4 samples and the
 * first ones went through the tanh knee at up to 4x: a crackle on the beats with the MASTER up (in headphones most) */
#define LIM_T 18000
#if MIX_PIPE
static struct {                                 /* the block's tail in flight (mix_block, mix_tail) */
    int32_t *out;
    uint32_t n;
    uint8_t busy, c1;                           /* a tail not yet waited for; on core 1 */
    uint8_t playing;                            /* what the tail reads of what the next block's events change, as the
                                                 * tail's block left it: the transport, the tempo, the punch-in asked */
    int8_t req;
    int16_t bpm;
    uint32_t clk;
} tail;
#define TAIL_PLAYING tail.playing
#define PUNCH_NOW 1
#define PUNCH_BEAT() ((uint32_t)FS * 60u / (uint32_t)tail.bpm)
#define PUNCH_CLK() (tail.clk / (uint32_t)tail.bpm)
#define PUNCH_PLAYING tail.playing
#define PUNCH_REQ tail.req
#else
#define TAIL_PLAYING song.playing
#endif
#ifndef SMK_MIX
#define SMK_MIX BOARD_SMK37                     /* (tests/smk_mix_test.c: on the host) */
#endif
#if SMK_MIX
/* SMK-37: HOME menu > AUDIO > LIMITER. SOFT (the default): the threshold at full scale (LIM_T_SOFT, 6 dB above LIM_T;
 * the knee rounds what passes KNEE and keeps it under full scale) and the MASTER knob gives the mix less level below
 * its top (smk_master_q12: 9 dB less at its power-on 724), so a held chord fits under it instead of turning the whole
 * mix down at every attack ("one note loud, a chord quieter"); the knob's top is as before, and louder peaks pass.
 * CLASSIC: SLOOP's, LIM_T and the knob as the FM-1's pot. tests/smk_mix_test.c */
#define LIM_T_SOFT 36000
static uint8_t lim_classic;                     /* 0 SOFT, 1 CLASSIC (settings: project.c midi_part_fill) */
#ifdef SMK_HARM
#if SMK_MESH_BUILD
#define LIM_CLS 0                               /* (Mesh: SOFT always, no LIMITER row: HARMONY overrode CLASSIC) */
#else
#define LIM_CLS (lim_classic && !hm_on)         /* HARMONY forces SOFT (harmoniser-spec.md §13d): the threshold and the knob */
#endif
#else
#define LIM_CLS lim_classic
#endif
#define LIM_TH (LIM_CLS ? LIM_T : LIM_T_SOFT)
static uint32_t smk_master_q12(uint32_t k10, uint32_t classic)   /* the MASTER knob 0..1023 -> song.master_q12 */
{
    uint32_t q = (k10 * k10) >> 8;              /* (the FM-1's law: 0 .. ~4096) */
    return classic ? q : (((q * q) >> 12) * k10) >> 10;   /* SOFT: (k / 1023)^5, the same at the top, -9 dB at 724 */
}
#else
#define LIM_TH LIM_T
#endif
typedef struct {
    int32_t dl[CTL], dr[CTL];           /* the mix of the last block (the delay) */
    uint32_t w;                         /* its oldest sample (the next out) */
    int32_t env;                        /* the peak the gain fits under LIM_T (LIM_T: none) */
    int32_t g;                          /* the gain at the end of the last block, Q15 (32768: 1) */
    uint32_t hold;                      /* blocks before the release starts (LIM_HOLD after a peak near env) */
} lim_t;
/* (2.6, a whistle on loud basses) the release waits LIM_HOLD blocks after the last peak near the envelope: a held bass
 * (down to ~29 Hz, a period under 35 ms) keeps one gain, instead of the gain dipping and creeping back at every cycle
 * (a sawtooth at the bass's pitch with a corner at every block: tones around 1.4 kHz and up) */
#define LIM_HOLD 48u
#define LIM_REL 11                      /* the release after the hold: ~46 ms (12 before the hold: ~93 ms; the same loudness) */
static lim_t lim_dac = {.env = LIM_T, .g = 32768}, lim_usb = {.env = LIM_T, .g = 32768};
/* l, r: n (<= CTL) samples in; out: the n samples of CTL before, limited (before the knee) */
static TAILINL void lim_block(lim_t *s, int32_t *l, int32_t *r, uint32_t n)
{
    uint32_t i, w = s->w;
    int32_t pk = 0, a, g0 = s->g, g1, dg, e = s->env;
#if SMK_MIX
    const int32_t th = LIM_TH;                          /* (one value a block: HARMONY's toggle, core 0, may land while
                                                         * the tail runs on core 1: fx.c LIM_CLS) */
#define LTH th
#else
#define LTH LIM_TH                                      /* (FM-1: a constant, as ever) */
#endif
    for (i = 0; i < CTL; i++) {                         /* the samples going out now and the ones after them (the
                                                         * rest of the delay, then this block): CTL ahead */
        a = s->dl[i] < 0 ? -s->dl[i] : s->dl[i], pk = a > pk ? a : pk;
        a = s->dr[i] < 0 ? -s->dr[i] : s->dr[i], pk = a > pk ? a : pk;
    }
    for (i = 0; i < n; i++) {
        a = l[i] < 0 ? -l[i] : l[i], pk = a > pk ? a : pk;
        a = r[i] < 0 ? -r[i] : r[i], pk = a > pk ? a : pk;
    }
    if ((int64_t)pk * 17 >= (int64_t)e * 16)           /* a peak within ~0.5 dB of the envelope: the hold again */
        s->hold = LIM_HOLD;
    if (s->hold)
        s->hold--;
    else if (e > LTH)                                /* the release (after the hold), a block at a time */
        e -= (int32_t)((((int64_t)(e - LTH) * (int32_t)n) >> LIM_REL) + 1);
    if (e < LTH)
        e = LTH;
    if (pk > e)
        e = pk, s->hold = LIM_HOLD;
    s->env = e;
    g1 = e > LTH ? (int32_t)(((uint32_t)LTH << 15) / (uint32_t)e) : 32768;
    s->g = g1;
#undef LTH
    dg = (g1 - g0) / (int32_t)(n ? n : 1u);             /* (towards 0: the gain never above both ends' bound) */
    for (i = 0; i < n; i++) {
        int32_t xl = s->dl[w], xr = s->dr[w], g = g0 + dg * (int32_t)(i + 1u);
        s->dl[w] = l[i], s->dr[w] = r[i];
        w = (w + 1u) & (CTL - 1u);
        if (i + 1u == n)
            g = g1;
        if (g < 32768) {                                /* (64-bit: |x| may be far above Q15. 2.6 fix: x >> 4 first cut
                                                         * the limited signal to 12 bits, a whistle on loud basses) */
            xl = (int32_t)(((int64_t)xl * g) >> 15);
            xr = (int32_t)(((int64_t)xr * g) >> 15);
        }
        l[i] = xl, r[i] = xr;
    }
    s->w = w;
}
static volatile uint8_t fx_lowcut;     /* settings: 12 dB/oct ~110 Hz for the small speaker */
static uint8_t flt_reso;               /* (2.7.2) menu AUDIO > FILTER RESO: 0..10, the track filter's resonance (fx.c
                                        * tflt_reso); 0 = the clean filter as before. One setting for every track's filter */
static int32_t lc_l1, lc_l2, lc_r1, lc_r2, dc_l, dc_r, dce_l, dce_r;

/* DC blocker (~2 Hz), always on: a leaky integrator of the input (Q6 state) subtracted from it.
 * The >> 12 step keeps its remainder (error feedback, 0..4095) and adds it to the next one, so no
 * part of the step is lost: the state follows the input exactly, down to 0 after the sound stops.
 * (It was rounded, and a rounded step of (x - dc) / 4096 stops moving at |x - dc| < 2048: a
 * constant offset of up to +-31 stayed at the output after silence.) */
static inline int32_t dc_block(int32_t x, int32_t *dc, int32_t *err)
{
    int32_t e = (x << 6) - *dc + *err, d = e >> 12;
    *err = e - (d << 12);
    *dc += d;
    return x - ((*dc + 32) >> 6);
}

static int32_t lce[4];
static inline int32_t lowcut1(int32_t x, int32_t *lc, int32_t *err)   /* x minus its one-pole low-pass */
{
    int32_t e = x - *lc + *err, d = e >> 6;
    *err = e - (d << 6);
    *lc += d;
    return x - *lc;
}

/* the output stage: linear up to KNEE (a clean low end: no tanh harmonics on a loud sine), above it
 * a tanh knee with the same slope at the joint, to full scale */
#define KNEE 16384
static inline int32_t knee(int32_t x)
{
    int32_t a = x < 0 ? -x : x;
    if (a <= KNEE)
        return x;
    a = KNEE + (softclip((a - KNEE) * 2) >> 1);
    return x < 0 ? -a : a;
}

/* the USB audio input at full level (menu USB AUDIO = FULL): the same output stage with its own state,
 * fed as if MASTER were all the way up, so the recording level does not follow the knob. The DAC path
 * (master_pre, lim_dac) is untouched. audio.c sets usb_full_now for a render while the computer records. */
static uint8_t usb_full;                 /* menu USB AUDIO: 0 MASTER (follows the knob), 1 FULL (panel.c lights_word) */
static uint8_t usb_full_now;             /* this render fills usb_out (audio.c) */
static int32_t usb_out[2u * CTL];
#if BOARD_SMK37
/* SMK-37: the stems (menu USB > USB LAYOUT, usb.c UL_*; smk37-port.yaml follow_up.stems). Each block, while the host
 * records (stem_feed, audio.c), the 6 channels of the layout in mix units, before the master stage (TEXTURE, DUST,
 * the punch-ins, the DJ filter, MASTER's limiter): a synth track after its own chain, its LEVEL, mute / solo and the
 * DUCK, before its pan and sends (mix_part_run); the drum track the same, the kit as one mono stem (mix_drums); the
 * shared reverb / delay / chorus return (wet_l, wet_r). The metronome on no stem. Each block is set aside (stem_stage)
 * and levelled and resampled during the next one (usb.c uac6_tap_ch), its 6 channels shared by the cores while they
 * render their units: core 1 takes stem_k of them in its job, core 0 the rest after its own units. stem_k follows the
 * work measured (stem_balance, every half): one more for core 1 while core 0 takes longer by more than a channel's
 * cost, one fewer while core 0 waits for core 1. (A fixed share did not fit: on the unit, all 6 on core 1 made it
 * finish last, core 0 waiting up to 48 %.) Core 1 off: core 0 does them all. The stems one block (0.73 ms) later */
static uint8_t stem_layout;              /* this start's (main.c): 0 STEREO, none made; 2 SYNTHS+RET */
#if SMK_MESH_BUILD
#define STEM_SL 0xFFu                    /* (SLOOP's layouts below: none in Mesh, whose own are mesh_outs') */
#else
#define STEM_SL stem_layout
#endif
static uint8_t stem_feed;                /* this render: the host records the stems (audio.c) */
static int32_t stem_syn[NPART][CTL], stem_drum[CTL];
#if SMK_MESH_BUILD
/* Mesh's outputs (ROADMAP item 11; hq-insert-build.md §7): the stem layouts WET / DRY / FX, WET / DRY / SYNTH and PER
 * UNIT (usb.c UL_ 1 .. 3, three stereo pairs) and MAIN OUT (the headphones). The units write their parts in stereo, at
 * their pans, into mstem while mo_cap (the host records the stems, or MAIN OUT is not WET): VOC the vocoded voice
 * (track 3 without the dry MS voice), HARM the harmoniser's track (1, with HARM on), LINE an input track through the
 * LINE's filters (PATH FILTER / MIX). mesh_outs (the tail) builds the pairs from them: WET = the mix after the master's
 * stage (the punch-ins, DUST, the DJ filter; before MASTER's level and limiter), DRY = the inputs as they came (IN 1
 * left, IN 2 right, after TRIM), FX = the returns (the STAGE, the reverb), SYNTH = the MS section: the LINE while it
 * processes an input, else the carrier where the vocoder reads it (silent with an external carrier and MS LEVEL down) */
static int32_t mstem[3][2][CTL] __attribute__((section(".pool")));   /* VOC, HARM, LINE; L, R */
static int16_t uin_drn[2][CTL] __attribute__((section(".pool")));    /* DRY: this block's inputs (usb.c uin_take) .. */
static int16_t uin_drc[2][CTL] __attribute__((section(".pool")));    /* .. the tail's copy (taken after the last tail) */
static int32_t mo_dry[2][CTL] __attribute__((section(".pool")));     /* .. on the track's scale */
static uint8_t mo_cap, uin_drok, uin_drcok;   /* the units write mstem; the inputs ran (this block, the tail's) */
static const int32_t *mout_l, *mout_r;       /* MAIN OUT this block (the tail) */
static int ms_line_proc(uint32_t k);     /* (ms_voice.c: track k is the LINE, through its filters) */
static int32_t mesh_main_out(void);      /* (ms_voice.c: MAIN OUT, MO_*) */
#endif
#if SMK_UAC_IN_PROBE
static void uin_block(uint32_t n);                     /* (usb.c: the computer's audio for this block, mono, the engines'
                                                    * rate; voice.c smk_vocoder.h: the audio track) */
#endif
static int32_t stem_stage[6][CTL];       /* the last block's channels, in the layout's order */
static const int32_t *const STEM_STAGE[6] = {stem_stage[0], stem_stage[1], stem_stage[2], stem_stage[3], stem_stage[4],
                                             stem_stage[5]};
static int32_t stem_sm0, stem_sm1;       /* their level over that block, Q12 */
/* HOME > STEMS > STEM LEVEL (the owner, 2026-11-21: 6 - 8 dB added to each stem in the DAW): where the stereo mix's full
 * scale sits on a stem: -18 dBFS (as before, the default), -12 or -6 (16-bit stems: more of their range used). No
 * limiter on the stems: less room before a loud moment clips at their full scale. Live; kept (smkset pflags bits 1..2) */
enum { STLV_18, STLV_12, STLV_6, STLV_N };
static uint8_t stem_lv;
static const int32_t STLV_Q12[STLV_N] = {4096, 8192, 16384};
static uint32_t stem_sn;                 /* its samples */
static uint8_t stem_staged;              /* it waits for the resampler */
/* usb.c's side (audio.c sets them): the block goes in or not, the channels c_lo .. c_hi - 1, the ring moved on */
static int (*stem_room)(uint32_t n);
static void (*stem_tap_ch)(const int32_t *const *ch, uint32_t n, int32_t m0, int32_t m1, uint32_t c_lo, uint32_t c_hi);
static void (*stem_commit)(uint32_t n);
/* STEM FX (smk_tpunch.h, after punch.c): the stems' rhythmic punch-ins, applied where the stems are taken */
static uint8_t tp_on, tp_live;
static inline int32_t tp_x(uint32_t r, uint32_t i, int32_t x);
static inline int32_t tp_xs(uint32_t r, uint32_t i, int32_t x, int32_t *dq);
static void tp_zero(uint32_t r, uint32_t n);
static uint8_t stem_k = 3;               /* the channels core 1 resamples (0..6) */
static uint32_t stem_t0, stem_t1, stem_tch, stem_nb;   /* this half: core 0's and core 1's work (units + channels),
                                                         * ticks; a channel's cost (smoothed); blocks */
static volatile uint32_t stem_c1_ticks;  /* core 1's job this block (written there) */
#define STEM_NB 32u                      /* blocks a decision (23 ms): a block's own ups and downs average out */
static void stem_balance(uint32_t t0, uint32_t t1, uint32_t tch)   /* a block's measures; every STEM_NB: stem_k moves */
{
    stem_t0 += t0, stem_t1 += t1;
    if (tch)
        stem_tch = stem_tch ? (stem_tch * 15u + tch) / 16u : tch;
    if (++stem_nb < STEM_NB)
        return;
    if (stem_t1 > stem_t0 + stem_tch * (STEM_NB / 2u) && stem_k > 0u)   /* core 1 longer by half a channel a block:
                                                                       * core 0 waits, one fewer for core 1 */
        stem_k--;
    else if (stem_t0 > stem_t1 + stem_tch * (STEM_NB * 3u / 2u) && stem_k < 6u)   /* core 0 longer by 1.5 channels
                                                                                * a block: one more for core 1 */
        stem_k++;
    stem_t0 = stem_t1 = stem_nb = 0;
}
#endif
/* the visualiser's input (audio.c fills the scope with it): the mix as if MASTER were all the way up, so the
 * picture does not follow the volume knob, even at 0 (2.4). The same soft knee as the output, no limiter state */
static int16_t vis_tap[2u * CTL];
static struct { int32_t dc[2], dce[2], lc[4], lce[4]; } uo;
static TAILINL void master_pre_usb(int32_t *l, int32_t *r)      /* (USB AUDIO = FULL: its own state) */
{
    *l = dc_block(*l, &uo.dc[0], &uo.dce[0]);
    *r = dc_block(*r, &uo.dc[1], &uo.dce[1]);
    if (fx_lowcut) {
        *l = lowcut1(*l, &uo.lc[0], &uo.lce[0]);
        *l = lowcut1(*l, &uo.lc[1], &uo.lce[1]);
        *r = lowcut1(*r, &uo.lc[2], &uo.lce[2]);
        *r = lowcut1(*r, &uo.lc[3], &uo.lce[3]);
    }
}

/* the output stage before the limiter: the DC blocker, the low cut */
static inline void master_pre(int32_t *l, int32_t *r)
{
    *l = dc_block(*l, &dc_l, &dce_l);
    *r = dc_block(*r, &dc_r, &dce_r);
    if (fx_lowcut) {                  /* two one-pole high-passes, error feedback as dc_block (the */
        *l = lowcut1(*l, &lc_l1, &lce[0]);          /* rounded step stopped at |x - lc| < 32: an offset) */
        *l = lowcut1(*l, &lc_l2, &lce[1]);
        *r = lowcut1(*r, &lc_r1, &lce[2]);
        *r = lowcut1(*r, &lc_r2, &lce[3]);
    }
}



static uint32_t delay_samples(void)
{
    uint32_t s = dly_samples((uint32_t)song.g[G_DTIME]);
    return s < 16u ? 16u : s >= DLY_LEN ? DLY_LEN - 1u : s;
}

/* process the three buses for one block; sends in, wet out (stereo). The LFOs (chorus, reverb line)
 * are computed per block and ramped: no sine per sample */
#define HALF0(v) ((v) >= 0 ? (v) >> 1 : -(-(v) >> 1))   /* v / 2 towards zero */
#if SMK_VOC_LEAN
#define FXB_LOUD(l, x) ((l) |= (uint32_t)((x) + 4) > 8u)
#else
#define FXB_LOUD(l, x) ((void)0)
#endif
#if SMK_MESH_BUILD
#include "mesh_stage.h"                                 /* the FX STAGE in the delay's place */
#endif
#if SMK_VOC_LEAN
/* the vocoder build (smk37-devtools vocoder-ui-spec.md §7): a bus (0 chorus, 1 delay, 2 reverb) is skipped for a block
 * once its input has been silent and its output quiet (|x| <= 4, -78 dB) for the whole of its line: nothing is left
 * in it to hear. Anything sent to it starts it again in that block, from what is left (inaudible); FREEZE keeps the
 * reverb running. Its CPU goes to the voices (the sends at 0: dry stems) */
static const uint32_t FXB_LEN[3] = {CHO_LEN, DLY_LEN, sizeof rev_line / 2u + sizeof rev_ap / 2u};
static TAILINL uint32_t fxb_run(uint32_t b, const int32_t *in, uint32_t n, uint32_t *loud)   /* 1: bus b runs this block */
{
    uint32_t i;
    int32_t o = 0;
    for (i = 0; i < n; i++)
        o |= in[i];
    *loud = o != 0;
    return o != 0 || fx.idle_n[b] < FXB_LEN[b];
}
static void fxb_done(uint32_t b, uint32_t run, uint32_t loud, uint32_t n)
{
    if (run)
        fx.idle_n[b] = loud ? 0u : fx.idle_n[b] + n > FXB_LEN[b] ? FXB_LEN[b] : fx.idle_n[b] + n;
}
#endif
static TAILINL void fx_buses(const int32_t *cho_in, const int32_t *dly_in, const int32_t *rev_in, int32_t *wet_l,
                     int32_t *wet_r, uint32_t n)
{
    uint32_t i, k, dl = delay_samples();
    int32_t fb = song.g[G_DFDBK] * 230, col = 2000 + song.g[G_DCOLOR] * 240;
    if (thr_dly && fb < 89 * 230)                       /* ECHO THROW: FDBK at least 70 %, gliding with it (2.6) */
        fb += ((89 * 230 - fb) * thr_dly) >> 15;
    int32_t dmix = song.g[G_DMIX] * 258;
    int32_t g = 17000 + song.g[G_RSIZE] * 104, lpk = 32767 - song.g[G_RDAMP] * 200;   /* loop gain (RT60 ~0.4..4 s), damping */
    int32_t frnd = rev_frz ? 128 : 0;                  /* FREEZE: what is in the lines stays there (below: no
                                                         * loss, rounded to nearest; 0: as always, bit for bit) */
    int32_t cdepth = song.g[G_CDEPTH] * 6;
    int32_t ca0, ca1, cb0, cb1, ma, mb, dca, dcb;
#if SMK_VOC_LEAN
    uint32_t lc, ld, lr, rc = fxb_run(0, cho_in, n, &lc), rd = fxb_run(1, dly_in, n, &ld), rr = fxb_run(2, rev_in, n, &lr);
    if (rev_frz)
        rr = 1;                                         /* (FREEZE: the reverb holds what is in it) */
#if SMK_MESH_BUILD
    rc = 0;                                             /* (no chorus) */
    stg_block();
    if (sg.mode == STG_REPEAT)
        rd = 1;                                         /* (REPEAT plays what it holds, nothing sent) */
    int32_t rret = (int32_t)stg.rret * 258;             /* the reverb's RETURN */
#endif
#else
    const uint32_t rc = 1, rd = 1, rr = 1;
#endif
    const uint32_t L0 = REV_LINE[0] + REV_MOD + 2u, B1 = L0, B2 = B1 + REV_LINE[1], B3 = B2 + REV_LINE[2];
    {   /* the chorus' two read points (Q8 samples back) and line 0's extra length, at both ends of the block */
        int32_t s0 = osc_sine(fx.cho_ph), s1, m0 = osc_sine(fx.rev_ph), m1;
        fx.cho_ph += LFO_INC[song.g[G_CRATE] & 127];
        fx.rev_ph += LFO_INC[30];
        s1 = osc_sine(fx.cho_ph);
        m1 = osc_sine(fx.rev_ph);
        ca0 = (400 << 8) + ((s0 + 32768) * cdepth >> 8), ca1 = (400 << 8) + ((s1 + 32768) * cdepth >> 8);
        cb0 = (400 << 8) + ((32767 - s0) * cdepth >> 8), cb1 = (400 << 8) + ((32767 - s1) * cdepth >> 8);
        ma = (REV_MOD << 8) + ((m0 * REV_MOD) >> 7), mb = (REV_MOD << 8) + ((m1 * REV_MOD) >> 7);
        dca = (ca1 - ca0) >> CTL_LOG2, dcb = (cb1 - cb0) >> CTL_LOG2;
    }
    for (i = 0; i < n; i++) {
        int32_t yl, yr, x, a, o0, o1, o2, o3;
        /* chorus: two modulated short delays, 5..15 ms, the LFO half a turn apart: left and right move apart */
        yl = yr = 0;
        if (rc) {
            cho_buf[fx.cho_w & (CHO_LEN - 1u)] = (int16_t)clamp(cho_in[i] >> 1, -32768, 32767);
            {
                int32_t r0 = ca0 + dca * (int32_t)i, r1 = cb0 + dcb * (int32_t)i;
                uint32_t i0 = (uint32_t)r0 >> 8, i1 = (uint32_t)r1 >> 8;
                int32_t c0 = cho_buf[(fx.cho_w - i0) & (CHO_LEN - 1u)], c1 = cho_buf[(fx.cho_w - i0 - 1u) & (CHO_LEN - 1u)];
                int32_t d0 = cho_buf[(fx.cho_w - i1) & (CHO_LEN - 1u)], d1 = cho_buf[(fx.cho_w - i1 - 1u) & (CHO_LEN - 1u)];
                yl = (c0 + (((c1 - c0) * (r0 & 255)) >> 8)) << 1;
                yr = (d0 + (((d1 - d0) * (r1 & 255)) >> 8)) << 1;
            }
            fx.cho_w++;
            FXB_LOUD(lc, yl);
            FXB_LOUD(lc, yr);
        }
        /* delay with a low-passed feedback (in the middle) */
#if SMK_MESH_BUILD
        if (rd)
            stg_sample(dly_in, &yl, &yr, i, &ld, dmix);
        if (0) {
#else
        if (rd) {
#endif
#if SMK_VOC_LEAN
            {   /* (positions at 44.1 kHz, a stored sample holding two: read between two, store a pair's mean) */
                uint32_t q = fx.dly_w - dl;
                int32_t w = dly_buf[(q >> 1) & (DLY_STORE - 1u)];
                x = q & 1u ? (w + dly_buf[((q >> 1) + 1u) & (DLY_STORE - 1u)]) >> 1 : w;
                fx.dly_lp += mulq15(x - fx.dly_lp, col);
                w = (dly_in[i] >> 1) + mulq15(fx.dly_lp, fb);
                if (fx.dly_w & 1u)
                    dly_buf[(fx.dly_w >> 1) & (DLY_STORE - 1u)] = (int16_t)clamp((fx.dly_acc + w) >> 1, -32768, 32767);
                else
                    fx.dly_acc = w;
            }
#else
            x = dly_buf[(fx.dly_w - dl) & (DLY_LEN - 1u)];
            fx.dly_lp += mulq15(x - fx.dly_lp, col);
            dly_buf[fx.dly_w & (DLY_LEN - 1u)] =
                (int16_t)clamp((dly_in[i] >> 1) + mulq15(fx.dly_lp, fb), -32768, 32767);
#endif
            fx.dly_w++;
            FXB_LOUD(ld, x);
            x = mulq15(x << 1, dmix);
            yl += x;
            yr += x;
        }
        /* reverb: two diffusers, then the four lines */
        o0 = o1 = o2 = o3 = 0;
        if (rr) {
            a = mulq15(rev_in[i], 13000);
            {
                int16_t *c = rev_ap;
                for (k = 0; k < 2u; k++) {
                    int32_t b = c[fx.ap_i[k]], v = a + (b >> 1);
                    c[fx.ap_i[k]] = (int16_t)clamp(v, -32768, 32767);
                    a = b - (v >> 1);
                    if (++fx.ap_i[k] >= REV_AP[k])
                        fx.ap_i[k] = 0;
                    c += REV_AP[k];
                }
            }
            {
                int16_t *c = rev_line;
                int32_t s0, s1, d0, d1, r = ma + (((mb - ma) * (int32_t)i) >> CTL_LOG2);   /* (between the two: never below 0) */
                uint32_t ri = fx.line_i[0] + ((uint32_t)r >> 8), rj;
                if (ri >= L0)                                   /* (the oldest sample is at line_i: reading */
                    ri -= L0;                                   /* past it shortens line 0 by 0..2 REV_MOD) */
                rj = ri + 1u >= L0 ? 0u : ri + 1u;
                o0 = c[ri] + (((c[rj] - c[ri]) * (r & 255) + frnd) >> 8);
                o1 = c[B1 + fx.line_i[1]];
                o2 = c[B2 + fx.line_i[2]];
                o3 = c[B3 + fx.line_i[3]];
                s0 = o0 + o1, d0 = o0 - o1, s1 = o2 + o3, d1 = o2 - o3;   /* Hadamard / 2: each feeds all four */
                if (!frnd) {
                    fx.line_lp[0] += mulq15(((s0 + s1) >> 1) - fx.line_lp[0], lpk);
                    fx.line_lp[1] += mulq15(((d0 + d1) >> 1) - fx.line_lp[1], lpk);
                    fx.line_lp[2] += mulq15(((s0 - s1) >> 1) - fx.line_lp[2], lpk);
                    fx.line_lp[3] += mulq15(((d0 - d1) >> 1) - fx.line_lp[3], lpk);
                    c[fx.line_i[0]] = (int16_t)clamp(mulq15(fx.line_lp[0], g) + a, -32768, 32767);
                    c[B1 + fx.line_i[1]] = (int16_t)clamp(mulq15(fx.line_lp[1], g) - a, -32768, 32767);
                    c[B2 + fx.line_i[2]] = (int16_t)clamp(mulq15(fx.line_lp[2], g) + a, -32768, 32767);
                    c[B3 + fx.line_i[3]] = (int16_t)clamp(mulq15(fx.line_lp[3], g) - a, -32768, 32767);
                } else {                                    /* FREEZE: a loop gain of exactly 1, so no rounding that
                                                             * leans one way (a DC that would grow while held): the
                                                             * halves towards zero, no damping or gain multiply */
                    fx.line_lp[0] = HALF0(s0 + s1), fx.line_lp[1] = HALF0(d0 + d1);
                    fx.line_lp[2] = HALF0(s0 - s1), fx.line_lp[3] = HALF0(d0 - d1);
                    c[fx.line_i[0]] = (int16_t)clamp(fx.line_lp[0] + a, -32768, 32767);
                    c[B1 + fx.line_i[1]] = (int16_t)clamp(fx.line_lp[1] - a, -32768, 32767);
                    c[B2 + fx.line_i[2]] = (int16_t)clamp(fx.line_lp[2] + a, -32768, 32767);
                    c[B3 + fx.line_i[3]] = (int16_t)clamp(fx.line_lp[3] - a, -32768, 32767);
                }
                if (++fx.line_i[0] >= L0) fx.line_i[0] = 0;
                if (++fx.line_i[1] >= REV_LINE[1]) fx.line_i[1] = 0;
                if (++fx.line_i[2] >= REV_LINE[2]) fx.line_i[2] = 0;
                if (++fx.line_i[3] >= REV_LINE[3]) fx.line_i[3] = 0;
            }
            FXB_LOUD(lr, o0);
            FXB_LOUD(lr, o1);
            FXB_LOUD(lr, o2);
            FXB_LOUD(lr, o3);
        }
#if SMK_MESH_BUILD
        if (rret < 32766) {
            o0 = mulq15(o0, rret), o1 = mulq15(o1, rret), o2 = mulq15(o2, rret), o3 = mulq15(o3, rret);
        }
#endif
        wet_l[i] = yl + o0 + o2;
        wet_r[i] = yr + o1 - o3;
        rev_l[i] = o0 + o2;
        rev_r[i] = o1 - o3;
    }
#if SMK_VOC_LEAN
    fxb_done(0, rc, lc, n);
    fxb_done(1, rd, ld, n);
    fxb_done(2, rr, lr, n);
#endif
}

/* one block of the whole mix (shared with tests/hostsim.c): events -> each part
 * -> dist -> SLICER -> level / pan / sends -> drums (-> SLICER) -> buses -> master; out: stereo Q15.
 * The parts and the drums are render units (mix_units below), each adding into an accumulator set: the dry
 * mix and the three sends. Core 0 renders its units into acc[0] and core 1 (cpu1.h) its share into acc[1],
 * added before the buses: integer sums commute, so the output is the same, bit for bit, whatever the split
 * (tests/regress.c gives the golden hashes under every mode of the host double: tests/cpu1_modes.sh). */
static void events_block(uint32_t n);                    /* seq.c */
typedef struct { int32_t l[CTL], r[CTL], sc[CTL], sd[CTL], sr[CTL]; } mixacc_t;   /* dry L, R; chorus, delay, reverb sends */
#if BOARD_SMK37
static void tp_silent_mix(track_t *t, uint32_t k, uint32_t n, mixacc_t *mx);   /* (STEM FX, after punch.c) */
#endif
static mixacc_t acc[2] __attribute__((section(".lowram")));          /* core 0's, core 1's (.lowram: app.ld, main.c) */
static int32_t wet_l[CTL], wet_r[CTL];
static int32_t part_buf[2][CTL] __attribute__((section(".lowram")));   /* a part's scratch, one per core */
static int32_t drum_buf[4][CTL] __attribute__((section(".lowram")));   /* the drums through the drum track's FILTER: L, R,
                                                                        * reverb, delay */

/* ---- mute / solo: a track that goes silent fades out over ~6 ms (and back in) */
#define MUTE_STEP 4096                                  /* Q15 per block: 8 blocks */
static int32_t gain_next(track_t *t)                    /* the track's mute gain at the end of this block */
{
#if SMK_MESH_BUILD
    int32_t to = trk_silent(t) || MESH_LMUTED(t) ? 32767 : 0, a = t->att;   /* (a lane's MUTE: its output only) */
#else
    int32_t to = trk_silent(t) ? 32767 : 0, a = t->att;
#endif
    t->att = a < to ? (to - a > MUTE_STEP ? a + MUTE_STEP : to) : (a - to > MUTE_STEP ? a - MUTE_STEP : to);
    return 32767 - t->att;
}

/* ---- DUCK: every kick (the drum track's KICK / KICK 2) dips the synth parts, which come back over an
 * eighth note: depth G_DUCK, the curve (1 - t / T)^2. drum_on sets drums.kick. */
static struct {
    uint32_t t;                                         /* units since the kick */
    int32_t g0, g1;                                     /* the parts' gain at the block start, end (Q15) */
} duck = {0xFFFFFFFFu, 32767, 32767};

static void duck_block(uint32_t adv)
{
    int32_t depth = song.g[G_DUCK] * 258, x;
    uint32_t len = BEAT_U / 2u;
    duck.g0 = duck.g1;
    if (drums.kick) {
        drums.kick = 0;
        duck.t = 0;
    }
    if (!depth || duck.t >= len) {
        duck.g1 = 32767;
        return;
    }
    x = 32767 - (int32_t)((duck.t << 10) / (len >> 5));      /* 1 - t / T, Q15 (t < len < 2^21) */
    if (x < 0)
        x = 0;
    duck.g1 = 32767 - mulq15(depth, mulq15(x, x));
    duck.t = duck.t + adv < duck.t ? 0xFFFFFFFFu : duck.t + adv;
}

/* ---- the DJ filter: v < 0 a low-pass closing, > 0 a high-pass opening, 0 off. The cutoff glides
 * to the knob (no zipper); at 0 it opens fully, then the filter is bypassed. On the master (G_FILT)
 * and, SLOOP 2.4, on each track (P_TFLT: a synth part's mono signal, the drum track's left, right,
 * reverb send and, 2.5, delay send) */
typedef struct {
    int32_t cut;                                        /* now, 0..127 << 8 (CUTOFF_HZ index) */
    int8_t mode;                                        /* -1 LP, 1 HP, 0 off */
    uint8_t seed;                                       /* (2.6) bit per channel: the LP's state from its next sample */
    int32_t z[4][2];                                    /* the SVF states, per channel */
} djf_t;
static djf_t djf, tflt[NTRK];

/* (2.7.2) the track filter's SVF resonance (tsvf_coef's reso) for the FILTER RESO setting: 40 (clean, as the filter
 * always was) at 0, up to 110 at 10 (a strong but still stable peak; tflt_run leaves 4x headroom for it). The master
 * DJ filter (G_FILT) and the tape TONE keep the fixed 40. */
static int32_t tflt_reso(void) { return 40 + (int32_t)(flt_reso > 10u ? 10u : flt_reso) * 7; }
/* the knob v -> this block's coefficients in *c; 0 = bypassed (nothing to do). reso: tsvf_coef's resonance */
static TAILINL int djf_block(djf_t *f, int32_t v, tsvf_t *c, int32_t reso)
{
    int32_t to;
    if (v < 0 && f->mode >= 0) {                        /* (switching side: from open) */
        f->mode = -1;
        f->cut = 127 << 8;
        memset(f->z, 0, sizeof f->z);
        f->seed = 15;                                   /* (2.6) the low-pass starts where the signal is: from rest
                                                         * its output began at 0 under a sounding note (a click) */
    } else if (v > 0 && f->mode <= 0) {
        f->mode = 1;
        f->cut = 0;
        memset(f->z, 0, sizeof f->z);
    }
    if (!f->mode)
        return 0;
    to = f->mode < 0 ? (v < 0 ? (127 << 8) + v * 90 * 4 : 127 << 8) : (v > 0 ? v * 90 * 4 : 0);
    f->cut += clamp(to - f->cut, -384, 384);            /* ~1.5 index a block */
    if (!v && f->cut == to) {
        f->mode = 0;                                    /* fully open again: off */
        return 0;
    }
    tsvf_coef(c, f->cut, reso);
    return 1;
}
#if SMK_CEM
/* SMK-37, the vocoder builds: a track's FILTER as HOME > TRACK FILTER's CEM / LADDER (smk_cem.h; SVF: as it was). The same
 * knob, glide and sides (djf_block): the low-pass from the four stages (or stage 2: SLOPE 12), the high-pass by pole
 * mixing (4-pole); RESO from FILTER RESO (0 .. 10 -> RES 0 .. 120: up to the edge of self-oscillation). Stages 1, 2 in
 * z[ch], 3, 4 here. T3 vocoding: its ENV > FLT, LFO > FLT move this filter (tflt_off: voice.c voc_ocut), the carrier's
 * left open (cem-filter-spec.md §5) */
static int32_t tcz[NTRK][4][2];
static cem_t tcc[NTRK];
static uint8_t tct_seen[NTRK];
static int32_t tflt_off[NTRK];
static int tflt_block(djf_t *f, int32_t v, tsvf_t *c)
{
    uint32_t k = (uint32_t)(f - tflt) % NTRK, ty = cem_tt[k] % TFT_N;
    int8_t m0 = f->mode;
    int r;
    if (ty != tct_seen[k]) {                            /* (a new TYPE: from rest) */
        tct_seen[k] = (uint8_t)ty;
        memset(f->z, 0, sizeof f->z), memset(tcz[k], 0, sizeof tcz[k]);
    }
    r = djf_block(f, v, c, tflt_reso());
    if (f->mode != m0)
        memset(tcz[k], 0, sizeof tcz[k]);               /* (a side switched: as djf_block's own stages) */
    if (r && (ty || tflt_off[k])) {
        int32_t cut = clamp(f->cut + tflt_off[k], 0, 127 << 8);
        if (ty)
            cem_coef(&tcc[k], cut, (int32_t)(flt_reso > 10u ? 10u : flt_reso) * 12, ty == TFT_LADDER, CEM_ONE, CEM_ONE / 4);
        else
            tsvf_coef(c, cut, tflt_reso());
    }
    return r;
}
#define TFLT_BLOCK(f, v, c) tflt_block((f), (v), (c))
/* n samples of channel ch (the signal at 4x, as tflt_run's) through the CEM / LADDER */
static void tflt_cem(djf_t *f, uint32_t k, int32_t *b, uint32_t n, uint32_t ch)
{
    int32_t s4[4], *z = f->z[ch & 3u], *z2 = tcz[k][ch & 3u];
    const cem_t *c = &tcc[k];
    uint32_t i;
    s4[0] = z[0], s4[1] = z[1], s4[2] = z2[0], s4[3] = z2[1];
    if ((f->seed >> ch) & 1u) {
        f->seed &= (uint8_t)~(1u << ch);
        if (f->mode < 0 && n)                           /* (the low-pass at rest on this input: from it, no click) */
            s4[0] = s4[1] = s4[2] = s4[3] = (clamp(b[0], -560000, 560000) << 7) / 4;
    }
    if (f->mode > 0)
        for (i = 0; i < n; i++) {
            int32_t hp;
            (void)cem_tick(s4, c, clamp(b[i], -560000, 560000) << 7, &hp);
            b[i] = hp >> 7;
        }
    else
        for (i = 0; i < n; i++)
            b[i] = cem_tick(s4, c, clamp(b[i], -560000, 560000) << 7, 0) >> 7;
    z[0] = s4[0], z[1] = s4[1], z2[0] = s4[2], z2[1] = s4[3];
}
#else
#define TFLT_BLOCK(f, v, c) djf_block((f), (v), (c), tflt_reso())
#endif
/* n samples of channel ch through the filter (x within +-140000) */
static TAILINL void djf_run(djf_t *f, const tsvf_t *c, int32_t *b, uint32_t n, uint32_t ch)
{
    uint32_t i;
    int32_t *z = f->z[ch];
    if ((f->seed >> ch) & 1u) {
        f->seed &= (uint8_t)~(1u << ch);
        if (f->mode < 0 && n) {
            z[0] = 0;                                   /* at rest on this input: the output is it (DC: exact) */
            z[1] = clamp(b[0], -140000, 140000);
        }
    }
    for (i = 0; i < n; i++) {
        int32_t x = clamp(b[i], -140000, 140000), y = tsvf_lp(c, x, &z[0], &z[1]);
        b[i] = f->mode < 0 ? y : x - y;
    }
}
/* a track's filter on a signal at 4x its level (b >> 2 into the filter's range, back << 2) */
static void tflt_run(djf_t *f, const tsvf_t *c, int32_t *b, uint32_t n, uint32_t ch)
{
    uint32_t i;
#if SMK_CEM
    if (cem_tt[(uint32_t)(f - tflt) % NTRK] % TFT_N) {
        tflt_cem(f, (uint32_t)(f - tflt) % NTRK, b, n, ch);
        return;
    }
#endif
    for (i = 0; i < n; i++)
        b[i] >>= 2;
    djf_run(f, c, b, n, ch);
    for (i = 0; i < n; i++)
        b[i] <<= 2;
}

/* INSERT (SLOOP 2.6, after Felucca 1.5 by Leo Kuroshita, Discussions #78 and #177): one effect per track, after DIST
 * and before the SLICER, with a dry / wet MIX. TYPE (P_ITYPE, N_ITYPE; stored, append-only) and its three values A B C
 * (P_IA .. P_IC, what they mean: params.c ins_desc):
 *   SOFT HARD FOLD FUZZ  DRIVE (1x .. ~13x, squared), TONE (two one-pole low-passes at F_CUTOFF), LEVEL (F_DB, as the
 *                        track's LEVEL: 112 is 0 dB). A slow low cut in front (~27 Hz), a DC blocker after (FUZZ is
 *                        lopsided). SOFT tanh, HARD a flat clip at a voice's level, FOLD a triangle folder (the wave
 *                        reflected at +-16384: every fold more harmonics), FUZZ a hard top and a soft, halved bottom;
 *   CRUSH                BITS (1 .. 16, of a voice's full scale), RATE (a held sample, 689 Hz .. 44.1 kHz, INS_HOLD:
 *                        aliasing as the old samplers), LPF (two one-pole low-passes at F_CUTOFF after them);
 *   PHASR                RATE (F_LFOHZ), DEPTH (the sweep around ~850 Hz: 0 still .. the whole 150 Hz .. 4.8 kHz),
 *                        FDBK (0 .. 0.7): four all-pass stages, mono, per track;
 *   FLANG CHOR           RATE, DEPTH, FDBK: a 256-sample line per track (5.8 ms); FLANG swept 0.25 .. 5 ms (a squared
 *                        triangle), feedback 0 .. 0.85; CHOR a sine around 3.2 ms (+-2.3 ms at DEPTH 127), feedback
 *                        0 .. 0.4. A DC blocker on the swept copy (a clipped loud input is lopsided).
 * The swept ones are the pedals': their wet is (dry + swept) / 2, the notches need both, so MIX 100 % is the whole
 * effect and less a lighter one. MIX (P_IMIX) blends dry and wet linearly; MIX 0 or TYPE OFF: the track bit for bit
 * as before (nothing runs). MIX glides (2.9 ms, SL_SLOPE); a TYPE change fades the old one out, clears the state,
 * fades the new one in; so does a start from MIX 0 (no stale line or filter).
 * The drum track (SLOOP): its left, right, reverb send and delay send each through their own state, the same settings
 * (fx.c mix_block). State in RAM (.bss): 580 B a channel; noinline, its own loops */
enum { IT_OFF, IT_SOFT, IT_HARD, IT_FOLD, IT_FUZZ, IT_CRUSH, IT_PHASER, IT_FLANGER, IT_CHORUS, IT_N };
_Static_assert(IT_N == sizeof N_ITYPE / sizeof N_ITYPE[0], "the INSERT's types as params.c names them");
#define IL_LEN 256u                     /* FLANG / CHOR: the line, samples (a power of 2: masked) */
#define PH_ST 4u                        /* PHASR: all-pass stages (two notches, the classic pedal's) */
static const uint8_t INS_HOLD[16] = {64, 48, 40, 32, 24, 20, 16, 12, 10, 8, 6, 5, 4, 3, 2, 1};   /* CRUSH RATE */
/* PHASR: the stages' coefficient over the sweep (Q14), 33 points */
static const int16_t PH_A[33] = {
    -16038, -15998, -15955, -15906, -15853, -15793, -15727, -15653, -15572, -15481, -15381, -15270, -15147, -15012,
    -14862, -14696, -14514, -14313, -14092, -13849, -13582, -13290, -12970, -12621, -12240, -11825, -11375, -10886,
    -10356, -9784, -9166, -8500, -7783,
};
typedef struct {
    int32_t w;                          /* the wet share now, Q15 */
    uint8_t type;                       /* the type running */
    uint8_t cnt;                        /* CRUSH: samples left of the held one */
    uint16_t wp;                        /* FLANG / CHOR: the line's next write */
    uint32_t ph;                        /* the sweep's phase */
    int32_t hp, lp1, lp2, dc, hold;     /* low cut (Q8), the two low-passes, DC blocker (Q8), CRUSH's held sample */
    int32_t px[PH_ST], py[PH_ST], fb;   /* PHASR: each stage's last input and output, the fed back */
    int16_t line[IL_LEN];               /* FLANG / CHOR, at a quarter (headroom) */
} ins_t;
/* (in .bss, not the pool: tools/build.py keeps 8 KiB of the pool spare; RAM has room) */
static ins_t ins[NPART + 4u];                    /* the parts; the drum track's L, R, REV, DLY */

static inline int32_t ins_mixq(int32_t m) { return m >= 127 ? 32768 : m <= 0 ? 0 : m * 258; }   /* MIX -> Q15 */
static inline int32_t ins_mix(int32_t x, int32_t y, int32_t w) { return w == 32768 ? y : x + mulq16(y - x, (uint32_t)w << 1); }
static inline uint32_t ins_tri(uint32_t q) { uint32_t t = q >> 16; return t < 32768u ? t << 1 : (65535u - t) << 1; }
/* the one-pole low-pass (topology-preserving) coefficient of cutoff index c, Q16: G = g / (1 + g), g = tan(pi fc / FS) */
static int32_t ins_lpk(int32_t c)
{
    uint32_t g = SVF_G[clamp(c, 0, 127)];
    return (int32_t)((g << 16) / (4096u + g));
}
/* the drives' and CRUSH's shape of v (a voice's full scale 32768; v already through DRIVE) */
static inline int32_t ins_shape(uint32_t ty, int32_t v, uint32_t sh)
{
    switch (ty) {
    case IT_SOFT:
        return softclip(v);
    case IT_HARD:
        return clamp(v, -24000, 24000);
    case IT_FOLD: {
        int32_t u = (int32_t)((uint32_t)(v + 16384) & 0xFFFFu) - 32768;   /* a triangle of period 65536: +-16384 */
        u = 16384 - (u < 0 ? -u : u);
        return u + (u >> 1);                            /* x 1.5 (no divide) */
    }
    case IT_FUZZ:
        return v > 0 ? (v > 20000 ? 20000 : v) : softclip(v) >> 1;
    case IT_CRUSH:                                      /* sh: 16 - BITS; to the nearest step */
        return sh ? ((v + (1 << (sh - 1u))) >> sh) << sh : v;
    default:
        return v;
    }
}
static inline uint32_t ins_bits_sh(int32_t a) { return 15u - (uint32_t)(clamp(a, 0, 127) >> 3); }   /* BITS 1..16 */

/* SOFT .. FUZZ: low cut -> DRIVE -> shape -> TONE -> LEVEL -> DC blocker; CRUSH: held sample -> bits -> LPF. The state
 * in locals for the block (b may alias it as far as the compiler knows: no load / store a sample), written back */
static __attribute__((noinline)) void ins_drive(ins_t *s, const int16_t *p, int32_t *b, uint32_t n, int32_t tw)
{
    uint32_t i, ty = s->type, sh = ins_bits_sh(p[P_IA]);
    uint32_t hold = INS_HOLD[clamp(p[P_IB], 0, 127) >> 3];
    int32_t a = clamp(p[P_IA], 0, 127), g = 4096 + a * a * 3;   /* DRIVE, Q12: 1x .. 12.8x, gentle at first */
    int32_t w = s->w, lp1 = s->lp1, lp2 = s->lp2, x, y, v;
    if (ty == IT_CRUSH) {
        uint32_t k = (uint32_t)ins_lpk(p[P_IC]), cnt = s->cnt;
        int32_t hd = s->hold;
        for (i = 0; i < n; i++) {
            x = b[i];
            w += clamp(tw - w, -SL_SLOPE, SL_SLOPE);
            if (!cnt) {
                hd = ins_shape(IT_CRUSH, clamp(x, -262144, 262143), sh);
                cnt = hold;
            }
            cnt--;
            y = hd << 4;                                /* (x16: the low cutoffs' rounding leaves no offset) */
            v = mulq16(y - lp1, k);                     /* LPF: two one-pole low-passes */
            y = v + lp1;
            lp1 = y + v;
            v = mulq16(y - lp2, k);
            y = v + lp2;
            lp2 = y + v;
            b[i] = ins_mix(x, (y + 8) >> 4, w);
        }
        s->cnt = (uint8_t)cnt;
        s->hold = hd;
    } else {
        uint32_t k = (uint32_t)ins_lpk(p[P_IB]);
        int32_t lvl = LEVEL_Q12[p[P_IC] & 127], hp = s->hp, dc = s->dc;
        for (i = 0; i < n; i++) {
            x = b[i];
            w += clamp(tw - w, -SL_SLOPE, SL_SLOPE);
            hp += ((x << 8) - hp) >> 8;                 /* ~27 Hz low cut (Q8: no offset left by the rounding) */
            v = clamp(x - (hp >> 8), -230000, 230000);
            y = ins_shape(ty, ((v >> 3) * g) >> 9, 0) << 4;   /* (>> 3 first: 32 bits; x16 as CRUSH) */
            v = mulq16(y - lp1, k);                     /* TONE: two one-pole low-passes */
            y = v + lp1;
            lp1 = y + v;
            v = mulq16(y - lp2, k);
            y = v + lp2;
            lp2 = y + v;
            y = (((y + 8) >> 4) * lvl) >> 12;           /* LEVEL */
            dc += ((y << 8) - dc) >> 9;                 /* DC blocker, ~14 Hz (FUZZ's lopsided halves) */
            b[i] = ins_mix(x, y - (dc >> 8), w);
        }
        s->hp = hp;
        s->dc = dc;
    }
    s->w = w;
    s->lp1 = lp1;
    s->lp2 = lp2;
}

/* PHASR, FLANG, CHOR: the sweep at RATE (one LFO per state), DEPTH, FDBK; the state in locals for the block */
static __attribute__((noinline)) void ins_swept(ins_t *s, const int16_t *p, int32_t *b, uint32_t n, int32_t tw)
{
    uint32_t i, inc = LFO_INC[clamp(p[P_IA], 0, 127)] / CTL, dep = (uint32_t)clamp(p[P_IB], 0, 127);
    int32_t c = clamp(p[P_IC], 0, 127), w = s->w, dc = s->dc;
    if (s->type == IT_PHASER) {                         /* the coefficients a block at a time (at its middle) */
        uint32_t tr = ins_tri(s->ph + (n >> 1) * inc), q = 32768u + (uint32_t)(((int32_t)tr - 32768) * (int32_t)dep / 127);
        int32_t a = PH_A[q >> 11] + (((PH_A[(q >> 11) + 1u] - PH_A[q >> 11]) * (int32_t)(q & 2047u)) >> 11);
        int32_t fbk = c * 180, fb = s->fb;              /* 0 .. 0.7, Q15 */
        int32_t x0 = s->px[0], x1 = s->px[1], x2 = s->px[2], x3 = s->px[3];
        int32_t y0 = s->py[0], y1 = s->py[1], y2 = s->py[2], y3 = s->py[3];
        _Static_assert(PH_ST == 4u, "ins_swept: four all-pass stages");
        for (i = 0; i < n; i++) {
            int32_t x = b[i], u = clamp((x + 4) >> 3, -16383, 16383) + ((fb * fbk + 16384) >> 15), y;
            w += clamp(tw - w, -SL_SLOPE, SL_SLOPE);
            /* y = a (u - y1) + u1, four times */
            y = clamp(x0 + ((a * (u - y0) + 8192) >> 14), -65535, 65535), x0 = u, y0 = y, u = y;
            y = clamp(x1 + ((a * (u - y1) + 8192) >> 14), -65535, 65535), x1 = u, y1 = y, u = y;
            y = clamp(x2 + ((a * (u - y2) + 8192) >> 14), -65535, 65535), x2 = u, y2 = y, u = y;
            y = clamp(x3 + ((a * (u - y3) + 8192) >> 14), -65535, 65535), x3 = u, y3 = y;
            fb = clamp(y, -32767, 32767);
            y <<= 2;                                    /* (y: at an eighth) */
            dc += ((y << 8) - dc) >> 9;                 /* DC blocker, ~14 Hz (a clipped loud input is lopsided) */
            b[i] = ins_mix(x, (x >> 1) + y - (dc >> 8), w);   /* (dry + all-passed) / 2 */
        }
        s->px[0] = x0, s->px[1] = x1, s->px[2] = x2, s->px[3] = x3;
        s->py[0] = y0, s->py[1] = y1, s->py[2] = y2, s->py[3] = y3;
        s->fb = fb;
        s->ph += n * inc;
    } else {
        int32_t chorus = s->type == IT_CHORUS, fbk = c * (chorus ? 103 : 219);   /* 0 .. 0.4 / 0 .. 0.85, Q15 */
        uint32_t dq = dep * 516u, ph = s->ph, wp = s->wp; /* DEPTH, Q16 */
        int16_t *line = s->line;
        for (i = 0; i < n; i++, ph += inc) {
            int32_t x = b[i], r0, r1, v, fr;
            uint32_t d;                                 /* the delay, Q16 samples */
            w += clamp(tw - w, -SL_SLOPE, SL_SLOPE);
            if (chorus) {
                d = (uint32_t)((140 << 16) + ((osc_sine(ph) * (int32_t)dep * 50) >> 5));   /* 3.2 +- 2.3 ms */
            } else {
                uint32_t tr = ins_tri(ph), sw = (tr * tr) >> 16;   /* longer near the short end */
                d = (11u << 16) + 209u * (((sw >> 1) * dq) >> 15);  /* 0.25 .. 5 ms */
            }
            r0 = (int32_t)(wp - (d >> 16)) & (int32_t)(IL_LEN - 1u);
            r1 = (r0 - 1) & (int32_t)(IL_LEN - 1u);
            fr = (int32_t)((d >> 1) & 0x7FFFu);
            v = line[r0] + (((line[r1] - line[r0]) * fr) >> 15);
            line[wp] = (int16_t)clamp((x >> 2) + softclip(mulq15(v, fbk)), -32767, 32767);
            wp = (wp + 1u) & (IL_LEN - 1u);
            v <<= 1;                                    /* (v: at a quarter) */
            dc += ((v << 8) - dc) >> 9;                 /* DC blocker (the line's clip on a loud lopsided wave) */
            b[i] = ins_mix(x, (x >> 1) + v - (dc >> 8), w);   /* (dry + delayed) / 2 */
        }
        s->ph = ph;
        s->wp = (uint16_t)wp;
    }
    s->w = w;
    s->dc = dc;
}

/* the INSERT of the settings p on one channel b through state s: 1 while it runs (or fades out); 0: dry, bit for bit */
static __attribute__((noinline)) int ins_run(ins_t *s, const int16_t *p, int32_t *b, uint32_t n)
{
    int32_t ty = clamp(p[P_ITYPE], 0, IT_N - 1), tw;
    if (s->type != ty && !s->w)                         /* faded out: the new type from rest */
        s->type = (uint8_t)ty;
    tw = s->type == ty && ty ? ins_mixq(p[P_IMIX]) : 0;
    if (!s->w) {
        if (!tw)
            return 0;                                   /* dry: bit for bit */
        memset(s, 0, sizeof *s);                        /* starting: no stale line or filter */
        s->type = (uint8_t)ty;
    }
    if (s->type >= IT_PHASER)
        ins_swept(s, p, b, n, tw);
    else
        ins_drive(s, p, b, n, tw);
    return s->w != 0;
}
/* a part's INSERT on its block b (mix_part): nothing while TYPE is OFF or MIX is 0 and faded */
static void track_insert(track_t *t, int32_t *b, uint32_t n)
{
    t->ins_run = (uint8_t)ins_run(&ins[(uint32_t)(t - trk) % NPART], t->p, b, n);
}
/* the INSERT at rest at once (mix_part: TYPE turned OFF while the part was silent, its fade never ran) */
static __attribute__((noinline)) void ins_rest(track_t *t)
{
    memset(&ins[(uint32_t)(t - trk) % NPART], 0, sizeof(ins_t));
    t->ins_run = 0;
}

/* one synth part into the dry mix and the sends; a part with no voice sounding costs
 * the LFO tick and a cleared buffer only (after the DIST tail has run out) */
static void mix_part_run(track_t *t, uint32_t n, mixacc_t *mx, int32_t *b);
/* (2.6) a preset's fade (voice.c sound_change): the whole part rendered with the sound it had, then the new one back.
 * The sound set aside per core, as part_buf is (a part may fade on each core at once) */
static void mix_part(track_t *t, uint32_t n, mixacc_t *mx, int32_t *b)   /* into the set mx, through the scratch b */
{
    static int16_t pnew[2][P_COUNT] __attribute__((section(".lowram")));
    int16_t *pn = pnew[mx != &acc[0]];
    if (!(t->pold && t->xf_on && t->xf)) {
        mix_part_run(t, n, mx, b);
        return;
    }
    memcpy(pn, t->p, sizeof pnew[0]);
    memcpy(t->p, t->p_old, sizeof t->p);
    mix_part_run(t, n, mx, b);
    memcpy(t->p, pn, sizeof pnew[0]);
}
#if BOARD_SMK37
/* HOME > USB > STEREO PAIR (SYNTHS+RET; harmoniser-spec.md §10c): channels 5-6 one source in stereo (a track after its
 * pan, the drums at their sounds' pans), the effects return mono in the channel it left; RET: as before */
#define SP_RET 0u
#define SP_DRUMS 1u
#define SP_T1 2u
#define SP_T2 3u
#define SP_T3 4u
#define SP_N 5u
static uint8_t smk_pair;
#define SMK_PAIR_STATE 1                               /* (usb.c, ui_menu.c: these are here; a test of either alone
                                                        * declares its own) */
static int32_t stem_pl[CTL] __attribute__((section(".pool"))), stem_pr[CTL] __attribute__((section(".pool")));
#define SP_ON(src) (stem_feed && STEM_SL == 2u && smk_pair == (src))
#endif
#ifdef SMK_HARM
/* the harmoniser's lanes in the tracks (Stage 1c, harmoniser-spec.md §10a): a track's signal after its LEVEL, mute and
 * punch-in through its lane, out as its dry (hb.kd: DRY LEVEL x (1 - WET)) and the voices at their pans, then the
 * track's pan, sends and stem as before */
static int32_t hm_wb[2][3][VOC_MAXN] HM_POOL;          /* each core's: a lane's input, its wet left, right */
static int32_t hm_dwv[3][VOC_MAXN] HM_POOL, hm_dm[VOC_MAXN] HM_POOL;   /* the drum lane's voices apart (the drum channels,
                                                         * §10c-2), the drums after their lane, mono (SYNTHS+RET) */
static uint8_t hm_dran;                                 /* the drum lane ran this block (the stems: the tail) */
static int32_t hm_dkd;                                  /* .. its dry's gain (the tail's stems: no call there) */
/* a track's signal (its scale) into a lane: int16 scale (VOC_VS's inverse) at bank F's gain sg (Q15), with +12 dB of
 * headroom over full scale, INPUT LEVEL's top (§12, 2026-11-14): 1c clamped at full scale here, before INPUT LEVEL
 * (hm_lane), so a loud pluck or the kit's sum was hard-clipped whatever INPUT LEVEL was (1b took the sends unclamped
 * and clamped after INPUT LEVEL). Under full scale the same as before, bit for bit. Bounds: |x >> 4| * 22370 and the
 * lane's in * INPUT LEVEL (<= 131071 * 16306) inside 32 bits */
#define HM_IN_MAX 131071
static inline int32_t hm_in1(int32_t x)                 /* (Build 1.3: hm_in at unity, the lanes' drive since §13o:
                                                         * the same value, one product and a clamp fewer) */
{
    int32_t v = clamp(x >> 4, -95998, 95998);
    return clamp((v * 22370) >> 11, -HM_IN_MAX, HM_IN_MAX);
}
static inline int32_t hm_in(int32_t x, int32_t sg)
{
    int32_t v = clamp(x >> 4, -95998, 95998);
    v = clamp((v * 22370) >> 11, -HM_IN_MAX, HM_IN_MAX);
    return clamp((int32_t)(((int64_t)v * sg) >> 15), -HM_IN_MAX, HM_IN_MAX);
}
#define hm_sc(x, k) ((int32_t)(((int64_t)(x) * (k)) >> 15))   /* (a macro: the tail's stems run in .ram_hot, no calls) */
/* the dry's gain in lane k: bank F's level as an insert amount (0: the track as it is; up to 100, 0 dB: the dry down to
 * WET / DRY's share as the harmony comes in, a crossfade: a throw from bank F does not jump; above 100 the lane only
 * driven harder); the VOICE lane always all in */
/* harmoniser-spec.md §13o: a send lane's (T2, T3, the drums) bank F is its dry / harmony balance, the level held:
 * harmony f, dry 1 - f (f = send / 100, at most 1: 100 the harmony alone), the lane driven at unity. T1: the
 * harmoniser is the track, DRY LEVEL x WET / DRY (hb.kd) and its wet whole */
static inline int32_t hm_wet(uint32_t k)            /* (§13p: T1's balance too, bank F's T1 column: hm_wd) */
{
    int32_t f = k == HL_VOICE ? hm_wd : (int32_t)hm_send[k & 3u];
    return (f > 100 ? 100 : f < 0 ? 0 : f) * 32768 / 100;
}
static inline int32_t hm_kd(uint32_t k)             /* the dry: (1 - f) x DRY LEVEL (G3: every track's dry trim);
                                                     * IN / OUT = OUT: the dry whole */
{
    return hb.byp ? 32768 : hm_sc(32768 - hm_wet(k), hb.kd);
}
/* the insert order (harmoniser-spec.md §13e, the owner's choice 2026-11-14): track -> chain -> lane -> LEVEL -> pan /
 * sends / stem / mix. A lane track's LEVEL (its glide) and mute x DUCK act on the lane's output, the dry share and the
 * voices, so bank F alone drives the lane, the fader sets the result, and the fader down cuts the harmony's tail too */
typedef struct {
    int32_t l0, dl;                                     /* LEVEL, Q12, its glide over the block (dl a sample) */
    int32_t ga, gb;                                     /* mute x DUCK, Q15, the block's start, end */
} hm_post_t;
static inline int32_t hm_post(int32_t x, int32_t lv, int32_t g)   /* (as the chain's: LEVEL, then mute x DUCK) */
{
    x = MULQ12R(x, lv, 2);
    if (g < 32767)
        x = MULQ12R(x, g >> 3, 4);
    return x;
}
static void hm_insert(uint32_t k, const int32_t *x, uint32_t n, mixacc_t *mx, int32_t gl0, int32_t dgl, int32_t gr0,
                      int32_t dgr, int32_t c, int32_t d, int32_t r, int32_t xmax, int32_t *st, const hm_post_t *pg,
                      int32_t *pk)
{
    int32_t(*wb)[VOC_MAXN] = hm_wb[mx != &acc[0]];
    int32_t *in = wb[0], *wl = wb[1], *wr = wb[2], sg = hm_wet(k), kd = hm_kd(k), sg0, kd0;   /* (sg: the harmony's
                                                         * share now, §13o; the lane driven at unity) */
    int32_t *pl = 0, *pr = 0;
    hm_lane_t *L = &hm_ln[k % HL_N];
    uint32_t i, mo = (hm_lmask >> (k % HL_N)) & 1u;    /* (§13v-6) */
    const int32_t li = k == HL_VOICE ? 4096 : (int32_t)LEVEL_Q12[hm_lin[k % HL_N] & 127];   /* (LANE IN, §14) */
    if (n > VOC_MAXN)
        n = VOC_MAXN;
    if (!L->run || !L->rok)                             /* (§13c: the send and the dry's share ramped across the block) */
        L->rsg = sg, L->rkd = kd;
    sg0 = L->rsg, kd0 = L->rkd, L->rsg = sg, L->rkd = kd;
    {
        uint32_t loud = 0;                              /* (§13f: the dry above the floor this block) */
        for (i = 0; i < n; i++) {
            in[i] = (hm_in1(x[i]) * li) >> (12 + HM_HEAD);   /* (§13o: at unity, now LANE IN's level (VOICE's: VOICE IN, in
                                                         * the engine) and the headroom's 6 dB down, §14) */
            loud |= (uint32_t)(x[i] > 8 || x[i] < -8);
        }
#if BOARD_SMK37
        if (SP_ON(SP_T1 + k))
            pl = stem_pl, pr = stem_pr;
#endif
#if SMK_MESH_BUILD
        if (mo_cap && k == HL_VOICE && hm_on)           /* (item 11: HARM's pair, at the voices' pans) */
            pl = mstem[1][0], pr = mstem[1][1];
        else if (mo_cap && ms_line_proc(k))             /* (the LINE's) */
            pl = mstem[2][0], pr = mstem[2][1];
#endif
        uint32_t ran;
        if (k == HL_VOICE && !sg && !hm_int) {          /* (Build 1.3: T1's MIX at 0, SCALE off: none of its lane is
                                                         * heard and no lane needs its tracker; it stops, and starts from
                                                         * silence when the MIX comes up, as a lane turned on) */
            for (i = 0; i < n; i++)
                wl[i] = wr[i] = 0;
            L->run = 0, ran = 0;
        } else {
            if (!L->run)
                hm_lane_start(k);                       /* (hm_lane is in RAM: it calls nothing in the flash, §13v-9) */
            ran = TAIL_FAR(hm_lane)(k, in, wl, wr, 0, n);
        }
        if (!ran && !loud && !tp_on) {                  /* the lane asleep, the dry silent: nothing to hear (the stems,
                                                         * the pair: silence, as they were cleared; with STEM FX the
                                                         * punch below still records and may replay) */
            if (st)
                for (i = 0; i < n; i++)
                    st[i] = 0;
            return;
        }
    }
#if SMK_MESH_BUILD
    const int32_t *hs = 0;                              /* (a filter slot on HARM OUT: the voices before the blend, PRE in
                                                         * place; POST: the unfiltered pair the sends hear, left then right
                                                         * VOC_MAXN on) */
    if (k == HL_VOICE && (msl_where & (1u << MSW_HARM)))
        hs = msl_stereo(MSW_HARM, wl, wr, n, 1);
#endif
    for (i = 0; i < n; i++) {
        int32_t lv = pg->l0 + pg->dl * (int32_t)i, g = pg->ga + (((pg->gb - pg->ga) * (int32_t)i) >> CTL_LOG2);
        int32_t wq = sg0 + (((sg - sg0) * (int32_t)i) >> 5);   /* (§13o: the harmony's share, ramped) */
        int32_t kq = kd0 + (((kd - kd0) * (int32_t)i) >> 5), gp = g < 32767 ? g : 32768;
        /* (Build 1.2: the blend, LEVEL and mute x DUCK folded into one gain a path, Q15: one product each instead of
         * three; within 1 LSB of the three in turn) */
        int32_t gd = (int32_t)(((int64_t)((kq * (int64_t)lv) >> 12) * gp) >> 15);
        int32_t gw = (int32_t)(((int64_t)((wq * (int64_t)lv) >> 12) * gp) >> 15) << HM_HEAD;   /* (the headroom back) */
        int32_t xd = hm_sc(x[i], gd), vl = hm_sc(VOC_VS(wl[i]), gw), vr = hm_sc(VOC_VS(wr[i]), gw);
        int32_t m = xd + ((vl + vr) >> 1), xs, gl, gr, ol, orr, a, dq = 32768, e = 0;
#if BOARD_SMK37
        if (tp_on) {                                    /* STEM FX: the punch on the track's mono blend, the last thing
                                                         * before its stem and sends (harmoniser-spec.md §13v-7) */
            e = tp_xs(k % NPART, i, m, &dq);
            if (dq != 32768)
                m = (int32_t)(((int64_t)m * dq) >> 15) + e;
        }
#endif
#if SMK_MESH_BUILD
        if (mesh_ch == MCH_HV && k == HL_VOICE) {      /* (HARM > VOC: into the vocoder's voice, not the mix) */
            mesh_ctap(i, m);
            continue;
        }
#endif
        a = m < 0 ? -m : m;
        if (a > *pk)
            *pk = a;                                    /* (the track's meter: what it sends on, after its fader) */
        if (st)
            st[i] = m;                                  /* its stem: the dry and the voices, mono (punched) */
        xs = clamp(m, -xmax, xmax);
#if SMK_MESH_BUILD
        if (hs)                                         /* (HARM OUT POST: the sends hear the voices unfiltered) */
            xs = clamp(xd + ((hm_sc(VOC_VS(hs[i]), gw) + hm_sc(VOC_VS(hs[VOC_MAXN + i]), gw)) >> 1), -xmax, xmax);
#endif
        if (c)
            mx->sc[i] += mulq15(xs, c);
        if (d)
            mx->sd[i] += mulq15(xs, d);
        if (r)
            mx->sr[i] += mulq15(xs, r);
        gl = gl0 + ((dgl * (int32_t)i) >> CTL_LOG2), gr = gr0 + ((dgr * (int32_t)i) >> CTL_LOG2);
        if (mo) {                                       /* (§13v-6: a mono lane: the blend at the track's pan, as an
                                                         * unlaned track) */
            ol = (m * (gl >> 4) + 128) >> 8, orr = (m * (gr >> 4) + 128) >> 8;
        } else {
            ol = ((xd * (gl >> 4) + 128) >> 8) + vl, orr = ((xd * (gr >> 4) + 128) >> 8) + vr;   /* (the dry at the
                                                         * track's pan, the voices at theirs) */
            if (dq != 32768)                            /* (a punch: each side its dry share, the effect at the pan) */
                ol = (int32_t)(((int64_t)ol * dq) >> 15) + ((e * (gl >> 4) + 128) >> 8),
                orr = (int32_t)(((int64_t)orr * dq) >> 15) + ((e * (gr >> 4) + 128) >> 8);
        }
        mx->l[i] += ol, mx->r[i] += orr;
        if (pl)
            pl[i] = ol, pr[i] = orr;
    }
}
/* a track with its lane on that plays nothing this block (no voice, its tail run out): the lane runs on (its feedback
 * and REPEAT go on sounding), fed the stems' punch-in replay if one plays, else silence */
static void hm_quiet(track_t *t, uint32_t k, uint32_t n, mixacc_t *mx, int32_t *b, int32_t g0, int32_t g1)
{
    int32_t pan = t->p[P_PAN], gl = 4096 - (pan > 0 ? pan * 64 : 0), gr = 4096 + (pan < 0 ? pan * 64 : 0);
    int on = (g0 | g1) != 0;
    int32_t pk = t->peak;
    hm_post_t pg;
    {   /* LEVEL glides here too (the fader acts on the tail; §13e), as mix_part_run's */
        int32_t lvl = expr_gain(LEVEL_Q12[t->p[P_LEVEL] ? clamp(t->p[P_LEVEL] + t->p[P_ED_FX], 1, 127) : 0], k), l0;
        if (!t->mix_on)
            t->lvl = lvl, t->gpl = gl, t->gpr = gr, t->mix_on = 1;
        l0 = t->lvl;
        t->lvl = mix_glide(l0, lvl);
        pg.l0 = l0, pg.dl = (t->lvl - l0) >> CTL_LOG2;
        pg.ga = mulq15(g0, duck.g0), pg.gb = mulq15(g1, duck.g1);
    }
    int32_t c = t->p[P_CHOR] * 258, d = k ? send_thr(t->p[P_DLY] * 258, thr_dly) : 0, r = send_thr(t->p[P_REV] * 258, thr_rev);
    int32_t xmax = c > d ? c : d, *st = 0;
    uint32_t i;
#if BOARD_SMK37
    st = stem_feed ? stem_syn[k % NPART] : 0;
#endif
    (void)on;
    for (i = 0; i < n; i++)
        b[i] = 0;                                       /* (the lane hears silence; STEM FX's punch, its recording and
                                                         * replay, in hm_insert after the lane: §13v-7) */
    xmax = 0x7FFFFFFF / ((xmax > r ? xmax : r) | 1);
    hm_insert(k, b, n, mx, gl, 0, gr, 0, c, d, r, xmax, st, &pg, &pk);
    t->peak = pk;
}
#endif
#if BOARD_SMK37
/* skip silent work (harmoniser-spec.md §13f-1): a track whose fader is at 0 (its LEVEL's glide arrived) and whose
 * engine feeds no lane makes nothing anyone hears: its voices end (inaudible: the level is 0), notes that start while
 * it stays there end at the next block, its SLICER's step clock runs on, so it rejoins in time when the fader comes up */
static int track_skip(track_t *t)
{
    uint32_t i;
#ifdef SMK_HARM
    uint32_t k = (uint32_t)(t - trk);
    if (HM_LANE_ON(k) && hm_send[k & 3u])               /* (the insert order: a downed fader still feeds its lane) */
        return 0;
#endif
#if SMK_MESH_BUILD
    if (t == &trk[VOC_TRK]) {
        ms_pins();                                      /* (track 2's LEVEL is the LINE's: held even while 3 rests) */
        if (ms_drylv() || msd.glv)                      /* (MS LEVEL up: VOC down still renders the MS voice) */
            return 0;
    }
#endif
    if (t->p[P_LEVEL] || !t->mix_on || t->lvl)
        return 0;
    for (i = 0; i < NVOICE; i++)
        t->v[i].active = 0, t->v[i].gate = 0, t->v[i].stage = 0, t->v[i].pend = 0;
    t->nmono = 0, t->tail = 0;
    return 1;
}
#endif
static void mix_part_run(track_t *t, uint32_t n, mixacc_t *mx, int32_t *b)
{
    uint32_t i;
    int32_t g0 = 32767 - t->att, g1 = gain_next(t);
#if SMK_MESH_BUILD
    if (t == &trk[VOC_TRK])
        msd.pk = msd.vpk = 0;                           /* (the meters: nothing unless it mixes below) */
#endif
#if BOARD_SMK37
    if (track_skip(t)) {
        slicer_track(t, 0, n);                          /* (the step clock runs on) */
        if (tp_on)
            tp_zero((uint32_t)(t - trk) % NPART, n);    /* (its ring records what is heard: nothing) */
        t->peak = 0;
        return;
    }
#endif
    if (track_render(t, b, n))
        t->tail = t->p[P_ITYPE] ? 64 : 16, t->ins_xt = 0;              /* blocks of DIST / INSERT state to run out after the last
                                                         * voice (the INSERT's: 46 ms, a flanger's feedback) */
    else if ((!t->tail || !(t->p[P_DIST] | t->p[P_ITYPE]) || !--t->tail) && !slicer_busy(t) &&
             !(t->ins_run && t->ins_res > 16u && t->ins_xt < 255u && ++t->ins_xt)) {   /* (2.6: the INSERT's DC
                                                         * blocker run out first, up to 255 blocks more: no step) */
        slicer_track(t, 0, n);                          /* (the SLICER's step clock runs on) */
        if (t->ins_run && !t->p[P_ITYPE])
            ins_rest(t);                                /* TYPE OFF while silent: no fade-out left for the next note */
#ifdef SMK_HARM
        if (HM_LANE_ON((uint32_t)(t - trk))) {
            hm_quiet(t, (uint32_t)(t - trk), n, mx, b, g0, g1);
            return;
        }
#endif
#if BOARD_SMK37
        if (tp_on && g0 | g1) {                         /* STEM FX: a punch-in replays the track's past, its ring
                                                         * records the silence */
            if (tp_live)
                tp_silent_mix(t, (uint32_t)(t - trk) % NPART, n, mx);
            else
                tp_zero((uint32_t)(t - trk) % NPART, n);
        } else if (tp_on) {
            tp_zero((uint32_t)(t - trk) % NPART, n);
        }
#endif
        return;
    }
    if (!g0 && !g1
#if SMK_MESH_BUILD
        && !(t == &trk[VOC_TRK] && (msd.glv || (ms_drylv() && !msd.mute)))   /* (track 3 muted, VOC's lane: the dry MS
                                                         * voice still heard; MS LEVEL raised too, or its glide, which
                                                         * runs below, never left 0: 2026-12-07) */
#endif
        ) {                                             /* silent (MUTE / SOLO): the voices run, nothing is heard */
        slicer_track(t, 0, n);
#if BOARD_SMK37
        if (tp_on)
            tp_zero((uint32_t)(t - trk) % NPART, n);    /* (its ring records what is heard: nothing) */
#endif
        return;
    }
    {
        int32_t lvl = expr_gain(LEVEL_Q12[t->p[P_LEVEL] ? clamp(t->p[P_LEVEL] + t->p[P_ED_FX], 1, 127) : 0], (uint32_t)(t - trk)), pan = t->p[P_PAN];   /* (+ the sound's trim: 1/2 dB steps, as LEVEL's) */
        int32_t gl = 4096 - (pan > 0 ? pan * 64 : 0), gr = 4096 + (pan < 0 ? pan * 64 : 0);
        int32_t c = t->p[P_CHOR] * 258, d = send_thr(t->p[P_DLY] * 258, thr_dly), r = send_thr(t->p[P_REV] * 258, thr_rev);
        int32_t pk = t->peak;
#ifdef SMK_HARM
        if (hm_on && t == &trk[0])
            d = 0;                                      /* (HARMONY: no DELAY SEND on T1, the H949 is the delay) */
#endif
        int32_t xmax = c > d ? c : d;
        int32_t ga = mulq15(g0, duck.g0), gb = mulq15(g1, duck.g1);   /* mute x duck, ramped over the block */
        xmax = 0x7FFFFFFF / ((xmax > r ? xmax : r) | 1);   /* sends: loud chords at a high LEVEL */
        TIM_VOC_T(tc);                                  /* (SMK_TIMING: the chain's parts, smk_timing.h TS_P1 / TS_M1) */
        track_dist(t, b, n);
        if (t->p[P_ITYPE] | t->ins_run) {
            track_insert(t, b, n);                      /* the INSERT (2.6): off, nothing */
            t->ins_res = (uint16_t)(b[n - 1u] < 0 ? (-b[n - 1u] > 65535 ? 65535 : -b[n - 1u])
                                                  : (b[n - 1u] > 65535 ? 65535 : b[n - 1u]));   /* (its tail's end) */
        }
        slicer_track(t, b, n);                          /* slicer.c: before the level, pan and sends */
        {
            tsvf_t fc;                                  /* the track's FILTER (P_TFLT), after the SLICER */
            djf_t *f = &tflt[(uint32_t)(t - trk) % NTRK];
#if SMK_CEM
            tflt_off[(uint32_t)(t - trk) % NTRK] = VOC_TRK_AUDIO(t) && voc_mode % VM_N == VM_SAW ? voc_ocut : 0;
#endif
#if SMK_UAC_IN_PROBE
            if (
#if !SMK_CEM                                            /* (the filter build: T3's FILTER on the vocoder's output,
                                                         * cem-filter-spec.md §5; CARRIER CUTOFF in the menu only) */
                !(VOC_TRK_AUDIO(t) && voc_mode % VM_N == VM_SAW) &&   /* (track 3 vocoding: no FILTER; its fader and
                                                         * FX's K4 are CARRIER CUTOFF, the owner 2026-11-02) */
#endif
#ifdef SMK_HARM
                !HM_T(t) &&                             /* (HARMONY: no FILTER; its fader is PITCH, smk_harm.h) */
#endif
                1)
#endif
            if (TFLT_BLOCK(f, t->p[P_TFLT], &fc))
                tflt_run(f, &fc, b, n, 0);
        }
        TIM_LAP(TS_P1 + (uint32_t)(t - trk) % NPART, tc);
        int32_t lvl0, dl, gl0, dgl, gr0, dgr;          /* (2.7) LEVEL (and a new sound's trim) and PAN glide (drums.c
                                                         * mix_glide), ramped sample by sample inside the block */
        if (!t->mix_on)
            t->lvl = lvl, t->gpl = gl, t->gpr = gr, t->mix_on = 1;
        lvl0 = t->lvl, gl0 = t->gpl, gr0 = t->gpr;
        t->lvl = mix_glide(lvl0, lvl), t->gpl = mix_glide(gl0, gl), t->gpr = mix_glide(gr0, gr);
        dl = (t->lvl - lvl0) >> CTL_LOG2, dgl = t->gpl - gl0, dgr = t->gpr - gr0;
#if BOARD_SMK37
        int32_t *st = stem_feed ? stem_syn[(uint32_t)(t - trk) % NPART] : 0;   /* (the stems: this track's) */
        int32_t *ppl = SP_ON(SP_T1 + (uint32_t)(t - trk)) ? stem_pl : 0, *ppr = stem_pr;
#if SMK_MESH_BUILD
        if (mo_cap && t == &trk[VOC_TRK])               /* (item 11: VOC's pair, the vocoded voice at the track's pan) */
            ppl = mstem[0][0], ppr = mstem[0][1];
        else if (mo_cap && ms_line_proc((uint32_t)(t - trk)))   /* (the LINE's) */
            ppl = mstem[2][0], ppr = mstem[2][1];
#endif
#endif
#ifdef SMK_HARM
        if (HM_LANE_ON((uint32_t)(t - trk))) {          /* its lane (§13e, the insert order): the chain's output (the
                                                         * punch-in) through the lane; LEVEL, mute x DUCK after it, then
                                                         * the pan, sends and stem (hm_insert) */
            hm_post_t pg;
            pg.l0 = lvl0, pg.dl = dl, pg.ga = ga, pg.gb = gb;   /* (STEM FX: the punch in hm_insert, after the
                                                         * lane and LEVEL, §13v-7) */
            hm_insert((uint32_t)(t - trk), b, n, mx, gl0, dgl, gr0, dgr, c, d, r, xmax, st, &pg, &pk);
            TIM_LAP(TS_M1 + (uint32_t)(t - trk) % NPART, tc);
            t->peak = pk;
            return;
        }
#endif
#if SMK_MESH_BUILD
        const int32_t *md = 0, *bs = 0;                 /* track 3: MS LEVEL's dry voice (smk_vocoder.h ms_dry); a slot on
                                                         * VOC OUT POST: what the sends hear */
        int32_t ml0 = 0, mdl = 0, mpk = 0, vpk = 0, yd = 0, yr = 0, ymax = 0, mh0 = 0, mhl = 0;
        if (t == &trk[VOC_TRK]) {
            ml0 = msd.glv;
            msd.glv = mix_glide(ml0, msd.mute ? 0 : LEVEL_Q12[clamp(ms_drylv(), 0, 127)]);   /* (MS's MUTE: VOC's is the
                                                         * track's, below, on the vocoded voice only) */
            mdl = (msd.glv - ml0) >> CTL_LOG2;
            mh0 = mh_glv;                               /* (MS > HARM: before MS LEVEL, silent while the lane is muted) */
            mh_glv = mix_glide(mh0, msd.mute ? 0 : LEVEL_Q12[clamp(ms_harmlv(), 0, 127)]);
            mhl = (mh_glv - mh0) >> CTL_LOG2;
            md = ms_dry;
            yd = send_thr(ms_send(0) * 258, thr_dly), yr = send_thr(ms_send(1) * 258, thr_rev);   /* (item 9: the dry
                                                         * voice's own sends, MS > STG / MS > REV) */
            ymax = 0x7FFFFFFF / ((yd > yr ? yd : yr) | 1);
            if (msl_where & (1u << MSW_VOC))
                bs = msl_mono(MSW_VOC, b, n);           /* (a filter slot on VOC OUT: the vocoded voice, before LEVEL) */
        }
#endif
        for (i = 0; i < n; i++) {
            int32_t lv = lvl0 + dl * (int32_t)i, bi = b[i], x = MULQ12R(bi, lv, 2), a;   /* (#4) rounded, all of b: 8 loud
                                                         * voices in 32 bits as ((b >> 2) * lv) >> 10 was */
            int32_t xs, g = ga + (((gb - ga) * (int32_t)i) >> CTL_LOG2);
#if SMK_MESH_BUILD
            int32_t y = md ? MULQ12R(md[i], ml0 + mdl * (int32_t)i, 2) : 0, xo;
#endif
            if (g < 32767) {                            /* (always, at rest: mulq15(32767, 32767) is 32766) */
                g >>= 3;                                /* (Q12: no 32-bit overflow) */
                x = MULQ12R(x, g, 4);
            }
#if SMK_MESH_BUILD
            if (md) {                                   /* (the meters: VOC the vocoded voice, MS the dry one) */
                int32_t ay = y < 0 ? -y : y, ax = x < 0 ? -x : x;
                if (ay > mpk)
                    mpk = ay;
                if (ax > vpk)
                    vpk = ax;
            }
            if (mesh_ch == MCH_VH && t == &trk[VOC_TRK]) {   /* (VOC > HARM: into the harmoniser, not the mix) */
                mesh_ctap(i, x);
                x = 0;
            }
            if (md) {                                   /* (track 3's sends before the punch: the vocoded voice at VOC's,
                                                         * the slot's POST copy if it has one; the dry voice at its own) */
                int32_t xv = x;
                if (bs) {
                    xv = MULQ12R(bs[i], lv, 2);
                    if (g <= 4095)                  /* (g is Q12 here when it was under 32767) */
                        xv = MULQ12R(xv, g, 4);
                    if (mesh_ch == MCH_VH)
                        xv = 0;
                }
                xs = clamp(xv, -xmax, xmax);
                if (d)
                    mx->sd[i] += mulq15(xs, d);
                if (r)
                    mx->sr[i] += mulq15(xs, r);
                xs = clamp(y, -ymax, ymax);
                if (yd)
                    mx->sd[i] += mulq15(xs, yd);
                if (yr)
                    mx->sr[i] += mulq15(xs, yr);
            }
            if (md && (mh0 | mh_glv))
                mesh_htap(i, MULQ12R(md[i], mh0 + mhl * (int32_t)i, 2));   /* (MS > HARM: next block's harmoniser) */
            xo = x;                                     /* (VOC's pair: without it) */
            x += y;                                     /* (the dry MS voice: the mix, never the harmoniser) */
#endif
#if BOARD_SMK37
            if (tp_on)
                x = tp_x((uint32_t)(t - trk) % NPART, i, x);   /* STEM FX: the punch-ins on the track */
            if (st)
                st[i] = x;                              /* its stem: before the pan and the sends */
#endif
            a = x < 0 ? -x : x;
            xs = clamp(x, -xmax, xmax);                 /* sends: mulq15 would overflow */
            if (a > pk)
                pk = a;
            if (c)
                mx->sc[i] += mulq15(xs, c);
#if SMK_MESH_BUILD
            if (!md) {                                  /* (track 3's: above) */
#endif
            if (d)
                mx->sd[i] += mulq15(xs, d);
            if (r)
                mx->sr[i] += mulq15(xs, r);
#if SMK_MESH_BUILD
            }
#endif
            gl = gl0 + ((dgl * (int32_t)i) >> CTL_LOG2), gr = gr0 + ((dgr * (int32_t)i) >> CTL_LOG2);   /* (2.7) */
            mx->l[i] += (x * (gl >> 4) + 128) >> 8;     /* (x may pass 2^19: PAN's Q12 to Q8, exact at rest: 64 a step;
                                                         * #4: x >> 4 floored the part to 16 LSB) */
            mx->r[i] += (x * (gr >> 4) + 128) >> 8;
#if BOARD_SMK37
#if SMK_MESH_BUILD
            if (ppl)
                ppl[i] = (xo * (gl >> 4) + 128) >> 8, ppr[i] = (xo * (gr >> 4) + 128) >> 8;   /* (item 11: VOC, the LINE) */
#else
            if (ppl)
                ppl[i] = (x * (gl >> 4) + 128) >> 8, ppr[i] = (x * (gr >> 4) + 128) >> 8;   /* (STEREO PAIR: this track) */
#endif
#endif
        }
        TIM_LAP(TS_M1 + (uint32_t)(t - trk) % NPART, tc);
        t->peak = pk;
#if SMK_MESH_BUILD
        if (md)
            msd.pk = mpk, msd.vpk = vpk;
#endif
    }
}

/* ---- DUST: the master through an old sampler and a record. G_DUST 0..127 turns up together: drive
 * into a soft clip, a lower sample rate (held samples, 44.1 -> 11 kHz), fewer bits (15 -> 8), a
 * one-pole low-pass (open -> ~3 kHz), a little hiss and crackle. The hiss and the crackle are the
 * record turning: they fade in with PLAY and out (~0.1 s) at STOP, so a stopped SLOOP is silent.
 * Stereo, ~25 ops a sample. */
static struct {
    int32_t hl, hr, hn;                                 /* held samples, samples left to hold */
    int32_t ll, lr;                                     /* low-pass states */
    int32_t rnd, click;                                 /* noise state, a crackle decaying */
    int32_t bed;                                        /* hiss / crackle level, Q15: 0 stopped, 32767 playing */
} dust = {0, 0, 0, 0, 0, 0x2545F491, 0, 0};

static int32_t crush_bits(int32_t v, int32_t shift)    /* fewer bits, rounded toward 0: no DC from tails */
{
    return v >= 0 ? (v >> shift) << shift : -((-v >> shift) << shift);
}

static TAILINL void dust_process(int32_t *l, int32_t *r, uint32_t n)
{
    int32_t d = song.g[G_DUST], hold, shift, a, drive, hiss, i, bed0, bed1;
    uint32_t pc;
    if (!d) {
        dust.bed = 0;
        return;
    }
    hold = 1 + d * 3 / 127;
    shift = d / 18;
    a = 32767 - d * 165;                                /* one-pole coefficient, Q15 */
    drive = 4096 + d * 24;                              /* Q12: 1x .. 1.75x */
    hiss = d * 2;
    pc = (uint32_t)d * 7u;                              /* crackle: chance per sample, x 2^-22 */
    bed0 = dust.bed;                                    /* ~0.1 s from 0 to full (238 a block of 32) */
    bed1 = dust.bed = clamp(dust.bed + (TAIL_PLAYING ? 238 : -238), 0, 32767);
    for (i = 0; i < (int32_t)n; i++) {
        int32_t x = l[i], y = r[i];
        int32_t bed = bed0 + (((bed1 - bed0) * i) >> CTL_LOG2);
        uint32_t nz = noise32(&dust.rnd);
        if (--dust.hn <= 0) {                           /* sample and hold, then the bits */
            dust.hn = hold;
            dust.hl = softclip(((x >> 2) * drive) >> 10);
            dust.hr = softclip(((y >> 2) * drive) >> 10);
            if (shift) {
                dust.hl = crush_bits(dust.hl, shift);
                dust.hr = crush_bits(dust.hr, shift);
            }
        }
        dust.ll += mulq15(dust.hl - dust.ll, a);
        dust.lr += mulq15(dust.hr - dust.lr, a);
        if ((nz >> 10) < pc)                            /* a speck of dust */
            dust.click = mulq15(((int32_t)(nz & 0x3FFu) - 512) * d / 8, bed);
        x = dust.ll + dust.click + mulq15(((int32_t)(nz >> 16) - 32768) * hiss >> 15, bed);
        y = dust.lr + dust.click + mulq15(((int32_t)(nz & 0xFFFFu) - 32768) * hiss >> 15, bed);
        dust.click -= dust.click >> 2;
        l[i] = x;
        r[i] = y;
    }
}

static TAILINL void djf_process(int32_t *l, int32_t *r, uint32_t n)
{
    tsvf_t c;
    if (!djf_block(&djf, song.g[G_FILT], &c, 40))
        return;
    djf_run(&djf, &c, l, n, 0);
    djf_run(&djf, &c, r, n, 1);
}

#include "punch.c"            /* PUNCH-IN FX on the whole mix (FX held + a white key) */
#if BOARD_SMK37
#include "smk_tpunch.h"       /* SMK-37 STEM FX: the rhythmic punch-ins on the stems */
#ifdef SMK_HARM
/* HOME > HARMONY (ui_menu.c, the console, a project's load): T1 the harmoniser or a synth, taken at the next block's
 * start (core 0, before the units: hm_apply). Either way T1's notes are released and its voices silenced at once (the
 * harmoniser has no voices; a synth's left by it would never end: no engine rendered them), and the harmoniser starts
 * afresh (voice.c: hm.run) */
static volatile uint8_t hm_want;
static void hm_set(uint32_t on) { hm_want = (uint8_t)(on != 0u); }
static void hm_apply(void)
{
    uint32_t i, on = hm_want;
    trk_all_off(&trk[0]);
    for (i = 0; i < NVOICE; i++) {
        voice_t *v = &trk[0].v[i];
        v->active = v->gate = 0;
        v->stage = 0;
        v->env = v->env_out = 0;
    }
    hm.rep = 0;
    hm_pad = 0, hm.padl = 0;                            /* (the page's pads: none held) */
#if !SMK_MESH_BUILD                                     /* (Mesh: both units run together, CHAIN / PARALLEL) */
    if (on && !hm_on) {                                 /* the vocoder off while HARMONY is on: MODE AUDIO, its own
                                                         * set aside (harmoniser-spec.md §10a-2) */
        if (!hm_vpark)
            hm_vmode = voc_mode;
        voc_mode = VM_OFF;
    } else if (!on && hm_on) {
        voc_mode = (uint8_t)(hm_vmode % VM_N);
    }
#endif
    hm_vpark = 0;
    hm_on = (uint8_t)on;
}
#endif
/* a silent track while a stems' punch-in plays: its ring's replay, panned and sent as mix_part_run does (the level and
 * mute are in what the ring recorded) */
static void tp_silent_mix(track_t *t, uint32_t k, uint32_t n, mixacc_t *mx)
{
    int32_t pan = t->p[P_PAN], gl = 4096 - (pan > 0 ? pan * 64 : 0), gr = 4096 + (pan < 0 ? pan * 64 : 0);
    int32_t c = t->p[P_CHOR] * 258, d = send_thr(t->p[P_DLY] * 258, thr_dly), r = send_thr(t->p[P_REV] * 258, thr_rev);
    int32_t xmax = c > d ? c : d, *st = stem_feed ? stem_syn[k] : 0;
    uint32_t i;
    xmax = 0x7FFFFFFF / ((xmax > r ? xmax : r) | 1);
    for (i = 0; i < n; i++) {
        int32_t x = tp_x(k, i, 0), xs;
        if (st)
            st[i] = x;
        if (!x)
            continue;
        xs = clamp(x, -xmax, xmax);
        if (c)
            mx->sc[i] += mulq15(xs, c);
        if (d)
            mx->sd[i] += mulq15(xs, d);
        if (r)
            mx->sr[i] += mulq15(xs, r);
        mx->l[i] += ((x >> 4) * gl) >> 8;
        mx->r[i] += ((x >> 4) * gr) >> 8;
    }
}
#endif
/* ---- the render units and the second core. A unit is a synth part (mix_part) or the drum track with the
 * metronome (mix_drums); unit k is bit k of a mask, the drums bit NPART. What a unit on core 1 may not share
 * with one on core 0: part_buf (one per core); FM6's operator buses (per part, in its arena); the formant
 * engine's breath noise, one xorshift for all its voices (two FORMANT parts stay together, on core 0); and
 * rng() (libc.c): a part whose LFO wraps this block (track_lfo_tick draws) or whose PHYS model changed under
 * a note (phys_render resets with a draw) stays on core 0, where the draws keep their order (units_split).
 * SLOOP 2.6 added two things a part keeps for its block, now per part or per core: the ENV SYNC steps (voice.c
 * esync_k) and the preset fade's sound set aside (mix_part pnew); its INSERT state is per part (ins[]), the drum
 * track's its own; TEXTURE, the THROWs' glide, FREEZE and the look-ahead limiter run on core 0 outside the units. */
#define U_DRUMS (1u << NPART)
#define U_ALL ((2u << NPART) - 1u)

/* the drum track's INSERT (2.6): its left, right and the two sends, each through its own state, the same settings */
static void drum_insert(int32_t *l, int32_t *r, int32_t *v, int32_t *d, uint32_t n)
{
    track_t *t = TDRUM;
    int run;
    if (!(t->p[P_ITYPE] | t->ins_run))
        return;
    run = ins_run(&ins[NPART], t->p, l, n);
    run |= ins_run(&ins[NPART + 1u], t->p, r, n);
    run |= ins_run(&ins[NPART + 2u], t->p, v, n);
    run |= ins_run(&ins[NPART + 3u], t->p, d, n);
    t->ins_run = (uint8_t)run;
}
/* the drum track with the metronome: drums_render, through the SLICER when it is on (slicer.c), then through its
 * INSERT (2.6) and the track's FILTER when they are on (into drum_buf, left, right and the two sends apart, then added) */
#if BOARD_SMK37
/* SMK-37, the stems' drum groups (USB LAYOUT DRUMS+RET, ALL DRY; smk37-port.yaml follow_up.stems): the kit rendered mono
 * into four buffers, each voice into its sound's group (drums.c drum_grp: KICK, SNARE, HATS, PERC), each group through
 * the drum track's chain - the SLICER GATE (the same gain on every group: the gate run on a unit signal), its INSERT
 * and its FILTER (the drum track's own four states, the kit's L, R, REV, DLY's in the stereo mix, one a group here)
 * - then the drum track's pan and sends into the mix, as slicer_drums does the mono kit. The groups are the stems
 * (fx.c staging: drum_buf). Linear effects as on the kit; INSERT's drive and fold act on each group, not the kit. A
 * group silent for 64 blocks skips its INSERT and FILTER (their states at rest). SLICER STUT records the track (8 KB
 * a track: four groups' would not fit in RAM): while it runs, 0 - the kit as before, one stem (mix_drums) */
static uint8_t dg_ran;                   /* this block's drums went through the groups (the staging's choice) */
static uint8_t dg_idle[DG_N];            /* blocks a group has been silent (64: its effects skipped) */
static int mix_drums_groups(uint32_t n, mixacc_t *mx, int flt, const tsvf_t *fc)
{
    static int32_t gu[CTL];              /* the gate's gain (a unit signal through the SLICER), Q14 */
    track_t *t = TDRUM;
    const sl_t *s = &sl[TRK_DRUM];
    int32_t *G[DG_N] = {drum_buf[0], drum_buf[1], drum_buf[2], drum_buf[3]};
    uint32_t i, g;
    int gate;
    if (!sl_mem_lent && (t->p[P_SLCR] == SL_STUT || s->w || s->loop))
        return 0;                                       /* (STEM FX on: STUT records nothing, no fallback) */
    for (g = 0; g < DG_N; g++)
        for (i = 0; i < n; i++)
            G[g][i] = 0;
    drum_grp = tp_on && STEM_SL == 2u && !(t->p[P_ITYPE] | t->ins_run) && !flt && t->p[P_SLCR] == SL_OFF && !s->gc
               ? 0 : G;                                 /* (§13l-2: SYNTHS+RET
                                                         * folds the groups into one stem; with no INSERT, FILTER or gate
                                                         * (each per group) the kit as one group from the start: the same
                                                         * sum, bit for bit; the voices' groups, the pads' colours, the
                                                         * hat choke untouched) */
    drums_render_mono(G[0], n);
    drum_grp = 0;
    gate = t->p[P_SLCR] != SL_OFF || s->gc;
    if (gate) {
        for (i = 0; i < n; i++)
            gu[i] = 16384;
        slicer_track(t, gu, n);
    } else {
        slicer_track(t, 0, n);                          /* (the step clock runs on) */
    }
    for (g = 0; g < DG_N; g++) {
        uint32_t live = 0;
        for (i = 0; i < n; i++)
            live |= (uint32_t)G[g][i];
        dg_idle[g] = live ? 0 : (uint8_t)(dg_idle[g] < 255u ? dg_idle[g] + 1u : 255u);
        if (gate)
            for (i = 0; i < n; i++)
                G[g][i] = (int32_t)(((int64_t)G[g][i] * gu[i]) >> 14);
    }
    if (t->p[P_ITYPE] | t->ins_run) {                   /* the INSERT, a state a group */
        int run = 0;
        for (g = 0; g < DG_N; g++)
            if (dg_idle[g] < 64u)
                run |= ins_run(&ins[NPART + g], t->p, G[g], n);
        t->ins_run = (uint8_t)run;
    }
    if (flt)                                            /* the FILTER, a state a group */
        for (g = 0; g < DG_N; g++)
            if (dg_idle[g] < 64u)
                tflt_run(&tflt[TRK_DRUM], fc, G[g], n, g);
    if (tp_on) {                                        /* STEM FX: the punch-ins on each drum stem (rings 3 ..) */
        uint32_t ng = STEM_SL == 1u ? 4u : STEM_SL == 3u ? 3u : 1u;   /* DRUMS+RET, ALL DRY, SYNTHS+RET */
        if (ng < 4u)                                    /* (ALL DRY: HATS + PERC one stem; SYNTHS+RET: the kit) */
            for (i = 0; i < n; i++) {
                if (ng == 1u)
                    G[0][i] += G[1][i] + G[2][i] + G[3][i], G[1][i] = G[2][i] = 0;
                else
                    G[2][i] += G[3][i];
                G[3][i] = 0;
            }
#ifdef SMK_HARM
        if (!drums_unity)                               /* (the drum lane runs: the punch after it, §13v-7) */
#endif
            for (g = 0; g < ng; g++)
                for (i = 0; i < n; i++)
                    G[g][i] = tp_x(3u + g, i, G[g][i]);
    }
    {   /* the pan and the sends, as slicer_drums */
        int32_t send = send_thr(song.g[G_DRREV] * 258, thr_rev), dsend = send_thr(song.g[G_DRDLY] * 258, thr_dly), pan = t->p[P_PAN];
        int32_t gl = 4096 - (pan > 0 ? pan * 64 : 0), gr = 4096 + (pan < 0 ? pan * 64 : 0);
        for (i = 0; i < n; i++) {
            int32_t x = G[0][i] + G[1][i] + G[2][i] + G[3][i];
            mx->l[i] += (x * gl) >> 12;
            mx->r[i] += (x * gr) >> 12;
            if (send)
                mx->sr[i] += mulq15(x, send);
            if (dsend)
                mx->sd[i] += mulq15(x, dsend);
        }
    }
    return 1;
}
#endif
static void mix_drums(uint32_t n, mixacc_t *mx)
{
    uint32_t i;
    tsvf_t fc;
    djf_t *f = &tflt[TRK_DRUM];
    int flt;
    drums.a0 = TDRUM->att;                              /* the drum track's mute / solo fade */
    drums.a1 = 32767 - gain_next(TDRUM);
    flt = n <= CTL && TFLT_BLOCK(f, TDRUM->p[P_TFLT], &fc);   /* the drum track's FILTER */
#if BOARD_SMK37
    dg_ran = 0;
    if (n <= CTL && (tp_on || (stem_feed && (STEM_SL == 1u || STEM_SL == 3u))) && mix_drums_groups(n, mx, flt, &fc)) {
        dg_ran = 1;                                     /* (DRUMS+RET, ALL DRY: the kit in its groups) */
        click_render(mx->l, mx->r, n);
        return;
    }
    if (flt || (n <= CTL && (TDRUM->p[P_ITYPE] | TDRUM->ins_run || stem_feed))) {   /* (or the stems: the kit apart) */
#else
    if (flt || (n <= CTL && (TDRUM->p[P_ITYPE] | TDRUM->ins_run))) {   /* .. or its INSERT: left, right, the sends */
#endif
        int32_t *dl = drum_buf[0], *dr = drum_buf[1], *dv = drum_buf[2], *dd = drum_buf[3];
        for (i = 0; i < n; i++)
            dl[i] = dr[i] = dv[i] = dd[i] = 0;
        slicer_drums(dl, dr, dv, dd, n);
        drum_insert(dl, dr, dv, dd, n);                 /* (2.6: off, nothing) */
        if (flt) {
            tflt_run(f, &fc, dl, n, 0);
            tflt_run(f, &fc, dr, n, 1);
            tflt_run(f, &fc, dv, n, 2);
            tflt_run(f, &fc, dd, n, 3);
        }
        for (i = 0; i < n; i++) {
            mx->l[i] += dl[i];
            mx->r[i] += dr[i];
            mx->sr[i] += dv[i];
            mx->sd[i] += dd[i];
        }
#if BOARD_SMK37
        if (stem_feed)
            for (i = 0; i < n; i++)
                stem_drum[i] = (dl[i] + dr[i]) >> 1;    /* the kit as one stem (its pan centred: the sound itself) */
#endif
    } else {
        slicer_drums(mx->l, mx->r, mx->sr, mx->sd, n);   /* drums_render, through the SLICER when on */
    }
    click_render(mx->l, mx->r, n);                        /* the metronome: its own voice (drums.c), any kit, any mute */
}

#if SMK_UAC_IN_PROBE
_Static_assert(TRK_DRUM == NPART && U_DRUMS == 1u << TRK_DRUM && U_DRUMS == VSU_UDR,
               "the SETUP's mask: bit k track k, the drums' bit theirs");
/* the SETUP (smk_vocoder.h, HOME > SETUP), once a block on core 0 before the units are shared out: a track it turns off
 * gets no new notes at once (voice.c trk_note_on), its notes released, and stops rendering VOC_SKIP_WAIT blocks later
 * (its release mostly heard); one turned on again renders at once. Returns the units not rendered this block: T1 / T2
 * playing an input render (voice.c voc_tin_block), as they do while that fades */
static uint32_t voc_setup_block(void)
{
    uint32_t su = VSU_SKIP(VOC_SETUP_ON) & ~(uint32_t)(hm_on ? 1u : 0u), k, skip;   /* (HARMONY: T1 renders,
                                                         * whatever the SETUP) */
    uint32_t want = su | (VOC_TRK_IN(0) ? 1u : 0u) | (VOC_TRK_IN(1) ? 2u : 0u);   /* (+ the tracks playing an input: no
                                                         * notes there, their synth's released; they render the input) */
    if (want != voc_skip_want) {
        for (k = 0; k < VOC_TRK; k++)
            if ((want & ~(uint32_t)voc_skip_want) >> k & 1u)
                trk_all_off(&trk[k]);
        voc_skip_want = (uint8_t)want;
    }
    if (su != voc_skip_su) {
        voc_skip_su = (uint8_t)su;
        voc_skip_wait = VOC_SKIP_WAIT;
    }
    if (voc_skip_wait && !--voc_skip_wait)
        voc_skip |= voc_skip_su;                        /* (off: after their release) */
    if (!voc_hq)
        voc_skip &= voc_skip_su;                        /* (back on: once the vocoder is at 22.05 again, faded) */
    skip = voc_skip;
    for (k = 0; k < VOC_TRK; k++)
        if (VOC_TRK_IN(k) || voc_tin_g[k])
            skip &= ~(1u << k);
    if (hm_on)
        skip &= ~1u;                                    /* (HARMONY: at once, as an input track) */
    return skip;
}
#define VOC_SETUP_BLOCK() voc_setup_block()
#else
#define VOC_SETUP_BLOCK() 0u
#endif

/* the units of mask into the set mx, in their order */
static void mix_units(uint32_t mask, uint32_t n, mixacc_t *mx, int32_t *scratch)
{
    uint32_t k;
    TIM_U0(mx);
    for (k = 0; k < NPART; k++)
        if (mask & (1u << k)) {
            mix_part(&trk[k], n, mx, scratch);
            TIM_UNIT(mx, k);
        }
    if (mask & U_DRUMS) {
#if BOARD_SMK37
#ifdef SMK_HARM
        int lane = HM_LANE_ON(HL_DRUM);
#else
        int lane = 0;
#endif
        if ((lane || SP_ON(SP_DRUMS)) && n <= CTL) {   /* the drums' lane, the STEREO PAIR: their part
                                                         * of this set's sums (the metronome's too), as one track's */
            static mixacc_t dk __attribute__((section(".pool")));   /* (Build 1.3: the kit into its own sums, no
                                                         * snapshot of this set's and no differences) */
            uint32_t i;
            TIM_VOC_T(td);                              /* (Build 1.2: the drums' unit inside, console d_kit / d_pre /
                                                         * d_post) */
            for (i = 0; i < n; i++)
                dk.l[i] = dk.r[i] = dk.sr[i] = dk.sd[i] = 0;
#ifdef SMK_HARM
            drums_unity = (uint8_t)(lane && n <= VOC_MAXN);   /* (§13e: the kit at DRUMS 100 into its lane) */
#endif
            mix_drums(n, &dk);
            TIM_LAP(TS_DKIT, td);
#ifdef SMK_HARM
            drums_unity = 0;
            if (lane && n <= VOC_MAXN) {                /* their lane: the kit's mono sum in; the dry kit at its own
                                                         * pans, the voices at theirs; the sends the dry's; then DRUMS's
                                                         * level on all of it (§13e: the fader after the lane) */
                static int32_t dpg = -1;                /* DRUMS's level after the lane, Q15 (100 = 32768), its glide */
                int32_t(*wb)[VOC_MAXN] = hm_wb[mx != &acc[0]];
                int32_t *in = wb[0], *wl = wb[1], *wr = wb[2], sg = hm_wet(HL_DRUM), kd = hm_kd(HL_DRUM);   /* (§13o) */
                int32_t dt = song.g[G_DRLVL] * 32768 / 100, d0, dd;
                uint32_t v, sep = dg_ran && (STEM_SL == 1u || STEM_SL == 3u);   /* (§13l-1: the voices apart
                                                         * only for DRUMS+RET / ALL DRY's drum channels, the kit in its
                                                         * groups; wl / wr the same either way, hm_lane) */
                const uint32_t nch = sep ? (STEM_SL == 1u ? 4u : 3u) : tp_on ? 1u : 0u;   /* (§13v-7: the drum
                                                         * channels built here, after the lane: each its group (at the
                                                         * dry's share, after DRUMS) and its voice, punched on its ring
                                                         * when STEM FX plays; SYNTHS+RET: the kit and harmony as one) */
                const int32_t dpan = TDRUM->p[P_PAN], pgl = 4096 - (dpan > 0 ? dpan * 64 : 0), pgr = 4096 + (dpan < 0 ? dpan * 64 : 0);
                const int32_t prv = send_thr(song.g[G_DRREV] * 258, thr_rev), pdl = send_thr(song.g[G_DRDLY] * 258, thr_dly);
                uint32_t snd = (uint32_t)(song.g[G_DRREV] | song.g[G_DRDLY]) | (uint32_t)(thr_rev | thr_dly);
                int32_t *ppl = SP_ON(SP_DRUMS) ? stem_pl : 0;
                hm_lane_t *L = &hm_ln[HL_DRUM];
                int32_t sg0, kd0;
                uint32_t loud = 0;                      /* (§13f: the kit's block above the floor) */
                if (dpg < 0)
                    dpg = dt;
                d0 = dpg, dpg = mix_glide(d0, dt), dd = (dpg - d0) >> CTL_LOG2;
                hm_dkd = hm_sc(kd, dpg);                /* (the tail's group stems: the dry at its share, after DRUMS) */
                if (!L->run || !L->rok)                 /* (§13c: the send and the dry's share ramped across the block) */
                    L->rsg = sg, L->rkd = kd;
                sg0 = L->rsg, kd0 = L->rkd, L->rsg = sg, L->rkd = kd;
                for (i = 0; i < n; i++) {
                    int32_t kx = (dk.l[i] >> 1) + (dk.r[i] >> 1);
                    in[i] = (hm_in1(kx) * (int32_t)LEVEL_Q12[hm_lin[HL_DRUM] & 127]) >> (12 + HM_HEAD);   /* (LANE IN, the
                                                         * headroom, §14) */
                    loud |= (uint32_t)(kx > 8 || kx < -8);
                }
                TIM_LAP(TS_DPRE, td);
                {
                    uint32_t ran;
                    if (!L->run)
                        hm_lane_start(HL_DRUM);         /* (hm_lane is in RAM: it calls nothing in the flash, §13v-9) */
                    ran = TAIL_FAR(hm_lane)(HL_DRUM, in, wl, wr, sep ? hm_dwv : 0, n);
#if SMK_TIMING
                    td = TIM_NOW();                     /* (the lane's own time: ln_d) */
#endif
                    if (ran)
                        loud = 1;
                }
                if (!loud && !tp_on) {                  /* the lane asleep, the kit silent (the drums stopped; the
                                                         * metronome would count as sound): under the floor, nothing
                                                         * added; its stem silence (STEM FX: on below, the punch still
                                                         * records and may replay) */
                    for (i = 0; i < n; i++)
                        hm_dm[i] = 0;
                    hm_dran = 1;
                    goto drum_lane_done;
                }
                {
                const uint32_t rest = !dd && kd0 == kd && sg0 == sg;   /* (§13s: nothing ramping, the two gains the
                                                         * same every sample: worked out once, the same values) */
                const int32_t gd1 = (int32_t)(((int64_t)kd * d0) >> 15),
                              gw1 = (int32_t)(((int64_t)sg * d0) >> 15) << HM_HEAD;   /* (the headroom back, §14) */
                for (i = 0; i < n; i++) {
                    int32_t gd = gd1, gw = gw1, ol, orr;
                    if (!rest) {
                        int32_t g = d0 + dd * (int32_t)i, kq = kd0 + (((kd - kd0) * (int32_t)i) >> 5);
                        int32_t wq = sg0 + (((sg - sg0) * (int32_t)i) >> 5);   /* (§13o: the harmony's share) */
                        gd = (int32_t)(((int64_t)kq * g) >> 15), gw = (int32_t)(((int64_t)wq * g) >> 15) << HM_HEAD;   /* (Build
                                                         * 1.2: the blend and DRUMS folded, one product a path) */
                    }
                    int32_t dq = 32768, e = 0;
                    ol = hm_sc(dk.l[i], gd) + hm_sc(VOC_VS(wl[i]), gw);
                    orr = hm_sc(dk.r[i], gd) + hm_sc(VOC_VS(wr[i]), gw);
                    if (sep)
                        for (v = 0; v < 3u; v++)
                            hm_dwv[v][i] = hm_sc(hm_dwv[v][i], gw);   /* (the voices' drum channels, after DRUMS too) */
                    if (nch == 1u) {                    /* (SYNTHS+RET with STEM FX: the drums as one channel) */
                        e = tp_xs(3u, i, (ol >> 1) + (orr >> 1), &dq);
                    } else if (nch) {                   /* (DRUMS+RET, ALL DRY: each channel its group and its voice) */
                        uint32_t g;
                        for (g = 0; g < nch; g++) {
                            int32_t grp = drum_buf[g][i] + (nch == 3u && g == 2u ? drum_buf[3][i] : 0);   /* (ALL DRY:
                                                         * HATS + PERC one channel) */
                            int32_t c = hm_sc(grp, gd) + (g < 3u ? VOC_VS(hm_dwv[g][i]) : 0), d2 = 32768, ec = 0;
                            if (tp_on) {
                                ec = tp_xs(3u + g, i, c, &d2);
                                dq = d2, e += ec;
                                if (d2 != 32768)
                                    c = (int32_t)(((int64_t)c * d2) >> 15) + ec;
                            }
                            drum_buf[g][i] = c;         /* (the tail takes the channel as it is) */
                        }
                        if (nch == 3u)
                            drum_buf[3][i] = 0;
                    }
                    if (dq != 32768) {                  /* (a punch: each side its dry share, the effect at the pan) */
                        ol = (int32_t)(((int64_t)ol * dq) >> 15) + ((e * (pgl >> 4) + 128) >> 8);
                        orr = (int32_t)(((int64_t)orr * dq) >> 15) + ((e * (pgr >> 4) + 128) >> 8);
                    }
                    if (snd) {                          /* (the drums' sends: nothing to add at 0) */
                        int32_t sr = hm_sc(dk.sr[i], gd), sd = hm_sc(dk.sd[i], gd);
                        if (dq != 32768) {
                            int32_t ex = clamp(e, -65535, 65535);
                            sr = (int32_t)(((int64_t)sr * dq) >> 15) + (prv ? mulq15(ex, prv) : 0);
                            sd = (int32_t)(((int64_t)sd * dq) >> 15) + (pdl ? mulq15(ex, pdl) : 0);
                        }
                        mx->sr[i] += sr;
                        mx->sd[i] += sd;
                    }
                    mx->l[i] += ol, mx->r[i] += orr;
                    hm_dm[i] = (ol >> 1) + (orr >> 1);  /* (SYNTHS+RET's DRUMS channel) */
                    if (ppl)
                        ppl[i] = ol, stem_pr[i] = orr;  /* (the STEREO PAIR: the drums after their lane) */
                }
                }
                hm_dran = 1;
                TIM_LAP(TS_DPOST, td);
                goto drum_lane_done;
            }
#endif
            for (i = 0; i < n; i++) {                   /* (no lane: the kit into this set's sums as it was) */
                mx->l[i] += dk.l[i], mx->r[i] += dk.r[i], mx->sr[i] += dk.sr[i], mx->sd[i] += dk.sd[i];
            }
            if (SP_ON(SP_DRUMS))
                for (i = 0; i < n; i++)
                    stem_pl[i] = dk.l[i], stem_pr[i] = dk.r[i];
#ifdef SMK_HARM
drum_lane_done:
#endif
            TIM_UNIT(mx, 3u);
            return;
        }
        if (!lane && !song.g[G_DRLVL] && drums.gon && !drums.glv) {   /* (§13f-3: DRUMS at 0, its glide arrived, no
                                                         * lane fed: the kit ends, inaudibly; the metronome still) */
            uint32_t i;
            for (i = 0; i < NDRUM; i++)
                drums.v[i].active = 0;
            dg_ran = 0;
            click_render(mx->l, mx->r, n);
            TIM_UNIT(mx, 3u);
            return;
        }
#endif
        mix_drums(n, mx);
        TIM_UNIT(mx, 3u);
    }
}

/* the load figures: core 1's time in its job and core 0's time waiting for it, in ticks over a half (cpu1.h
 * cpu1_ticks; the job's are written by core 1, read and cleared by core 0 while core 1 is idle), then as 1/256
 * of the half, smoothed as song.cpu_q8 is (audio.c calls cpu1_load_half after each half; console.c shows them) */
static uint32_t cpu1_job_ticks, cpu1_wait_ticks, cpu1_busy_q8, cpu1_wait_q8;
static void cpu1_load_half(uint32_t half_us)
{
    uint32_t per = half_us * CPU1_TICKS_PER_US / 256u;  /* ticks per 1/256 of the half */
    if (!per)
        per = 1;
    cpu1_busy_q8 = (cpu1_busy_q8 * 15u + cpu1_job_ticks / per) / 16u;
    cpu1_wait_q8 = (cpu1_wait_q8 * 15u + cpu1_wait_ticks / per) / 16u;
    cpu1_job_ticks = cpu1_wait_ticks = 0;
}

static void cpu1_units_job(uint32_t arg)                /* core 1's job: the units of arg & 0xFF, n = arg >> 8 */
{
    uint32_t t0 = cpu1_ticks();
    mix_units(arg & 0xFFu, arg >> 8, &acc[1], part_buf[1]);
    cpu1_job_ticks += cpu1_ticks() - t0;
}
#if BOARD_SMK37
static void cpu1_stems_job(uint32_t arg)                /* SMK-37, core 1: the units of arg & 0xFF (n = arg >> 8 & 0xFF),
                                                         * then the stems' channels 0 .. (arg >> 16) - 1 */
{
    uint32_t t0 = cpu1_ticks(), k = arg >> 16;
    mix_units(arg & 0xFFu, (arg >> 8) & 0xFFu, &acc[1], part_buf[1]);
    {
        TIM_VOC_T(t1);                                  /* (the console's timing: core 1's stems) */
        if (k)
            stem_tap_ch(STEM_STAGE, stem_sn, stem_sm0, stem_sm1, 0, k);
        TIM_ADD(TS_C1ST, fm1_ticks() - t1);
    }
    stem_c1_ticks = cpu1_ticks() - t0;
    cpu1_job_ticks += stem_c1_ticks;
}
#endif

/* the units core 1 renders this block: the last part and the drums (cpu1_units when set: the menu, the tests),
 * less the parts that must stay here (above) */
static uint32_t units_split(void)
{
    uint32_t mask = cpu1_units < 0 ? (1u << (NPART - 1u)) | U_DRUMS : (uint32_t)cpu1_units & U_ALL, k, nform = 0;
    if (!mask)
        return 0;
    for (k = 0; k < NPART; k++)
        nform += ENG_IS_FORMANT(ENGINES[trk[k].engine]);
    for (k = 0; k < NPART; k++) {
        const track_t *t = &trk[k];
        const engine_t *e = ENGINES[t->engine];
        uint32_t fade = t->xf_on && t->xf, inc;
        const int16_t *p = fade && t->pold ? t->p_old : t->p;   /* the values this block renders with (mix_part: a
                                                         * preset fading out keeps its old sound; voice.c track_render:
                                                         * an engine fading out its old engine values, pe_old) */
        if (!(mask & (1u << k)))
            continue;
        inc = p[P_LSYNC] ? lfo_sync_inc(p) : LFO_INC[p[P_LRATE] & 127];   /* (2.6: LFO 2 SYNC, as track_lfo_tick) */
        if (t->lfo_ph + inc < t->lfo_ph || (ENG_IS_PHYS(e) && phys_render_draws(t, fade ? t->pe_old[0] : p[P_E0])) ||
            (ENG_IS_FORMANT(e) && nform > 1u))
            mask &= ~(1u << k);
    }
    return mask;
}

static int32_t master_cur = -1;                        /* the volume knob, ramped per sample (no zipper) */
/* ---- TEXTURE (SLOOP 2.6, GLO > TEXTURE): a looping bed under the mix, the glue of lo-fi and ambient tracks, without
 * taking a track. SRC: a generated noise (no memory, nothing to load) or a user sample slot looped (USR1..4, its first
 * zone at its own pitch; a looped zone from its loop, else whole), LEVEL, TONE (the DJ filter: left a low-pass, right a
 * high-pass), MOVE: how much it breathes over RATE (1 .. 16 bars of the tempo; its level and brightness, a sine from the
 * transport's start), WHEN: PLAY (fades in and out with the transport) or ALWAYS, DUCK: the kick pumps it as the
 * parts (GLO > MASTER > DUCK). Into the dry mix (no sends), before DUST, the punch-ins and the master filter.
 *   VINYL  hiss, rumble, crackle and the odd pop, each crackle somewhere left to right
 *   TAPE   hiss tilted dark, its level drifting slowly (flutter)
 *   RAIN   a soft bed and droplets, left and right apart
 *   WIND   noise through two resonant low-passes wandering slowly, gusts
 *   RADIO  a band of static (500 Hz .. 3 kHz), coarse, in bursts that come and go
 *   ROOM   room tone: a low rumble and a little air
 * Its level: x * LEVEL^2 / 16384 into the mix (the sources at about 8000 rms: LEVEL 64 about -30 dBFS rms out, 127
 * about -18). Off (and faded out): nothing runs, the mix bit for bit as without */
enum { TX_OFF, TX_VINYL, TX_TAPE, TX_RAIN, TX_WIND, TX_RADIO, TX_ROOM, TX_USR1, TX_N = TX_USR1 + 4 };
static struct {
    int32_t rnd;                                        /* noise state (never 0) */
    int32_t g;                                          /* gain now (Q15 of the LEVEL target), ramped a block */
    uint8_t src, play;                                  /* the source running; the transport as last seen */
    uint32_t ph;                                        /* MOVE's phase (a turn per RATE) */
    int32_t a[2], b[2], c[2], d[2], e[2];               /* per side: the sources' states (see texture_gen) */
    int32_t lpm[2];                                     /* MOVE's brightness (one-pole) */
    int32_t t0, t1, t2;                                 /* slow random walks / timers */
    tsvf_t wc[2];                                       /* WIND: this block's filters */
    int32_t wz[2][2];
    uint32_t upos, ufrac;                               /* USR: the read position, Q16 fraction */
    int32_t up, ui, us0, us1;                           /* USR: ADPCM predictor, step index, the two samples interpolated */
    uint32_t ugen;                                      /* USR: the slots' scan count (an upload restarts it) */
    int32_t ulast, uoff;                                /* USR: the last value out; the step at a wrap, gliding to 0
                                                         * (a sample that does not end where it starts: no click) */
    uint8_t uwrap;                                      /* USR: tx_usr_next went round */
    djf_t f;                                            /* TONE */
} tx = {.rnd = 0x2545F491};
static inline int32_t tx_n16(void) { return (int32_t)(noise32(&tx.rnd) >> 16) - 32768; }   /* -32768 .. 32767 */
static void texture_reset(uint32_t src)
{
    int32_t rnd = tx.rnd, g = tx.g;
    uint32_t ph = tx.ph;
    uint8_t play = tx.play;
    memset(&tx, 0, sizeof tx);
    tx.rnd = rnd ? rnd : 0x2545F491;
    tx.g = g, tx.ph = ph, tx.play = play;
    tx.src = (uint8_t)src;
    tx.t0 = 50 << 8, tx.t1 = 60 << 8;                  /* (WIND: the two cutoffs, RADIO / TAPE: the level) */
    tx.ugen = smp_user_gen - 1u;                        /* (USR: the zone looked up on the first block) */
}
/* USR k: the next sample of its first zone, looped (sample_next's decoder, its own state) */
static inline int32_t tx_usr_next(const smp_zone_t *z)
{
    uint32_t pos = tx.upos, b = SMP_DATA[z->off + (pos >> 1)];
    uint32_t code = (pos & 1u) ? (b >> 4) : (b & 15u);
    int32_t step = IMA_STEP[(uint32_t)tx.ui <= 88u ? tx.ui : 88], vd = step >> 3;
    if (code & 4u) vd += step;
    if (code & 2u) vd += step >> 1;
    if (code & 1u) vd += step >> 2;
    tx.up = clamp(tx.up + ((code & 8u) ? -vd : vd), -32768, 32767);
    tx.ui = clamp(tx.ui + IMA_IDX[code & 7u], 0, 88);
    if (++pos > (z->looped ? z->le : z->n - 1u)) {      /* round again: from the loop (its state), or the top */
        pos = z->looped ? z->ls : 0u;
        tx.up = z->looped ? z->pred : 0;
        tx.ui = z->looped ? z->idx : 0;
        tx.uwrap = 1;
    }
    tx.upos = pos;
    return tx.up;
}
/* n samples of source src (both sides) into l, r, at about 8000 rms */
static void texture_gen(uint32_t src, int32_t *l, int32_t *r, uint32_t n)
{
    uint32_t i, k;
    if (src >= TX_USR1) {
        uint32_t s = src - TX_USR1;
        const smp_zone_t *z = usr_nz[s] ? &usr_zone[s][0] : 0;
        if (!z || !z->n) {
            for (i = 0; i < n; i++)
                l[i] = r[i] = 0;
            return;
        }
        if (tx.ugen != smp_user_gen) {                  /* a new upload (or the first block): from the top */
            tx.ugen = smp_user_gen;
            tx.upos = 0, tx.ufrac = 0, tx.up = tx.ui = 0;
            tx.us0 = 0, tx.us1 = tx_usr_next(z);
            tx.uwrap = 1;                               /* (from where the old one was: no click) */
        }
        for (i = 0; i < n; i++) {
            int32_t v;
            tx.ufrac += z->rate;                        /* (its own rate: Q16 of 44.1 kHz) */
            while (tx.ufrac >= 65536u) {
                tx.ufrac -= 65536u;
                tx.us0 = tx.us1;
                tx.us1 = tx_usr_next(z);
            }
            v = (tx.us0 + (((tx.us1 - tx.us0) * (int32_t)(tx.ufrac >> 1)) >> 15)) >> 1;
            if (tx.uwrap) {                             /* (2.6) round again: from the value it was at */
                tx.uwrap = 0;
                tx.uoff = tx.ulast - v;
            }
            tx.uoff -= (tx.uoff >> 6) + (tx.uoff > 0) - (tx.uoff < 0);   /* (~1.5 ms) */
            l[i] = r[i] = tx.ulast = v + tx.uoff;
        }
        return;
    }
    switch (src) {
    case TX_VINYL:                                      /* a: rumble, b: crackle, c: its decay, d: hiss tilt */
        for (i = 0; i < n; i++) {
            uint32_t z = noise32(&tx.rnd);
            int32_t w = (int32_t)(z >> 16) - 32768, h;
            tx.a[0] += (w >> 5) - (tx.a[0] >> 7);       /* rumble: integrated, leaky */
            if ((z & 0xFFFFu) < 60u) {                  /* crackle, ~40 a second, anywhere left to right */
                int32_t amp = 6000 + (int32_t)((z >> 8) & 0x3FFFu) + ((z & 1u) ? 0 : 12000 * ((z & 0x30u) == 0u));
                int32_t pan = (int32_t)((z >> 20) & 0xFFu);
                amp = (z & 0x100u) ? -amp : amp;
                tx.b[0] = (amp * (256 - pan)) >> 8;
                tx.b[1] = (amp * pan) >> 8;
            }
            for (k = 0; k < 2u; k++) {
                h = (k ? (int32_t)(noise32(&tx.rnd) >> 16) - 32768 : w);
                tx.d[k] += (h - tx.d[k]) >> 2;          /* the hiss: dark, low (the crackle on top) */
                (k ? r : l)[i] = (tx.d[k] >> 4) + (tx.a[0] >> 2) + tx.b[k];
                tx.b[k] -= tx.b[k] >> 2;                /* (a click: a few samples) */
            }
        }
        break;
    case TX_TAPE:                                       /* t0: the level drifting (Q8), t2: its next target */
        if (!(tx.t1++ & 31))
            tx.t2 = (24 << 8) + (int32_t)((noise32(&tx.rnd) >> 20) & 0x7FFu) * 4;
        tx.t0 += (tx.t2 - tx.t0) >> 6;
        for (i = 0; i < n; i++)
            for (k = 0; k < 2u; k++) {
                int32_t w = tx_n16();
                tx.a[k] += (w - tx.a[k]) >> 2;          /* tilted dark: mostly the low-passed part */
                (k ? r : l)[i] = (((tx.a[k] >> 1) + (w >> 3)) * (tx.t0 >> 8)) >> 5;
            }
        break;
    case TX_RAIN:                                       /* a: the bed's low-pass, b: a droplet's level, c: its noise */
        for (i = 0; i < n; i++)
            for (k = 0; k < 2u; k++) {
                uint32_t z = noise32(&tx.rnd);
                int32_t w = (int32_t)(z >> 16) - 32768;
                tx.a[k] += (w - tx.a[k]) >> 4;          /* the bed: ~450 Hz */
                if ((z & 0xFFFFu) < 420u)               /* a droplet: ~280 a second a side */
                    tx.b[k] = 4000 + (int32_t)((z >> 4) & 0x3FFFu);
                tx.c[k] += (w - tx.c[k]) >> 1;
                (k ? r : l)[i] = (tx.a[k] >> 1) + (((w - tx.c[k]) * tx.b[k]) >> 14);
                tx.b[k] -= tx.b[k] >> 5;
            }
        break;
    case TX_WIND: {                                     /* t0, t1: the cutoffs wandering (Q8 index), t2: their targets */
        if (!(noise32(&tx.rnd) & 31u))
            tx.t2 = (int32_t)(noise32(&tx.rnd) & 0xFFFFu);   /* new targets now and then: 34 .. 78 */
        tx.t0 += (((34 << 8) + (tx.t2 & 0xFF) * 44) - tx.t0) >> 7;
        tx.t1 += (((34 << 8) + (tx.t2 >> 8) * 44) - tx.t1) >> 7;
        tsvf_coef(&tx.wc[0], tx.t0, 95);
        tsvf_coef(&tx.wc[1], tx.t1, 95);
        for (i = 0; i < n; i++)
            for (k = 0; k < 2u; k++) {
                int32_t y = tsvf_lp(&tx.wc[k], tx_n16() >> 2, &tx.wz[k][0], &tx.wz[k][1]);
                (k ? r : l)[i] = clamp(y, -32767, 32767);
            }
        break;
    }
    case TX_RADIO:                                      /* a, b: the band's two low-passes, t0: the burst level (Q8),
                                                         * t1: samples left of the burst, c: the held sample */
        if ((tx.t1 -= (int32_t)n) <= 0) {
            uint32_t z = noise32(&tx.rnd);
            tx.t1 = 1500 + (int32_t)((z >> 8) & 0x3FFFu);   /* 35 .. 400 ms */
            tx.t2 = (z & 3u) == 0u ? 40 << 8 : (110 + (int32_t)((z >> 24) & 0x7Fu)) << 8;   /* (a gap now and then) */
        }
        tx.t0 += (tx.t2 - tx.t0) >> 2;
        for (i = 0; i < n; i++) {
            int32_t w = tx_n16(), y;
            if (!(i & 3u))
                tx.c[0] = w;                            /* coarse: held four samples */
            tx.a[0] += (tx.c[0] - tx.a[0]) >> 1;        /* < ~3 kHz */
            tx.b[0] += (tx.a[0] - tx.b[0]) >> 4;        /* the lows taken out: > ~500 Hz */
            y = (((tx.a[0] - tx.b[0]) >> 1) * (tx.t0 >> 8)) >> 6;
            l[i] = y;
            r[i] = y - (y >> 2);
        }
        break;
    case TX_ROOM:                                       /* a: the rumble, b: its low-pass, c: air */
        for (i = 0; i < n; i++)
            for (k = 0; k < 2u; k++) {
                int32_t w = tx_n16();
                tx.a[k] += (w >> 4) - (tx.a[k] >> 8);
                tx.b[k] += (tx.a[k] - tx.b[k]) >> 5;
                (k ? r : l)[i] = (tx.b[k] >> 1) + (w >> 6);
            }
        break;
    default:
        for (i = 0; i < n; i++)
            l[i] = r[i] = 0;
        break;
    }
}
static void texture_mix(int32_t *l, int32_t *r, uint32_t n)
{
    static int32_t tl[CTL], tr[CTL];
    static const uint8_t BARS[5] = {1, 2, 4, 8, 16};
    uint32_t src = (uint32_t)clamp(song.g[G_TXSRC], 0, TX_N - 1), i, bar;
    /* the sources to about 8000 rms (VINYL ~5000: its crackle peaks), Q8; the user slots as they are (/ 2) */
    static const int16_t TX_SCALE[TX_USR1 + 1] = {0, 800, 301, 693, 1918, 149, 343, 256};
    int32_t lvl = clamp(song.g[G_TXLVL], 0, 127), on, g0, g1, mv, depth, u, lfo, k0, k1, sc;
    tsvf_t fc;
    if (song.playing && !tx.play)
        tx.ph = 0;                                      /* MOVE from the transport's start */
    tx.play = (uint8_t)song.playing;
    on = src && src == tx.src && (song.playing || song.g[G_TXWHEN]) && lvl;
    if (!tx.g && !on) {                                 /* silent: nothing runs (and a new source starts from rest) */
        if (src != tx.src)
            texture_reset(src);
        return;
    }
    if (n > CTL)
        return;
    g0 = tx.g;                                          /* fades over ~0.1 s (238 a block), as DUST's bed */
    g1 = tx.g = clamp(tx.g + (on ? 238 : -238), 0, 32767);
    bar = (uint32_t)FS * 240u / (uint32_t)clamp(song.g[G_BPM], 20, 300);   /* a bar of 4/4, samples */
    tx.ph += (uint32_t)((0xFFFFFFFFu / (bar * BARS[clamp(song.g[G_TXRATE], 0, 4)])) * n);
    lfo = sine_i(tx.ph - 0x40000000u);                  /* (from its top: a start at full) */
    depth = clamp(song.g[G_TXMOVE], 0, 127) * 258;
    u = mulq15(depth, (32767 - lfo) >> 1);              /* 0 .. depth, the dip */
    mv = 32767 - mulq15(u, 21000);                      /* the level breathing: down to ~36 % */
    k0 = 32767 - mulq15(u, 28000);                      /* the brightness: a one-pole closing */
    texture_gen(tx.src, tl, tr, n);
    sc = TX_SCALE[tx.src < TX_USR1 ? tx.src : TX_USR1];
    for (i = 0; i < n; i++) {                           /* each source to its level, MOVE's colour (Q13: no overflow */
        tx.lpm[0] += ((((tl[i] * sc) >> 8) - tx.lpm[0]) >> 2) * (k0 >> 2) >> 11;   /* up to +-260000) */
        tx.lpm[1] += ((((tr[i] * sc) >> 8) - tx.lpm[1]) >> 2) * (k0 >> 2) >> 11;
        tl[i] = tx.lpm[0], tr[i] = tx.lpm[1];
    }
    if (djf_block(&tx.f, clamp(song.g[G_TXTONE], -64, 63), &fc, 40)) {
        djf_run(&tx.f, &fc, tl, n, 0);
        djf_run(&tx.f, &fc, tr, n, 1);
    }
    k1 = mulq15(lvl * lvl * 2, mv);                     /* LEVEL^2 (x 2: Q15 of 4096 at 127 .. ) x MOVE */
    for (i = 0; i < n; i++) {
        int32_t g = g0 + (((g1 - g0) * (int32_t)i) >> CTL_LOG2), gk = mulq15(g, k1);
        if (song.g[G_TXDUCK])
            gk = mulq15(gk, duck.g0 + (((duck.g1 - duck.g0) * (int32_t)i) >> CTL_LOG2));
        l[i] += (tl[i] * (gk >> 4)) >> 11;              /* x LEVEL^2 / 16384: (x * gk / 32768) at full */
        r[i] += (tr[i] * (gk >> 4)) >> 11;
    }
    if (!g1 && src != tx.src)
        texture_reset(src);                             /* faded out: the new source from rest */
}

#if SMK_MESH_BUILD
/* item 11 (hq-insert-build.md §7): the tail's pairs, in the flash (mix_tail calls it TAIL_FAR). Each layout's three
 * pairs from the signals (MO_*); a pair that is not the main mix through its own ring (smk_tpunch.h, Mesh: the
 * rhythmic punch-ins on the pair's mono blend, each side its dry share plus the effect: tp_xs), every block while there
 * are rings, so they hold the past when a punch-in comes; staged for the resampler while the host records. MAIN OUT:
 * WET the mix as it was; DRY, FX, SYNTH the pair (punched when the layout has it, else as it is) */
/* §11.6 (2026-12-07): the pairs' sources (smk_vocoder.h PS_*). WET/DRY/FX fixed; WET/DRY/SYN's third the MS (split
 * MS | LINE while the LINE is in use); the fourth layout AUTO (the units keep their pairs, a unit off frees its pair for
 * the LINE, else WET; MS stereo on 5-6 unless the LINE needs it split) or CUSTOM (mesh_pair). A pair changing source
 * fades out and in over ~5 ms (7 blocks each way). MAIN OUT: WET the mix; DRY, FX a pair carrying them (punched), else
 * as they are; SYNTH the MS section: the MS voice and the LINE summed */
enum { MO_WET, MO_DRY, MO_FX, MO_SYN };                   /* (MAIN OUT's values, MID_MAIN) */
static const int32_t MO_ZERO[CTL];
static int mesh_unit_on(uint32_t u);                      /* (ms_voice.c: 0 VOC, 1 HARM on) */
static uint8_t mo_cur[3] = {0xFFu, 0xFFu, 0xFFu};         /* what it plays (the fade's) */
static int32_t mo_g[3];
static int32_t mo_hl[CTL], mo_hr[CTL] __attribute__((section(".pool")));   /* MAIN OUT's SYNTH (the sum; written before read) */
static int32_t mo_ms[CTL] __attribute__((section(".pool")));   /* the MS voice at MS LEVEL and MUTE (pair 5-6, SYNTH) */
static int32_t mo_msg = -1;                                       /* (the glide the last block ended on) */
#define MO_XF 4700                                        /* the fade a block (7 blocks: ~5 ms) */
static uint32_t mo_src(uint32_t lay, uint32_t p, int line)
{
    int von, hon;
    if (lay == 1u)
        return p == 0u ? PS_WET : p == 1u ? PS_DRY : PS_FX;
    if (lay == 2u)
        return p == 0u ? PS_WET : p == 1u ? PS_DRY : line ? PS_MSLN : PS_MS;
    if (mesh_pcust)
        return mesh_pair[p] % PS_N;
    von = mesh_unit_on(0), hon = mesh_unit_on(1);
    if (p == 0u)
        return von ? PS_VOC : line ? PS_LINE : PS_WET;
    if (p == 1u)
        return hon ? PS_HARM : line && von ? PS_LINE : PS_WET;
    return line && von && hon ? PS_MSLN : PS_MS;
}
static void mo_fill(uint32_t s, int32_t *dl, int32_t *dr, const int32_t *ml, const int32_t *mr, int line, uint32_t n)
{
    const int32_t *a = MO_ZERO, *b = MO_ZERO, *ms = ms_dry_ok ? mo_ms : MO_ZERO;   /* (as heard: MS LEVEL, MUTE) */
    const int32_t *l0 = line ? mstem[2][0] : MO_ZERO, *l1 = line ? mstem[2][1] : MO_ZERO;
    uint32_t i;
    switch (s) {
    case PS_WET: a = ml, b = mr; break;
    case PS_DRY: a = mo_dry[0], b = mo_dry[1]; break;
    case PS_FX: a = wet_l, b = wet_r; break;
    case PS_VOC: a = mstem[0][0], b = mstem[0][1]; break;
    case PS_HARM: a = mstem[1][0], b = mstem[1][1]; break;
    case PS_MS: a = b = ms; break;                        /* (the voice: mono, both sides) */
    case PS_LINE: a = l0, b = l1; break;
    case PS_MSLN:                                         /* (split: the voice left, the LINE right, each mono) */
        for (i = 0; i < n; i++)
            dl[i] = ms[i], dr[i] = (l0[i] >> 1) + (l1[i] >> 1);
        return;
    case PS_VH:
        for (i = 0; i < n; i++)
            dl[i] = (mstem[0][0][i] >> 1) + (mstem[0][1][i] >> 1), dr[i] = (mstem[1][0][i] >> 1) + (mstem[1][1][i] >> 1);
        return;
    default: break;
    }
    for (i = 0; i < n; i++)
        dl[i] = a[i], dr[i] = b[i];
}
static void __attribute__((noinline)) mesh_outs(const int32_t *ml, const int32_t *mr, uint32_t n)
{
    static const uint8_t SEL_PS[4] = {PS_WET, PS_DRY, PS_FX, 0xFFu};
    uint32_t lay = stem_layout & 3u, sel = (uint32_t)mesh_main_out() & 3u, p, i, r = 0;
    int line = ms_line_proc(0) || ms_line_proc(1);
    int st = stem_feed && lay, rings = tp.n != 0;
    mout_l = ml, mout_r = mr;
    if (n > CTL)
        n = CTL;
    for (i = 0; i < n; i++)                             /* DRY: the inputs as they came, on the track's scale */
        mo_dry[0][i] = uin_drcok ? VOC_VS(uin_drc[0][i]) : 0, mo_dry[1][i] = uin_drcok ? VOC_VS(uin_drc[1][i]) : 0;
    if (ms_dry_ok) {                                    /* the MS voice as the mix hears it: MS LEVEL and MUTE
                                                         * (msd.glv), not unity (2026-12-07: pair 5-6 was the
                                                         * voice at full level with MS's fader at 0) */
        int32_t g0 = mo_msg < 0 ? msd.glv : mo_msg, gd = (msd.glv - g0) >> CTL_LOG2;
        for (i = 0; i < n; i++)
            mo_ms[i] = MULQ12R(ms_dry[i], g0 + gd * (int32_t)i, 2);
        mo_msg = msd.glv;
    }
    for (p = 0; p < 3u; p++)
        mo_now[p] = (uint8_t)(lay ? mo_src(lay, p, line) : PS_WET);
    if (lay && (st || rings)) {
        for (p = 0; p < 3u; p++) {
            uint32_t s = mo_now[p];
            int32_t *dl = stem_stage[2u * p], *dr = stem_stage[2u * p + 1u], g0, g1;
            if (mo_cur[p] == 0xFFu)
                mo_cur[p] = (uint8_t)s, mo_g[p] = 32767;
            g0 = mo_g[p];
            g1 = s != mo_cur[p] ? (g0 > MO_XF ? g0 - MO_XF : 0) : (g0 < 32767 - MO_XF ? g0 + MO_XF : 32767);
            mo_fill(mo_cur[p], dl, dr, ml, mr, line, n);
            if (g0 != 32767 || g1 != 32767)
                for (i = 0; i < n; i++) {
                    int32_t g = g0 + (((g1 - g0) * (int32_t)i) >> CTL_LOG2);
                    dl[i] = (int32_t)(((int64_t)dl[i] * g) >> 15), dr[i] = (int32_t)(((int64_t)dr[i] * g) >> 15);
                }
            if (!g1 && s != mo_cur[p])
                mo_cur[p] = (uint8_t)s;                 /* (faded out: the new source fades in from the next block) */
            mo_g[p] = g1;
            if (r < tp.n && tp_ring[r])                 /* (every pair its ring, WET too: no master pair beside
                                                         * the stems; the master plays the tonal ones only) */
                for (i = 0; i < n; i++) {
                    int32_t dq, e = tp_xs(r, i, (dl[i] >> 1) + (dr[i] >> 1), &dq);
                    if (dq != 32768)
                        dl[i] = (int32_t)(((int64_t)dl[i] * dq) >> 15) + e,
                        dr[i] = (int32_t)(((int64_t)dr[i] * dq) >> 15) + e;
                }
            r++;
            if (s == SEL_PS[sel] && sel != MO_WET && mout_l == ml)
                mout_l = dl, mout_r = dr;                   /* (MAIN OUT, the headphones: the pair as staged, punched) */
        }
        if (st) {
            stem_sm0 = stem_sm1 = STLV_Q12[stem_lv % STLV_N];   /* (STEM LEVEL's, as the other builds') */
            stem_sn = n;
            stem_staged = 1;
        }
    }
    if (sel != MO_WET && mout_l == ml) {                  /* (MAIN OUT on a signal no pair carries: as it is) */
        if (sel == MO_SYN) {
            const int32_t *ms = ms_dry_ok ? mo_ms : MO_ZERO;
            for (i = 0; i < n; i++)
                mo_hl[i] = ms[i] + (line ? mstem[2][0][i] : 0), mo_hr[i] = ms[i] + (line ? mstem[2][1][i] : 0);
            mout_l = mo_hl, mout_r = mo_hr;
        } else
            mout_l = sel == MO_DRY ? mo_dry[0] : wet_l, mout_r = sel == MO_DRY ? mo_dry[1] : wet_r;
    }
    ms_dry_ok = 0;
}
#endif

#if MIX_PIPE
/* SMK-37, the vocoder build (smk37-devtools vocoder-ui-spec.md §7c): a block's tail (the buses, dust, the punch-ins,
 * the DJ filter, the master, the limiter, the stems staged: mix_tail) on core 1 while core 0 starts the next block (its
 * events, duck, the voice in, the stems' punch-in timeline: none of them read or write what the tail does). Core 0 waits
 * for it before it clears the sums, sets the throws (the ECHO THROW's feedback: the buses read it) and hands core 1 the
 * next block's units; a half's last block is waited for at the half's end (audio.c), so the output is as late as
 * before. The tail of a block always before the next block's sums, as on one core: the same output, one core or two */
static void mix_tail(int32_t *out, uint32_t n) RAMHOT;
static void mix_done(int32_t *out, uint32_t n);        /* audio.c: the block's output finished (the USB tap, the scope) */
static void cpu1_tail_job(uint32_t arg)                 /* core 1's job: the block's tail */
{
    uint32_t t0 = cpu1_ticks();
    (void)arg;
    TAIL_FAR(mix_tail)(tail.out, tail.n);
    cpu1_job_ticks += cpu1_ticks() - t0;
}
static void mix_tail_wait(void)                         /* the tail in flight done (late: here, once), its output finished */
{
    if (!tail.busy)
        return;
    tail.busy = 0;
    if (tail.c1) {
        uint32_t w0 = cpu1_ticks();
        if (cpu1_wait())                                /* core 1 did not finish in time: held from now on (cpu1.h); the
                                                         * tail here (what it half did is this block's glitch) */
            TAIL_FAR(mix_tail)(tail.out, tail.n);
        cpu1_wait_ticks += cpu1_ticks() - w0;
    }
    mix_done(tail.out, tail.n);
}
static void mix_tail_go(int32_t *out, uint32_t n)
{
    tail.out = out, tail.n = n, tail.busy = 1;
    tail.playing = (uint8_t)song.playing, tail.req = punch.req, tail.bpm = song.g[G_BPM], tail.clk = clk_pos;
    tail.c1 = (uint8_t)(cpu1_on() && cpu1_units != 0 && cpu1_run(cpu1_tail_job, 0));   /* (2ND CORE OFF: here) */
    if (!tail.c1)
        TAIL_FAR(mix_tail)(out, n);
}
#endif

static void mix_block(int32_t *out, uint32_t n)
{
    uint32_t i, c1, uskip;
#if !MIX_PIPE
    int32_t m0, m1, *mix_l = acc[0].l, *mix_r = acc[0].r;
#else
    int32_t *mix_l = acc[0].l, *mix_r = acc[0].r;
#endif
    TIM_START();
#if !MIX_PIPE
    for (i = 0; i < n; i++)
        acc[0].l[i] = acc[0].r[i] = acc[0].sc[i] = acc[0].sd[i] = acc[0].sr[i] = 0;
#if BOARD_SMK37
    if (stem_feed) {                                    /* (a silent track writes nothing: its stem stays 0) */
        memset(stem_syn, 0, sizeof stem_syn);
        memset(stem_drum, 0, sizeof stem_drum);
    }
#endif
    {   /* REV / ECHO THROW (2.6): the sends glide to full and back over ~12 ms (17 blocks); set before the hand-off:
         * the units on both cores read them (send_thr) */
        uint32_t q = thr_req | thr_ed;                  /* (2.7: the editor's LIVE page too) */
        thr_rev = (q & 1u) ? (thr_rev + 1928 > 32767 ? 32767 : thr_rev + 1928) : (thr_rev > 1928 ? thr_rev - 1928 : 0);
        thr_dly = (q & 2u) ? (thr_dly + 1928 > 32767 ? 32767 : thr_dly + 1928) : (thr_dly > 1928 ? thr_dly - 1928 : 0);
    }
#endif
    events_block(n);
    duck_block(n * (uint32_t)song.g[G_BPM]);
    TIM_MARK(TS_PEV);
#if SMK_UAC_IN_PROBE
    if (VOC_AUDIO_ON && n <= CTL)
        uin_block(n);                                   /* the input, split to its destinations (smk_vocoder.h uin_dst),
                                                         * before either core's units run */
#endif
#ifdef SMK_HARM
    if (hm_want != hm_on)
        hm_apply();
#if SMK_MESH_BUILD
    if (VOC_AUDIO_ON && n <= CTL)
        mesh_chain(n);                                  /* (CHAIN: the head unit's last block into the other's input) */
    else
        mesh_ch = MCH_OFF;
#endif
    hm_ring = smk_fxpool;                               /* the VOICE lane's memory (T1's unit); the other lanes' in .pool */
#if !MIX_PIPE
    hm_dran = 0;                                        /* (the pipeline: after the tail, below; the tail reads it) */
#endif
    if (hm_on) {
        hm_block();                                     /* the lanes' shared values, before either core's units */
#if BOARD_SMK37
        {   /* §13v-6: the lanes mono while the stems stream (LANE MONO), but a track on the STEREO PAIR */
            uint32_t pb = STEM_SL == 2u ? (smk_pair == SP_DRUMS ? 1u << HL_DRUM
                                               : smk_pair >= SP_T1 && smk_pair < SP_N ? 1u << (smk_pair - SP_T1) : 0u) : 0u;
            hm_lmask = (uint8_t)(hm_lmono && stem_feed ? 15u & ~pb : 0u);
        }
#endif
    }
#endif
#if BOARD_SMK37 && !MIX_PIPE
    if (stem_feed && STEM_SL == 2u && smk_pair)     /* STEREO PAIR: its source writes it this block (silent: 0) */
        memset(stem_pl, 0, sizeof stem_pl), memset(stem_pr, 0, sizeof stem_pr);
#endif
    TIM_MARK(TS_PIN);
#if BOARD_SMK37
    {   /* STEM FX: the memory shared out again when the mode changes (the menu's STEM FX, live), the stems' punch-ins'
         * timeline for this block */
        uint32_t mode = (stem_fx % SFX_N) | (uint32_t)stem_layout << 2, sel = tp_sel & 15u;
#ifdef SMK_HARM
        mode |= (uint32_t)hm_on << 4;                   /* (HARMONY takes the pool's start: smk_tpunch.h TP_HM) */
#endif
        if ((mode != tp.mode || sel != tp.sel) &&
            (mode != tp.mode || (tp.cur < 0 && punch.cur < 0 && punch.req < 0))) {   /* (the stems chosen anew: once no
                                                         * punch plays, so none is cut short) */
#if MIX_PIPE
            mix_tail_wait();                            /* (the punch-in's ring and state: the tail's) */
#endif
            tp_setup(stem_fx % SFX_N, stem_layout, sel);
            tp.mode = (uint8_t)mode, tp.sel = (uint8_t)sel;
        }
        tp_live = 0;
        if (tp_on && n <= CTL)
            tp_block(n, punch.req);
    }
#endif
    TIM_MARK(TS_PTP);
#if MIX_PIPE
    mix_tail_wait();                                    /* the block before's tail (core 1): done with the sums */
    TIM_MARK(TS_TW);
    for (i = 0; i < n; i++)
        acc[0].l[i] = acc[0].r[i] = acc[0].sc[i] = acc[0].sd[i] = acc[0].sr[i] = 0;
#if BOARD_SMK37
    if (stem_feed) {                                    /* (a silent track writes nothing: its stem stays 0) */
        memset(stem_syn, 0, sizeof stem_syn);
        memset(stem_drum, 0, sizeof stem_drum);
    }
#if SMK_MESH_BUILD
    /* item 11: the units' pairs (a silent unit writes nothing: 0), this block's inputs for the tail's DRY, the pairs'
     * punch-in timeline (here, after the last tail: it read the last one's) */
    mo_cap = (uint8_t)(stem_feed || mesh_main_out() != 0 || tp.n);
    if (mo_cap)
        memset(mstem, 0, sizeof mstem);
    uin_drcok = uin_drok;
    if (uin_drok)
        memcpy(uin_drc, uin_drn, sizeof uin_drc);
    uin_drok = 0;
    if (tp.n && n <= CTL)
        tp_block(n, punch.req);
#endif
    if (stem_feed && STEM_SL == 2u && smk_pair)     /* STEREO PAIR: its source writes it this block (silent: 0).
                                                         * After the tail, never before: the tail copies the last
                                                         * block's pair into 5-6, and a clear under that copy (a
                                                         * byte at a time, the top byte last) left 0xFF000000 in a
                                                         * small negative sample: a full-scale pop on the stem
                                                         * (2026-11-14, the owner's drums on 5-6) */
        memset(stem_pl, 0, sizeof stem_pl), memset(stem_pr, 0, sizeof stem_pr);
#ifdef SMK_HARM
    hm_dran = 0;                                        /* (as the pair: the tail reads it for the drum stem's source) */
#endif
#endif
    {   /* REV / ECHO THROW (2.6): as without the pipeline, after the tail (its buses read thr_dly) */
        uint32_t q = thr_req | thr_ed;
        thr_rev = (q & 1u) ? (thr_rev + 1928 > 32767 ? 32767 : thr_rev + 1928) : (thr_rev > 1928 ? thr_rev - 1928 : 0);
        thr_dly = (q & 2u) ? (thr_dly + 1928 > 32767 ? 32767 : thr_dly + 1928) : (thr_dly > 1928 ? thr_dly - 1928 : 0);
    }
#endif
#if SMK_UAC_IN_PROBE
    {   /* the vocoder's analysis (smk_vocoder.h): on this core, into the buffer track 3's synthesis reads next block */
        static uint8_t ana_on;
        uint32_t on = VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW && n <= CTL;
        if (on && !ana_on)
            voc_ana_reset();
        ana_on = (uint8_t)on;
        voc_ana_flip();                                 /* (before core 1's job: it reads the other one) */
    }
#endif
    uskip = VOC_SETUP_BLOCK();                          /* (the vocoder build's SETUP: the units it turns off) */
    c1 = (cpu1_on() ? units_split() : 0) & ~uskip;      /* core 1's units this block */
#if BOARD_SMK37
    {   /* SMK-37: the stems' last block shared out too (stem_k channels on core 1, the rest here, stem_balance) */
        uint32_t sdo = stem_staged && stem_room && stem_room(stem_sn), sk = 0, tw = cpu1_ticks(), tu, tc;
        uint32_t on1 = sdo && cpu1_on() && cpu1_units != 0;   /* (2ND CORE OFF: none on core 1) */
        int late = 0;
        stem_staged = 0;
        if (on1)
            sk = stem_k;
        if (c1 || sk) {
            if (c1)
                for (i = 0; i < n; i++)
                    acc[1].l[i] = acc[1].r[i] = acc[1].sc[i] = acc[1].sd[i] = acc[1].sr[i] = 0;
            if (!cpu1_run(cpu1_stems_job, c1 | n << 8 | sk << 16))
                c1 = 0, sk = 0;
        }
        TIM_MARK(TS_PGO);
#if SMK_UAC_IN_PROBE
        if (VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW && n <= CTL)
            VOC_FAR(voc_analyse)(n);                    /* the vocoder's analysis, while core 1 renders track 3 */
#endif
        TIM_MARK(TS_ANA);
        mix_units(U_ALL & ~c1 & ~uskip, n, &acc[0], part_buf[0]);   /* this core's units, meanwhile */
        if (uskip & U_DRUMS) {
            dg_ran = 0;                                 /* (2026-11-11: left set from the drums' last block, the stems
                                                         * copied drum_buf's stale block every block: a full-scale buzz) */
            click_render(acc[0].l, acc[0].r, n);        /* (the drums off: the metronome still, mix_drums's last) */
        }
        TIM_MARK(TS_UNITS);
        tu = cpu1_ticks();
        if (sdo && sk < 6u)
            stem_tap_ch(STEM_STAGE, stem_sn, stem_sm0, stem_sm1, sk, 6);   /* .. and the rest of the stems */
        tc = cpu1_ticks();
        TIM_MARK(TS_STEM);
        if (c1 || sk) {
            uint32_t w0 = cpu1_ticks();
            late = cpu1_wait();
            cpu1_wait_ticks += cpu1_ticks() - w0;
            if (!late)
                TIM_ADD(TS_C1, stem_c1_ticks);
            if (late) {                                 /* core 1 did not finish in time: held from now on (cpu1.h);
                                                         * its units and channels here, once (what it half did is this
                                                         * block's glitch) */
                for (i = 0; i < n; i++)
                    acc[1].l[i] = acc[1].r[i] = acc[1].sc[i] = acc[1].sd[i] = acc[1].sr[i] = 0;
                if (stem_feed) {                        /* (its units' stems too) */
                    uint32_t k;
                    for (k = 0; k < NPART; k++)
                        if (c1 & (1u << k))
                            memset(stem_syn[k], 0, sizeof stem_syn[k]);
                    if (c1 & U_DRUMS)
                        memset(stem_drum, 0, sizeof stem_drum);
                }
                if (c1)
                    cpu1_units_job(c1 | n << 8);
                if (sk)
                    stem_tap_ch(STEM_STAGE, stem_sn, stem_sm0, stem_sm1, 0, sk);
            }
            if (c1)
                for (i = 0; i < n; i++) {
                    acc[0].l[i] += acc[1].l[i];
                    acc[0].r[i] += acc[1].r[i];
                    acc[0].sc[i] += acc[1].sc[i];
                    acc[0].sd[i] += acc[1].sd[i];
                    acc[0].sr[i] += acc[1].sr[i];
                }
        }
        if (on1 && !late)                               /* the share follows the work (core 1 with no job: 0) */
            stem_balance(tc - tw, (c1 || sk) ? stem_c1_ticks : 0u, sk < 6u ? (tc - tu) / (6u - sk) : 0u);
        if (sdo)
            stem_commit(stem_sn);                       /* (both cores' channels written) */
        TIM_MARK(TS_WAIT);
    }
#else
    if (c1) {
        for (i = 0; i < n; i++)
            acc[1].l[i] = acc[1].r[i] = acc[1].sc[i] = acc[1].sd[i] = acc[1].sr[i] = 0;
        if (!cpu1_run(cpu1_units_job, c1 | n << 8))
            c1 = 0;
    }
    mix_units(U_ALL & ~c1, n, &acc[0], part_buf[0]);    /* this core's units, meanwhile */
    if (c1) {
        uint32_t w0 = cpu1_ticks();
        int late = cpu1_wait();
        cpu1_wait_ticks += cpu1_ticks() - w0;
        if (late) {                                     /* core 1 did not finish in time: held from now on (cpu1.h);
                                                         * its units here, once (what it half did is this block's glitch) */
            for (i = 0; i < n; i++)
                acc[1].l[i] = acc[1].r[i] = acc[1].sc[i] = acc[1].sd[i] = acc[1].sr[i] = 0;
            cpu1_units_job(c1 | n << 8);
        }
        for (i = 0; i < n; i++) {
            acc[0].l[i] += acc[1].l[i];
            acc[0].r[i] += acc[1].r[i];
            acc[0].sc[i] += acc[1].sc[i];
            acc[0].sd[i] += acc[1].sd[i];
            acc[0].sr[i] += acc[1].sr[i];
        }
    }
#endif
#if !SMK_VOC_LEAN                                       /* (the vocoder build: no TEXTURE) */
    texture_mix(mix_l, mix_r, n);                       /* GLO > TEXTURE (2.6): the bed, dry; after both cores' units
                                                         * (what it adds does not depend on them: the same sum) */
#endif
#if MIX_PIPE
    (void)mix_l, (void)mix_r;
    mix_tail_go(out, n);                                /* the rest on core 1, while the next block starts */
    TIM_MARK(TS_TAIL);
}
static RAMHOT void mix_tail(int32_t *out, uint32_t n)
{
    uint32_t i;
    int32_t m0, m1, *mix_l = acc[0].l, *mix_r = acc[0].r;
    TIM_VOC_T(tt);                                      /* (the console's timing: on either core, its own clock) */
#endif
    punch_freeze_feed(acc[0].sr, mix_l, mix_r, n);     /* punch-in FREEZE: the whole dry mix into the held reverb */
#if SMK_MESH_BUILD
    if (msl_where & (1u << MSW_MAIN))                   /* (a filter slot on MAIN PRE: the dry mix and the STAGE's send;
                                                         * in the flash, out of .ram_hot) */
        TAIL_FAR(msl_main)(0, mix_l, mix_r, acc[0].sd, n);
#endif
    fx_buses(acc[0].sc, acc[0].sd, acc[0].sr, wet_l, wet_r, n);
    for (i = 0; i < n; i++) {
        mix_l[i] += wet_l[i];
        mix_r[i] += wet_r[i];
    }
#if SMK_MESH_BUILD
    if (msl_where & (1u << MSW_MAIN))                   /* (MAIN POST: everything, the returns too) */
        TAIL_FAR(msl_main)(1, mix_l, mix_r, 0, n);
#endif
#if MIX_PIPE
    TIM_LAP(TS_FX, tt);
#else
    TIM_MARK(TS_FX);
#endif
    dust_process(mix_l, mix_r, n);
    punch_process(mix_l, mix_r, n);
    djf_process(mix_l, mix_r, n);
    m1 = (int32_t)song.master_q12;
    m0 = master_cur < 0 ? m1 : master_cur;
    master_cur = m1;
#if SMK_MESH_BUILD
    TAIL_FAR(mesh_outs)(mix_l, mix_r, n);               /* (item 11: Mesh's pairs, staged; MAIN OUT) */
#elif BOARD_SMK37
    if (stem_feed && n <= CTL) {                        /* the stems' block set aside, with its level (the next block
                                                         * resamples it, both cores done with the last) */
        static const int32_t ZERO[CTL];
#if RAM_HOT
        const int32_t *src[6];                          /* SYNTHS+RET (one at a time: an initialiser is a memcpy, out of
                                                         * .ram_hot's reach) */
        src[0] = stem_syn[0], src[1] = stem_syn[1], src[2] = stem_syn[2];
        src[3] = stem_drum, src[4] = wet_l, src[5] = wet_r;
#else
        const int32_t *src[6] = {stem_syn[0], stem_syn[1], stem_syn[2], stem_drum, wet_l, wet_r};   /* SYNTHS+RET */
#endif
        uint32_t c, i;
        if (STEM_SL == 2u && dg_ran)                /* SYNTHS+RET with STEM FX: the kit, punched, in the groups' */
            src[3] = drum_buf[0];
        if (STEM_SL == 1u) {                        /* DRUMS+RET: the groups (STUT: the kit on KICK's) */
            src[0] = dg_ran ? drum_buf[0] : stem_drum, src[1] = dg_ran ? drum_buf[1] : ZERO;
            src[2] = dg_ran ? drum_buf[2] : ZERO, src[3] = dg_ran ? drum_buf[3] : ZERO;
        } else if (STEM_SL == 3u) {                 /* ALL DRY: the synths, KICK, SNARE, HATS + PERC */
            src[3] = dg_ran ? drum_buf[0] : stem_drum, src[4] = dg_ran ? drum_buf[1] : ZERO;
            src[5] = ZERO;
        }
        for (c = 0; c < 6u; c++)
#if RAM_HOT
            for (i = 0; i < n; i++)
                stem_stage[c][i] = src[c][i];           /* (.ram_hot: no call out to the flash's memcpy) */
#else
            memcpy(stem_stage[c], src[c], n * sizeof(int32_t));
#endif
        if (STEM_SL == 3u && dg_ran)
            for (i = 0; i < n; i++)
                stem_stage[5][i] = drum_buf[2][i] + drum_buf[3][i];
#ifdef SMK_HARM
        if (hm_dran) {                                  /* the drums' lane (harmoniser-spec.md §10c-2) */
            if (STEM_SL == 2u) {                    /* SYNTHS+RET: the drums after their lane */
                for (i = 0; i < n; i++)
                    stem_stage[3][i] = hm_dm[i];
            }                                           /* (DRUMS+RET, ALL DRY: each drum channel, its group and its
                                                         * voice, built and punched in the drum unit: §13v-7) */
        }
#endif
        if (STEM_SL == 2u && smk_pair && smk_pair < SP_N) {   /* STEREO PAIR: the source in stereo on 5-6, the
                                                         * effects return mono in the channel it left */
            uint32_t slot = smk_pair == SP_DRUMS ? 3u : (uint32_t)smk_pair - SP_T1;
            for (i = 0; i < n; i++) {
                stem_stage[slot][i] = (wet_l[i] >> 1) + (wet_r[i] >> 1);
                stem_stage[4][i] = stem_pl[i], stem_stage[5][i] = stem_pr[i];
            }
        }
        if (tp_on && punch.cur == PX_FREEZE && punch.g) {   /* STEM FX: FREEZE on the stems: the dry ones fade under
                                                         * the held reverb (RET) as the master's dry mix does (PX_FRZ_CAP
                                                         * samples, by the punch-in's share); ALL DRY: all six */
            uint32_t c1 = STEM_SL == 3u ? 6u : 4u, t0 = punch.t >= n ? punch.t - n : 0u, dry = (1u << c1) - 1u;
            if (STEM_SL == 2u && smk_pair && smk_pair < SP_N)   /* (the STEREO PAIR: the RET moved into the pair
                                                         * source's slot, the source on 5-6: those fade, the RET holds;
                                                         * harmoniser-spec.md §13u-4a) */
                dry = (15u & ~(1u << (smk_pair == SP_DRUMS ? 3u : (uint32_t)smk_pair - SP_T1))) | 48u;
            for (i = 0; i < n; i++) {
                int32_t f = t0 + i < PX_FRZ_CAP ? (int32_t)((t0 + i) << 2) : 32767;
                int32_t g = 32767 - (int32_t)(((int64_t)f * punch.g) >> 15);
                for (c = 0; c < 6u; c++)
                    if ((dry >> c) & 1u)
                        stem_stage[c][i] = (int32_t)(((int64_t)stem_stage[c][i] * g) >> 15);
            }
        }
        stem_sm0 = stem_sm1 = STLV_Q12[stem_lv % STLV_N];   /* a fixed level (STEM LEVEL's): the stems do not follow MASTER (the DAW
                                                         * mixes them; usb.c leaves 18 dB of headroom) */
        stem_sn = n;
        stem_staged = 1;
    }
#endif
    if (n > CTL)
        n = CTL;                                        /* (the buffers' size) */
    {
        static int32_t ol[CTL], orr[CTL], ul[CTL], ur[CTL];
        static uint8_t usb_was;
        for (i = 0; i < n; i++) {
            int32_t m = m0 + (((m1 - m0) * (int32_t)i) >> CTL_LOG2);
#if SMK_MESH_BUILD
            ol[i] = MULQ12R(mout_l[i], m, 2);            /* (item 11: MAIN OUT's choice, WET the mix) */
            orr[i] = MULQ12R(mout_r[i], m, 2);
#else
            ol[i] = MULQ12R(mix_l[i], m, 2);           /* (#4: rounded; (x >> 2) * m >> 10 floored to 4 LSB) */
            orr[i] = MULQ12R(mix_r[i], m, 2);
#endif
            master_pre(&ol[i], &orr[i]);
            if ((i & 1u)) {                             /* the visualiser: every other sample, as audio.c reads it */
                vis_tap[2u * i] = (int16_t)knee(mix_l[i]);
#if !SMK_VOC_LEAN                                       /* (the vocoder build: no visualiser, only graph_scope's left) */
                vis_tap[2u * i + 1u] = (int16_t)knee(mix_r[i]);
#endif
            }
            if (usb_full_now) {                         /* USB AUDIO = FULL: MASTER all the way up (4096) */
                ul[i] = mix_l[i], ur[i] = mix_r[i];     /* (#4: x 4096 / 4096, every bit; it was floored to 4 LSB) */
                master_pre_usb(&ul[i], &ur[i]);
            }
        }
        lim_block(&lim_dac, ol, orr, n);
        for (i = 0; i < n; i++) {
            out[2u * i] = knee(ol[i]);
            out[2u * i + 1u] = knee(orr[i]);
        }
        if (usb_full_now && !usb_was) {                 /* (a new recording: no old block in its delay) */
#if RAM_HOT
            {
                uint32_t *w = (uint32_t *)&lim_usb, k;
                for (k = 0; k < sizeof lim_usb / 4u; k++)
                    w[k] = 0;                           /* (.ram_hot: no call out to the flash's memset) */
            }
#else
            memset(&lim_usb, 0, sizeof lim_usb);
#endif
            lim_usb.env = LIM_TH, lim_usb.g = 32768, lim_usb.hold = 0;
        }
        usb_was = usb_full_now;
        if (usb_full_now) {
            lim_block(&lim_usb, ul, ur, n);
            for (i = 0; i < n; i++) {
                usb_out[2u * i] = knee(ul[i]);
                usb_out[2u * i + 1u] = knee(ur[i]);
            }
        }
    }
#if MIX_PIPE
    TIM_LAP(TS_POST, tt);
#else
    TIM_MARK(TS_POST);
#endif
}
