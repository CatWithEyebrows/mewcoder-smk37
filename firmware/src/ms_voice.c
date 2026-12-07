/* SPDX-License-Identifier: GPL-3.0-only */
/* Mewcoder Mesh: the MS voice (hq-insert-build.md §4b), track 3's voices in the saws' place (voice.c), and the LINE: the
 * input on T1 / T2 through the same filters. Included after mesh_ui.c (the Mesh IDs' values); voice.c has the prototypes.
 *   TYPE MS-20: VCO 1 (32' .. 4': TRI SAW PULSE NOISE, PW) + VCO 2 (16' .. 2': SAW SQR NARROW RING, PITCH +-1 oct) +
 *     NOISE (white) -> the mixer, at the chip's level (the KORG-35's diodes: the levels are the grit) -> VCHPF -> VCLPF
 *     (each the KORG-35, ms_k35.h: cut, PEAK, MG, EG 2) -> VCA (EG 2 = track 3's ADSR, VEL > VCA).
 *   TYPE MS-10: VCO 1 alone (its NOISE the fourth wave) -> VCLPF -> VCA.
 *   EG 1 (DELAY, ATTACK, RELEASE): the VCOs' FM EG. MG (TRI SAW RAMP RECT, 0.05 .. 40 Hz): VCO 1's FM MG, the filters'
 *   MG. UNISON OSC: 2-3 copies of each VCO, DETUNE, summed into the one filter. SWEEP: down closes the LPF, up opens the HPF.
 *   Not yet (drawn dim, mesh_live): UNISON VOICE, RING SOURCE INPUT, EG 2 HOLD, S/H, PORTA, SPREAD, GATE, the LINE's
 *   VCA modes (it plays as DRONE), FOLLOW and the ESP.
 * Levels: the chip's volts, Q24 (8 mV a VCO at full; the LINE's EXT LVL 20 mV at full). TUNE (ms_drive, k35_kmax) for the
 * owner's ear on the unit. */
#if !SMK_MESH_BUILD
#error "ms_voice.c: the Mesh build only"
#endif
#include "ms_k35.h"

typedef struct {
    k35_t hp, lp;
    uint32_t ph[2][3];                      /* VCO 1 / VCO 2, up to three copies (UNISON OSC) */
    int32_t e1;                             /* EG 1, Q24 */
    uint32_t e1d;                           /* its DELAY left, blocks */
    uint32_t age;                           /* the note it is (a new one restarts EG 1) */
    int32_t nz;
} ms_vs_t;
static ms_vs_t ms_vs[NVOICE] __attribute__((section(".pool")));   /* (zeroed in ms_init: .pool is not cleared at boot) */
static k35_t ms_ln[2][2] __attribute__((section(".pool")));       /* the LINE's HPF, LPF, on T1 / T2 */
/* the LINE as a voice (§11, 2026-12-07): track 3's keys (ms_kacc gathered in voice.c's loop, ms_key last block's: any
 * held, the newest's age and pitch) gate its EG 2 and VCA; PATH MIX plays its VCOs at the newest key's pitch */
typedef struct { int32_t gate; uint32_t age; int32_t pitch, fine; } ms_key_t;
static ms_key_t ms_kacc __attribute__((section(".pool"))), ms_key __attribute__((section(".pool")));
static struct { int32_t e2, a; uint32_t st, age, ph[2]; int32_t nz; } ms_lv[2] __attribute__((section(".pool")));
static uint32_t ms_mgph[3] __attribute__((section(".pool")));     /* the MG's phase: the CARRIER's, the LINE's on T1 / T2 */
static int32_t ms_mgv;                      /* the CARRIER's MG this block (ms_block) */
static uint8_t ms_ok;                       /* (ms_init has run: the states are clean) */
static int32_t ms_drive = 134218;          /* a VCO at full into the filter: 8 mV, Q24 (TUNE) */
#define MS_K24_58 289262                    /* 1 / 58, Q24: a filter's output back to the chip's level (HPF -> LPF) */

static void msl_init(void);
static void ms_init(void)
{
    memset(ms_vs, 0, sizeof ms_vs);
    memset(ms_ln, 0, sizeof ms_ln);
    memset(mesh_mh, 0, sizeof mesh_mh);                 /* (MS > HARM's hand-off) */
    memset(&ms_kacc, 0, sizeof ms_kacc), memset(&ms_key, 0, sizeof ms_key), memset(ms_lv, 0, sizeof ms_lv);
    ms_lv[0].nz = 0x1234567, ms_lv[1].nz = 0x7654321;
    ms_mgph[0] = ms_mgph[1] = ms_mgph[2] = 0;
    for (uint32_t i = 0; i < NVOICE; i++)
        ms_vs[i].nz = (int32_t)(0x2545F491u + i * 0x9E3779B9u);
    msl_init();
    ms_ok = 1;
}

static int32_t ms_p(uint32_t base, uint32_t id) { return mesh_get(base + id); }

/* the MG a block: its value, -32767 .. 32767 */
static int32_t ms_mg(uint32_t base, uint32_t k)
{
    uint32_t ph = ms_mgph[k] += LFO_INC[clamp(ms_p(base, MID_MGFREQ), 0, 127)];
    int32_t s = (int32_t)(ph >> 16) - 32768;   /* a rising ramp */
    switch (ms_p(base, MID_MGWAVE) & 3) {
    case 0: return osc_tri(ph);
    case 1: return s;
    case 2: return -s;
    default: return ph & 0x80000000u ? 32767 : -32767;
    }
}

/* once a block before track 3's voices (voice.c): the CARRIER's MG */
/* what SLOOP still had on the units' tracks (mesh-audit.md L8-L10), held at nothing every block, whatever wrote it: track
 * 3's sound edits (ENV / LFO > FLT, PIT, SHP, AMP, GLIDE, VOICE, DETUNE, its FILTER TYPE: the MS voice has its own),
 * every track's DIST, chorus, SLICER, INSERT and FILTER, the master's DJ filter. And STEREO PAIR: IN 2 is IN 1 */
static void ms_pins(void)
{
    static const uint8_t T3[] = {P_ED_FLT, P_ED_PIT, P_ED_SHP, P_LD_PIT, P_LD_FLT, P_LD_SHP, P_LD_AMP, P_GLIDE, P_DETUNE,
                                 P_FTYPE};
    static const uint8_t ALL[] = {P_DIST, P_CHOR, P_SLCR, P_ITYPE, P_TFLT};
    uint32_t i, k;
    track_t *t = &trk[VOC_TRK];
    for (i = 0; i < sizeof T3; i++)
        t->p[T3[i]] = 0;
    t->p[P_VOICE] = V_POLY;
    for (k = 0; k < NPART; k++)
        for (i = 0; i < sizeof ALL; i++)
            trk[k].p[ALL[i]] = 0;
    if (t->p[P_MUTE])                                   /* (a track MUTE, from a project or SLOOP's GLOBE keys: the
                                                         * lane's MUTE instead, so the carrier still plays, §11.7) */
        mesh_lmute |= 1u, t->p[P_MUTE] = 0;
    if (trk[0].p[P_MUTE])
        mesh_lmute |= 2u, trk[0].p[P_MUTE] = 0;
    song.solo = 0;                                      /* (SOLO: SLOOP's, it silences tracks the same way) */
    song.g[G_FILT] = 0;
    song.g[G_DUST] = 0, song.g[G_DUCK] = 0;          /* (SLOOP's MASTER page: gone with its page, 2026-12-04; DUCK
                                                     * is keyed by the drum track's kick, which Mesh has not) */
    if (mesh_v[MID_INPAIR])
        voc_inr = voc_inl;
    ma_mlen = (uint8_t)mesh_v[MID_MLEN], ma_gpat = (uint8_t)mesh_v[MID_GPAT];   /* (the ARP: PLAYED's length, MS GATE) */
    trk[1].p[P_DLY] = mesh_v[MID_LINE + MID_FXSEND];    /* the LINE's sends: track 2's (smk_vocoder.h VOC_TRK_IN) */
    trk[1].p[P_REV] = mesh_v[MID_LINE + MID_REVSEND];
    trk[1].p[P_LEVEL] = mesh_v[MID_LLINE];             /* bank A's LINE: track 2's LEVEL (ROADMAP item 14) */
    stg.mode = (uint8_t)mesh_v[MID_SMODE], stg.time = (uint8_t)mesh_v[MID_STIME];   /* the FX STAGE (fx.c mesh_stage.h) */
    stg.low = (int8_t)mesh_v[MID_SLOW], stg.high = (int8_t)mesh_v[MID_SHIGH];
    stg.lim = (uint8_t)mesh_v[MID_SLIM], stg.rate = (uint8_t)mesh_v[MID_SRATE], stg.rret = (uint8_t)mesh_v[MID_RRET];
    msl_where = (uint8_t)(ms_ok ? (1u << clamp(mesh_v[MID_SLA0 + MSL_ASSIGN], 0, MSA_N - 1)) |
                                  (1u << clamp(mesh_v[MID_SLB0 + MSL_ASSIGN], 0, MSA_N - 1)) : 0u) & (uint8_t)~1u;   /* (the
                                                         * slots' places; bit 0, OFF, never a place) */
}
static int32_t ms_send(uint32_t rev) { return mesh_v[rev ? MID_REVSEND : MID_FXSEND]; }   /* (the CARRIER's own) */
static int32_t mesh_main_out(void) { return mesh_v[MID_MAIN]; }   /* (fx.c item 11: MAIN OUT, MO_*) */
static int ms_line_proc(uint32_t k)                 /* (fx.c item 11: track k is the LINE through its filters, ms_line) */
{
    uint32_t path = (uint32_t)ms_p(MID_LINE, MID_PATH) & 3u;
    return k < 2u && ms_ok && (path == 1u || path == 2u) && VOC_TRK_IN(k);
}
static int32_t ms_drylv(void) { return mesh_v[MID_LMS]; }   /* bank A's MS: the dry MS voice (fx.c, track 3's mix) */
static int32_t ms_harmlv(void) { return mesh_v[MID_MSHARM]; }   /* MS > HARM (§11): the MS voice into the harmoniser */
static int mesh_unit_on(uint32_t u) { return mesh_v[u ? MID_HARMON : MID_VOCON] != 0; }   /* (fx.c AUTO: 0 VOC, 1 HARM) */
static void ms_keys(const voice_t *v, int32_t pitch16, int32_t fine)   /* (voice.c, track 3's voices: the LINE's keys) */
{
    if (!v->gate)
        return;
    if (!ms_kacc.gate || v->age >= ms_kacc.age)
        ms_kacc.age = v->age, ms_kacc.pitch = pitch16, ms_kacc.fine = fine;
    ms_kacc.gate = 1;
}
static void ms_block(void)
{
    ms_key = ms_kacc;                                   /* (last block's keys: the LINE's, either core; let go, the
                                                         * last note's pitch kept) */
    ms_kacc.gate = 0;
    ms_pins();
    ms_led[0] = ms_led_acc[0], ms_led[1] = ms_led_acc[1];   /* (the pads' LEDs: last block's, whole) */
    memset(ms_led_acc, 0, sizeof ms_led_acc);
    ms_mgv = ms_ok ? ms_mg(0, 0) : 0;
    ms_led_acc[0].mg = (int16_t)clamp(ms_mgv, -32767, 32767), ms_led_acc[0].mgph = ms_mgph[0];
}

static const uint8_t MF_MID[5] = {MID_VOCON, MID_HARMON, MID_CHAIN, MID_ORDER, MID_INPAIR};
static int mesh_fl(uint32_t f) { return mesh_v[MF_MID[f % 5u]]; }
static void mesh_fl_set(uint32_t f, int v) { mesh_v[MF_MID[f % 5u]] = (int16_t)v; }

static uint32_t mesh_isqrt(uint32_t x)                  /* floor(sqrt(x)) */
{
    uint32_t r = 0, b = 1u << 30;
    while (b > x)
        b >>= 2;
    while (b) {
        if (x >= r + b)
            x -= r + b, r = (r >> 1) + b;
        else
            r >>= 1;
        b >>= 2;
    }
    return r;
}
static uint32_t mesh_blk_e(const int16_t *x, uint32_t n)  /* a block's energy, (x / 4)^2 summed: 32 of them in 32 bits */
{
    uint32_t i, e = 0;
    for (i = 0; i < n; i++) {
        int32_t v = x[i] >> 2;
        e += (uint32_t)(v * v);
    }
    return e;
}
/* this block's chain (smk_vocoder.h mesh_cb): which, the last block's head output into the other unit's input, a clean
 * buffer for this block's taps. Every block AUDIO IN is on (fx.c mix_block).
 * The hand-off at the voice's level: the head unit's output is far quieter than the voice it took (the vocoder by
 * ~30 dB on one carrier note, the harmoniser by ~12, measured on the host), and the levels would compound - CHAIN
 * ~17 dB under either unit alone. So the second unit hears the head's output brought up to the level of the voice the
 * head heard: the two energies smoothed (~25 ms), the gain their ratio's root, 0 .. +30 dB, held while either is
 * silent, glided across the block */
static struct { uint32_t ein, eout; int32_t g; } mch = {0, 0, 4096};
static void mesh_chain(uint32_t n)
{
    int both = mesh_v[MID_VOCON] && mesh_v[MID_HARMON] && hm_on && voc_mode % VM_N == VM_SAW && VOC_AUDIO_ON;
    uint32_t ch = both && !mesh_v[MID_CHAIN] ? (mesh_v[MID_ORDER] ? MCH_HV : MCH_VH) : MCH_OFF, i;
    if (ch != mesh_ch) {                                /* (a chain made or broken: nothing of the old one carried) */
        memset(mesh_cb, 0, sizeof mesh_cb);
        mch.ein = mch.eout = 0, mch.g = 4096;
    }
    mesh_ch = (uint8_t)ch;
    mesh_cw ^= 1u;
    if (mh_glv || ms_harmlv()) {                        /* (MS > HARM: the last block's copy, before CHAIN measures) */
        const int16_t *ph = mesh_mh[mesh_cw ^ 1u];
        for (i = 0; i < n && i < VOC_MAXN; i++)
            uin_dst[UD_HARM][i] = (int16_t)clamp(uin_dst[UD_HARM][i] + ph[i], -32768, 32767);
    }
    if (ch != MCH_OFF) {
        const int16_t *pv = mesh_cb[mesh_cw ^ 1u];      /* (the last block's, written while it mixed) */
        int16_t *d = uin_dst[ch == MCH_VH ? UD_HARM : UD_T3];
        uint32_t ein = mesh_blk_e(uin_dst[ch == MCH_VH ? UD_T3 : UD_HARM], n), eout = mesh_blk_e(pv, n);
        int32_t g0 = mch.g, g1 = g0;
        mch.ein = mch.ein - (mch.ein >> 3) + (ein >> 3);
        mch.eout = mch.eout - (mch.eout >> 3) + (eout >> 3);
        if (mch.ein > 64u && mch.eout > 16u) {          /* (~-75 dB: below it, the gain held) */
            uint32_t r = mch.ein / ((mch.eout >> 8) | 1u);   /* (the energies' ratio, Q8) */
            r = r < 256u ? 256u : r > 256000u ? 256000u : r;   /* (0 .. +30 dB) */
            g1 = (int32_t)(mesh_isqrt(r) << 8);         /* (Q4 root to Q12) */
            g1 = g0 + ((g1 - g0) >> 3);
        }
        mch.g = g1;
        for (i = 0; i < n && i < VOC_MAXN; i++) {
            int32_t g = g0 + (((g1 - g0) * (int32_t)i) >> 5);
            d[i] = (int16_t)clamp(d[i] + ((pv[i] * (g >> 4)) >> 8), -32768, 32767);   /* (32 bits: g < 2^17) */
        }
    }
    memset(mesh_cb[mesh_cw], 0, sizeof mesh_cb[0]);    /* (no tap this block, the head silent: silence next) */
    memset(mesh_mh[mesh_cw], 0, sizeof mesh_mh[0]);
}

/* the global SWEEP's part of a section's (§6a): never on the CARRIER while it is the vocoder's carrier */
static int32_t ms_gsweep(uint32_t base)
{
    if (base == 0u && mesh_v[MID_VOCON] && VOC_AUDIO_ON)
        return 0;
    if (mesh_v[MID_SWFOL] == 1)                         /* (SWEEP FOLLOWS SLOTS: the slots only) */
        return 0;
    return mesh_v[MID_GSWEEP];
}

/* VOICE > BOTH (usb.c uin_block, UD_VOX): the voice to the unit heading the chain (CHAIN: VOC > HARM the vocoder, HARM >
 * VOC the harmoniser), to both in PARALLEL, to the one that is on alone; with neither on, to the vocoder's (track 3 plays
 * it dry: VOC off) */
static void mesh_vox(uint32_t n)
{
    int von = mesh_v[MID_VOCON] != 0, hon = mesh_v[MID_HARMON] != 0, par = mesh_v[MID_CHAIN] != 0, hv = mesh_v[MID_ORDER] != 0;
    int tv = von && hon ? par || !hv : von || !hon, th = von && hon ? par || hv : hon;
    uint32_t i;
    for (i = 0; i < n && i < VOC_MAXN; i++) {
        int32_t x = uin_dst[UD_VOX][i];
        if (tv)
            uin_dst[UD_T3][i] = (int16_t)clamp(uin_dst[UD_T3][i] + x, -32768, 32767);
        if (th)
            uin_dst[UD_HARM][i] = (int16_t)clamp(uin_dst[UD_HARM][i] + x, -32768, 32767);
    }
}

/* the cut points (0 .. 128 << 8) of a 0..127 knob, a -32767..32767 MG at a 0..127 depth (+-5 octaves), an EG Q15 at
 * a depth (+8 octaves), and the SWEEP (-64..63: LP down / HP up over the whole range) */
#define MS_OCT 3982                         /* one octave in cut points (128 over log2(300) octaves, << 8) */
static int32_t ms_cut(int32_t knob, int32_t mg, int32_t mgd, int32_t eg, int32_t egd)
{
    return knob * 258 + (int32_t)(((int64_t)mg * mgd * 5 * MS_OCT) >> 22) + (int32_t)(((int64_t)eg * egd * 8 * MS_OCT) >> 22);
}

/* track 3's voice (voice.c, in the saw carrier's place) */
static void ms_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    ms_vs_t *s = &ms_vs[(v - t->v) & (NVOICE - 1u)];
    int32_t type = ms_p(0, MID_TYPE) & 1, uni = ms_p(0, MID_UNISON) == 2 ? clamp(ms_p(0, MID_COPIES), 2, 3) : 1;
    int32_t mg = ms_mgv, eg2 = m->envq15, sweep = clamp(ms_p(0, MID_SWEEP) + ms_gsweep(0), -64, 63), vel = v->vel;
    int32_t w1 = ms_p(0, MID_V1WAVE) & 3, w2 = ms_p(0, MID_V2WAVE) & 3, g1, g2, gn, cg, p1, p2, fm, hpc, lpc, velsc;
    uint32_t pw = (uint32_t)(0x0CCCCCCCu + (uint32_t)clamp(ms_p(0, MID_V1PW), 0, 127) * 0x01CCCCCCu);   /* 5 .. 95 % */
    uint32_t inc1[3], inc2[3], c, i, hpon;
    int32_t gx = 0;                         /* IN > MS (§11): an input in the mixer beside the VCOs, at EXT LVL */
    const int16_t *xin = 0;
    k35c_t ch, cl;
    int32_t e1a = (int32_t)ENV_LIN[clamp(ms_p(0, MID_E1ATK), 0, 127)], e1r = (int32_t)ENV_LIN[clamp(ms_p(0, MID_E1REL), 0, 127)];
    if (!ms_ok)
        return;
#if SMK_UAC_IN_PROBE
    if (VOC_AUDIO_ON && (VOC_ROUTE(voc_inl) == VR_MSX || VOC_ROUTE(voc_inr) == VR_MSX) && n <= VOC_MAXN) {
        uint32_t k, nv = 0;
        for (k = 0; k < NVOICE; k++)
            nv += t->v[k].active != 0;
        xin = uin_dst[UD_MSX];              /* (each voice its VCA on it: the sum over the voices sounding, one input) */
        gx = ms_p(0, MID_EXTLVL) * 1804 / (int32_t)(nv ? nv : 1u);   /* (ms_line's EXT LVL: the track's scale, Q24 >> 15) */
    }
#endif
    VOC_OCUT(v, m);                         /* (the track's FILTER follows the newest voice, as the saws') */
    /* EG 1: DELAY, then ATTACK while held; RELEASE when let go (linear, the track's times) */
    if (s->age != v->age) {
        s->age = v->age;
        s->e1d = TIME_MS_X10[clamp(ms_p(0, MID_E1DLY), 0, 127)] * (FS / 1000u) / (10u * CTL);
        if (!ms_p(0, MID_E1DLY))
            s->e1d = 0;
    }
    if (v->gate) {
        if (s->e1d)
            s->e1d--;
        else
            s->e1 = s->e1 > (1 << 24) - e1a ? 1 << 24 : s->e1 + e1a;
    } else
        s->e1 = s->e1 < e1r ? 0 : s->e1 - e1r;
    /* the pitches, 1/16 semitone: the scales, VCO 2's PITCH, FM MG (VCO 1, +-1 octave), FM EG (both, +2 octaves) */
    fm = (int32_t)(((int64_t)(s->e1 >> 9) * ms_p(0, MID_V2FM) * 384) >> 22);
    p1 = m->pitch16 + (ms_p(0, MID_V1SCALE) - 2) * 192 + fm + (int32_t)(((int64_t)mg * ms_p(0, MID_V1FM) * 192) >> 22);
    p2 = m->pitch16 + (ms_p(0, MID_V2SCALE) - 1) * 192 + ms_p(0, MID_V2PITCH) * 3 + fm;
    for (c = 0; c < (uint32_t)uni; c++) {   /* the copies: -d, +d (two) or -d, 0, +d (three); DETUNE up to 50 cents */
        int32_t d = ms_p(0, MID_DETUNE) * 932 / 1000, f = m->fine + (uni == 1 ? 0 : c == 0 ? -d : c == (uint32_t)uni - 1u ? d : 0);
        inc1[c] = pitch_inc((uint32_t)clamp(p1, 0, 2047));
        inc1[c] += (uint32_t)((int32_t)(inc1[c] >> 12) * f);
        inc2[c] = pitch_inc((uint32_t)clamp(p2, 0, 2047));
        inc2[c] += (uint32_t)((int32_t)(inc2[c] >> 12) * (f - (f >> 2)));   /* (VCO 2's copies a little closer) */
    }
    cg = uni == 1 ? 32767 : uni == 2 ? 22938 : 16384;   /* the copies' sum, near one VCO's level */
    g1 = (int32_t)(((int64_t)ms_drive * ms_p(0, MID_V1LVL) * cg) >> 22);   /* Q24 volts a Q15 sample (>> 15) */
    g2 = type ? 0 : (int32_t)(((int64_t)ms_drive * ms_p(0, MID_V2LVL) * cg) >> 22);
    gn = type ? 0 : (int32_t)(((int64_t)ms_drive * ms_p(0, MID_NOISE)) >> 7);
    /* the filters: knob + MG + EG 2 (+ VEL > LPF), the SWEEP */
    hpc = ms_cut(ms_p(0, MID_HPCUT), mg, ms_p(0, MID_HPMG), eg2, ms_p(0, MID_HPEG)) + (sweep > 0 ? sweep * 520 : 0);
    lpc = ms_cut(ms_p(0, MID_LPCUT), mg, ms_p(0, MID_LPMG), eg2, ms_p(0, MID_LPEG)) + (sweep < 0 ? sweep * 520 : 0) +
          (vel - 64) * ms_p(0, MID_VELLPF) * 3 * MS_OCT / (63 * 127);
    {                                       /* (the pads' LEDs, mesh-ui-spec.md 5.3a: the newest voice's cutoffs, the loudest EGs) */
        ms_led_t *L = &ms_led_acc[0];
        int32_t e1q = s->e1 >> 9, e2q = clamp(eg2, 0, 32767);
        L->on = 1, L->gate |= (uint8_t)(v->gate != 0);
        L->ve[(v - t->v) & (NVOICE - 1u)] = (int16_t)e2q;
        if (e1q > L->e1)
            L->e1 = (int16_t)e1q;
        if (e2q > L->e2)
            L->e2 = (int16_t)e2q;
        if (v->age >= L->age)
            L->age = v->age, L->hp = (int16_t)clamp(hpc, 0, 32767), L->lp = (int16_t)clamp(lpc, 0, 32767);
    }
    k35_set(&ch, hpc, ms_p(0, MID_HPPEAK) * 258);
    k35_set(&cl, lpc, ms_p(0, MID_LPPEAK) * 258);
    hpon = !type && (hpc > 0 || ms_p(0, MID_HPPEAK));   /* (the HPF fully open: left out, its cost saved) */
    /* VEL > VCA: m->amp carries the velocity in full; 0 takes it out */
    velsc = vel ? (((127 - clamp(ms_p(0, MID_VELVCA), 0, 127)) * 127 + clamp(ms_p(0, MID_VELVCA), 0, 127) * vel) << 15) / (127 * vel) : 32767;   /* (32-bit) */
    for (i = 0; i < n; i++) {
        int32_t x = 0, y, a, o1 = 0;
        for (c = 0; c < (uint32_t)uni; c++) {
            uint32_t q1 = s->ph[0][c], q2 = s->ph[1][c];
            int32_t a1, a2;
            a1 = w1 == 0 ? osc_tri(q1) : w1 == 1 ? osc_saw(q1, inc1[c]) : w1 == 2 ? osc_pulse(q1, inc1[c], pw) :
                 (int32_t)(noise32(&ms_vs[0].nz) >> 17) - 16384;
            if (!type) {
                a2 = w2 == 0 ? osc_saw(q2, inc2[c]) : w2 == 2 ? osc_pulse(q2, inc2[c], 0x1C000000u) : osc_pulse(q2, inc2[c], 0x80000000u);
                if (w2 == 3)                /* RING: VCO 1 x VCO 2's square */
                    a2 = (a1 * a2) >> 15;
                x += (int32_t)(((int64_t)a2 * g2) >> 15);
            }
            o1 += a1;
            s->ph[0][c] = q1 + inc1[c];
            s->ph[1][c] = q2 + inc2[c];
        }
        x += (int32_t)(((int64_t)o1 * g1) >> 15);
        if (gn)
            x += (int32_t)(((int64_t)((int32_t)(noise32(&s->nz) >> 16) - 32768) * gn) >> 15);
        if (gx)
            x += (int32_t)(((int64_t)VOC_VS(xin[i]) * gx) >> 14);   /* (twice ms_line's: the voice's filter out is >> 8) */
        if (hpon)                           /* MS-20: HPF -> LPF; MS-10: LPF */
            x = k35_m24(k35_tick(&s->hp, &ch, x, 1), MS_K24_58);
        y = k35_tick(&s->lp, &cl, x, 0) >> 8;   /* 0.5 V at the gain stage: full scale */
        y = clamp(y, -65535, 65535);
        a = (int32_t)(((int64_t)amp_at(m, i) * velsc) >> 15);
        a = a > 32767 ? 32767 : a;
        out[i] += mulq15(mulq15(y, a), VOICE_FS) << 1;
    }
}

/* the LINE's EG 2 a block (Q24): KEYS while a key is held (legato: no restart), TRIG restarted by every new note (from
 * where it is: no click), DRONE runs from the keys too (the filters' EG) with the VCA open */
static int32_t ms_line_eg(uint32_t k, uint32_t vca)
{
    uint32_t b = MID_LINE;
    int32_t e = ms_lv[k].e2, sus = clamp(ms_p(b, MID_E2SUS), 0, 127) * ((1 << 24) / 127);
    if (!ms_key.gate)
        ms_lv[k].st = 0;
    else if (!ms_lv[k].st || (vca == 1u && ms_key.age != ms_lv[k].age))
        ms_lv[k].st = 1;
    ms_lv[k].age = ms_key.age;
    switch (ms_lv[k].st) {
    case 1:
        e += (int32_t)ENV_LIN[clamp(ms_p(b, MID_E2ATK), 0, 127)];
        if (e >= 1 << 24)
            e = 1 << 24, ms_lv[k].st = 2;
        break;
    case 2:
        e = e - (int32_t)ENV_LIN[clamp(ms_p(b, MID_E2DEC), 0, 127)];
        e = e < sus ? sus : e;
        break;
    default:
        e -= (int32_t)ENV_LIN[clamp(ms_p(b, MID_E2REL), 0, 127)];
        e = e < 0 ? 0 : e;
        break;
    }
    return ms_lv[k].e2 = e;
}
/* the LINE: an input on T1 / T2 (voc_tin_block's, on the track's scale) through its HPF -> LPF (PATH FILTER, or MIX:
 * with its VCOs and NOISE, at the newest key's pitch; SYNTH and FOLLOW: dry until they are built). EXT LVL the level
 * into the filter (the diodes), LEVEL after it; the VCA (KEYS / TRIG / DRONE) and EG 2 on the filters from track 3's
 * keys */
static void ms_line(uint32_t k, int32_t *out, uint32_t n)
{
    uint32_t b = MID_LINE, i, path = (uint32_t)ms_p(b, MID_PATH) & 3u, vca = (uint32_t)ms_p(b, MID_VCAMODE) % 3u;
    uint32_t inc1 = 0, inc2 = 0, pw = 0, q1, q2;
    int32_t mg, sweep, type, gi, go, hpc, lpc, eg, a0, a1, g1 = 0, g2 = 0, gn = 0, w1, w2;
    k35c_t ch, cl;
    k35_t *hp = &ms_ln[k & 1u][0], *lp = &ms_ln[k & 1u][1];
    if ((path != 1u && path != 2u) || !ms_ok)
        return;
    k &= 1u;
    mg = ms_mg(b, 1u + k);
    sweep = clamp(ms_p(b, MID_SWEEP) + ms_gsweep(b), -64, 63);
    type = ms_p(b, MID_TYPE) & 1;
    gi = ms_p(b, MID_EXTLVL) * 1804;        /* the track's full scale (~48000) at 20 mV: Q24 a sample, >> 15 */
    go = ms_p(b, MID_LEVEL) * 131;          /* LEVEL 100, EXT LVL 100: the filter's small-signal level the input's */
    eg = ms_line_eg(k, vca) >> 9;           /* (Q15) */
    a0 = ms_lv[k].a, a1 = vca == 0u ? 32767 : eg;   /* (the VCA, glided across the block) */
    ms_lv[k].a = a1;
    hpc = ms_cut(ms_p(b, MID_HPCUT), mg, ms_p(b, MID_HPMG), eg, ms_p(b, MID_HPEG)) + (sweep > 0 ? sweep * 520 : 0);
    lpc = ms_cut(ms_p(b, MID_LPCUT), mg, ms_p(b, MID_LPMG), eg, ms_p(b, MID_LPEG)) + (sweep < 0 ? sweep * 520 : 0);
    w1 = ms_p(b, MID_V1WAVE) & 3, w2 = ms_p(b, MID_V2WAVE) & 3;
    if (path == 2u) {                       /* MIX: one copy of each VCO (half the CARRIER's drive: the LINE's
                                             * filter out is >> 7, the voice's >> 8) */
        int32_t p = ms_key.pitch ? ms_key.pitch : 60 * 16;
        inc1 = pitch_inc((uint32_t)clamp(p + (ms_p(b, MID_V1SCALE) - 2) * 192, 0, 2047));
        inc2 = pitch_inc((uint32_t)clamp(p + (ms_p(b, MID_V2SCALE) - 1) * 192 + ms_p(b, MID_V2PITCH) * 3, 0, 2047));
        inc1 += (uint32_t)((int32_t)(inc1 >> 12) * ms_key.fine), inc2 += (uint32_t)((int32_t)(inc2 >> 12) * ms_key.fine);
        pw = (uint32_t)(0x0CCCCCCCu + (uint32_t)clamp(ms_p(b, MID_V1PW), 0, 127) * 0x01CCCCCCu);
        g1 = (int32_t)(((int64_t)ms_drive * ms_p(b, MID_V1LVL)) >> 8);   /* (Q24 a Q15 sample, >> 15) */
        g2 = type ? 0 : (int32_t)(((int64_t)ms_drive * ms_p(b, MID_V2LVL)) >> 8);
        gn = type ? 0 : (int32_t)(((int64_t)ms_drive * ms_p(b, MID_NOISE)) >> 8);
    }
    q1 = ms_lv[k].ph[0], q2 = ms_lv[k].ph[1];
    k35_set(&ch, hpc, ms_p(b, MID_HPPEAK) * 258);
    k35_set(&cl, lpc, ms_p(b, MID_LPPEAK) * 258);
    {                                       /* (the pads' LEDs: the LINE's MG, cutoffs, EG 2; GATE: an input
                                             * there, or the VCA open on a key) */
        ms_led_t *L = &ms_led_acc[1];
        int32_t pk = 0;
        for (i = 0; i < n; i += 4u)
            pk = out[i] > pk ? out[i] : -out[i] > pk ? -out[i] : pk;
        L->on = 1, L->gate |= (uint8_t)((pk > 1500 && a1 > 1000) || (vca && ms_key.gate));
        L->mg = (int16_t)clamp(mg, -32767, 32767), L->mgph = ms_mgph[1u + k];
        L->hp = (int16_t)clamp(hpc, 0, 32767), L->lp = (int16_t)clamp(lpc, 0, 32767);
        if (eg > L->e2)
            L->e2 = (int16_t)eg;
    }
    for (i = 0; i < n; i++) {
        int32_t x = (int32_t)(((int64_t)out[i] * gi) >> 15), y, a = a0 + (((a1 - a0) * (int32_t)i) >> CTL_LOG2);
        if (path == 2u) {
            int32_t o1 = w1 == 0 ? osc_tri(q1) : w1 == 1 ? osc_saw(q1, inc1) : w1 == 2 ? osc_pulse(q1, inc1, pw) :
                         (int32_t)(noise32(&ms_lv[k].nz) >> 17) - 16384, o2;
            x += (int32_t)(((int64_t)o1 * g1) >> 15);
            if (g2) {
                o2 = w2 == 0 ? osc_saw(q2, inc2) : w2 == 2 ? osc_pulse(q2, inc2, 0x1C000000u) : osc_pulse(q2, inc2, 0x80000000u);
                if (w2 == 3)
                    o2 = (o1 * o2) >> 15;
                x += (int32_t)(((int64_t)o2 * g2) >> 15);
            }
            if (gn)
                x += (int32_t)(((int64_t)((int32_t)(noise32(&ms_lv[k].nz) >> 16) - 32768) * gn) >> 15);
            q1 += inc1, q2 += inc2;
        }
        if (!type)
            x = k35_m24(k35_tick(hp, &ch, x, 1), MS_K24_58);
        y = k35_tick(lp, &cl, x, 0) >> 7;
        y = (int32_t)(((int64_t)y * go) >> 15);
        out[i] = a == 32767 ? y : (int32_t)(((int64_t)y * a) >> 15);
    }
    ms_lv[k].ph[0] = q1, ms_lv[k].ph[1] = q2;
}

#include "mesh_slots.h"                                 /* the filter slots (ROADMAP item 8) */
