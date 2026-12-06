/* SPDX-License-Identifier: GPL-3.0-only */
/* Mewcoder Mesh: the ARP (smk37-devtools mesh-ui-spec.md §12, build 3), in SLOOP's arp's place on the two lanes that
 * play notes: MS (track 3, the carrier's) and HARM (track 1). Included by seq.c (the Mesh build only), after the
 * scale's helpers; arp_tick hands the two lanes here.
 *   Every value a Mesh ID, LANE-RELATIVE: 0xC0 + MA_* is the selected lane's (mesh_id.h: the motion, recorded on a
 *   lane, carries its lane). The bars of the moving gate (§12.2b) and the PLAYED pattern (§12.5) ride with the lane
 *   in the Mesh project (mesh_store.c).
 *   A step is a pure function of its number (ma_eval): what plays, and what the page draws before it plays, are the
 *   same code. Randomness is a hash of (SEED, the step): SEED 0 draws a new salt every pass of the pattern.
 *   The clock is SLOOP's (core.h BEAT_U units a beat: every RATE exact, triplets, dotted, 1/64). */
#if !SMK_MESH_BUILD
#error "mesh_arp.h: the Mesh build only"
#endif

enum {
    MA_SRC, MA_STYLE, MA_RATE, MA_GATE,                    /* ARP */
    MA_OCT, MA_OMODE, MA_REPS, MA_SWING,                   /* ARP 2 (K8: FREE's ms while RATE is FREE) */
    MA_TSTEPS, MA_DIST, MA_RETRIG, MA_OFFSET,              /* ARP 3 */
    MA_MUTATE, MA_DEVIATE, MA_VAR, MA_SEED,                /* VARY */
    MA_TGEN, MA_TA, MA_TB, MA_TC,                          /* MOVES: TRANSPOSE's generator (A hits / density, B steps, */
    MA_DGEN, MA_DA, MA_DB, MA_DC,                          /* MOVES 2: DEVIATE's     C rotate / seed) */
    MA_NGEN, MA_NA, MA_NB, MA_DEPTH,                       /* NOTES */
    MA_NFROM, MA_GSRC, MA_PQUANT, MA_NC,                   /* INPUT */
    MA_CYCLE, MA_BAR, MA_MOVE, MA_MAMT,                    /* GATE */
    MA_BVAR, MA_BHITS, MA_BROT, MA_GAND,                   /* GATE 2 (the BAR's own: views of bar[BAR]) */
    MA_RSTEPS, MA_RHITS, MA_RROT, MA_ACCENT,               /* EUCLID (the rhythm: EUCLID / SEED) */
    MA_VEL, MA_DECAY, MA_HOLD, MA_ORDER,                   /* VEL */
    MA_FREE,
    MA_N
};
#define MID_ARP 0xC0u
enum { MAS_OFF, MAS_ARP, MAS_EUCLID, MAS_SEED, MAS_PLAYED };
enum { MST_UP, MST_DN, MST_UPDN, MST_DNUP, MST_UPANDDN, MST_DNANDUP, MST_CONV, MST_DIVG, MST_CONDIV, MST_PINKY,
       MST_PINKYUD, MST_THUMB, MST_THUMBUD, MST_PLAYED, MST_CHORD, MST_RND, MST_RNDOTHER, MST_RNDONCE, MST_WALK,
       MST_REPEAT, MST_N };
enum { MG_OFF, MG_CYCLE, MG_EUCLID, MG_SEED };            /* TRANSPOSE's generator (DEVIATE's / NOTES': OFF EUCLID SEED,
                                                             * stored 0 1 2) */
enum { MGS_KEYS, MGS_VOICE, MGS_PATTERN, MGS_MSGATE };
enum { MV_NONE, MV_ROTATE, MV_HITS, MV_SEED };
enum { MVL_PLAYED, MVL_FIXED, MVL_RAMP, MVL_ACCENT };
#define MA_RATE_N 17u
#define MA_FREE_R 16u                                       /* RATE FREE */
/* RATE: beats a step, num / den: 1/1 .. 1/64, the triplets 1/4T .. 1/64T, the dotted 1/4D .. 1/32D, FREE */
static const uint8_t MA_RNUM[MA_RATE_N] = {4, 2, 1, 1, 1, 1, 1, 2, 1, 1, 1, 1, 3, 3, 3, 3, 1};
static const uint8_t MA_RDEN[MA_RATE_N] = {1, 1, 1, 2, 4, 8, 16, 3, 3, 6, 12, 24, 2, 4, 8, 16, 4};
#define MA_TICK (BEAT_U / 48u)
static uint8_t ma_mlen = 4, ma_gpat;                       /* MOTION's length, the MS GATE's pattern (ms_pins copies them) */
/* the MS GATE's patterns (GATE > PATTERN 1-8; the MS GATE section's own, until it plays: §12.2b GATE MS GATE) */
static const uint16_t MS_GPAT16[8] = {0xFFFFu, 0x5555u, 0x1111u, 0x7777u, 0x3333u, 0x9249u, 0x2D2Du, 0x0F0Fu};                              /* PLAYED's resolution: 1/48 beat (1/32T = 4, 1/32 = 6) */
#define MA_PLN 32u                                         /* (PLAYED: 32 notes a lane; the project sector's room) */

typedef struct { uint8_t var, hits, rot, rsv; uint16_t pat; } ma_bar_t;   /* a bar of the gate's cycle (hits 0: the
                                                             * EUCLID page's) */
typedef struct { uint16_t at, len; uint8_t rank, vel; } ma_ev_t;          /* PLAYED: a note, its place in the chord */
typedef struct {
    int16_t v[MA_N];
    ma_bar_t bar[8];
    uint16_t plen;                                          /* PLAYED: the pattern's length (ticks; 0: none yet) */
    uint8_t pn, rsv;
    ma_ev_t ev[MA_PLN];
} ma_lane_t;
static ma_lane_t mal[2] __attribute__((section(".pool")));   /* lane 0 MS (track 3), 1 HARM (track 1) */
static struct {
    uint32_t step, pos, lim, slen;                          /* the next step's number; stopped / FREE: units into it */
    uint64_t abs;                                           /* playing: the grid's step last played */
    uint8_t started, odd, walk, cap;                        /* cap: PLAYED 1 armed (REC), 2 capturing */
    uint8_t note[4];
    uint32_t off[4];                                        /* units to each one's end */
    uint8_t rat, ratnote[4], ratn, ratvel;                  /* ratchets left, their notes */
    uint32_t ratu, ratt;
    uint32_t salt, ct, pt;                                  /* seed 0's salt; PLAYED: capture, playback (units) */
    uint8_t vel, capn[MA_PLN];                              /* the last key's velocity; the captured notes */
    uint32_t ls, lb;                                        /* the step last played (before OFFSET) and its bar: the
                                                             * page's picture follows them (mesh_ui.c mz_arp_pic) */
} mar[2] __attribute__((section(".pool")));

static const int16_t MA_DEF[MA_N] = {
    MAS_OFF, MST_UP, 4, 50, 1, 0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0,
    MG_OFF, 4, 8, 0, MG_OFF, 3, 8, 0, MG_OFF, 3, 8, 0, 0, MGS_KEYS, 2, 0,
    1, 0, MV_NONE, 1, 0, 0, 0, 0, 16, 7, 0, 4, MVL_FIXED, 0, 0, 0, 250};
_Static_assert(sizeof MA_DEF / sizeof MA_DEF[0] == MA_N, "MA_DEF: one a value");

static uint32_t ma_lane_of(const track_t *t) { return t == &trk[0] ? 1u : 0u; }
static track_t *ma_track(uint32_t l) { return l ? &trk[0] : &trk[VOC_TRK]; }
static void ma_defaults(uint32_t l)
{
    uint32_t i;
    ma_lane_t *L = &mal[l & 1u];
    memset(L, 0, sizeof *L);
    for (i = 0; i < MA_N; i++)
        L->v[i] = MA_DEF[i];
    for (i = 0; i < 8u; i++)
        L->bar[i].pat = 0xFFFFu;
}

static uint32_t ma_h(uint32_t a, uint32_t b, uint32_t c)  /* a hash: the same in, the same out */
{
    uint32_t x = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 1u) * 0xC2B2AE3Du;
    x ^= x >> 15, x *= 0x2C1B3C6Du, x ^= x >> 12, x *= 0x297A2D39u, x ^= x >> 15;
    return x;
}
static uint32_t ma_eu(uint32_t i, uint32_t steps, uint32_t hits, uint32_t rot)   /* Euclid: step i of steps a hit? */
{
    steps = steps ? steps : 1u;
    hits = hits > steps ? steps : hits;
    return ((((i + rot) % steps) * hits) % steps) < hits;
}
/* the step's length in clock units (RATE; FREE: its ms at the tempo) */
static uint32_t ma_units(const ma_lane_t *L)
{
    uint32_t r = (uint32_t)L->v[MA_RATE] % MA_RATE_N, bpm = song.g[G_BPM] > 0 ? (uint32_t)song.g[G_BPM] : 120u;
    if (r == MA_FREE_R)
        return (uint32_t)clamp(L->v[MA_FREE], 20, 2000) * (FS / 1000u) * bpm;
    return BEAT_U / MA_RDEN[r] * MA_RNUM[r];
}
static uint32_t ma_spb(const ma_lane_t *L)                  /* steps a bar (4 beats), at least 1 */
{
    uint32_t u = ma_units(L), s = u ? 4u * BEAT_U / u : 16u;
    return s ? s : 1u;
}
static int32_t ma_shift(const track_t *t, int32_t n, int32_t d)   /* d scale degrees (QUANT on), or semitones */
{
    if (!t->p[P_QUANT])
        return n + d;
    if (d > 0)
        return (int32_t)scale_up(t, (uint32_t)clamp(n, 0, 127), (uint32_t)d);
    {
        uint32_t mask = t->p[P_SCALE] ? scale_mask(t) : SCALE_MASK[2];
        int32_t g = 96;
        while (d < 0 && g--) {
            n--;
            if ((mask >> (uint32_t)((n - t->p[P_ROOT] + 120) % 12)) & 1u)
                d++;
        }
    }
    return n;
}
/* a generator's hit at step s: EUCLID A of B, rotated C; SEED: density A / 16 over B steps, the seed C (0: salt) */
static int ma_gen(uint32_t g, int32_t a, int32_t b, int32_t c, uint32_t s, uint32_t sd, uint32_t salt)
{
    uint32_t B = (uint32_t)clamp(b, 1, 16);
    if (g == MG_EUCLID)
        return (int)ma_eu(s % B, B, (uint32_t)clamp(a, 0, 16), (uint32_t)clamp(c, 0, 999) % B);
    if (g == MG_SEED)
        return (int)((ma_h(c ? (uint32_t)c + sd : salt, s % B, 3u) & 15u) < (uint32_t)clamp(a, 0, 16));
    return 0;
}

typedef struct {
    uint8_t on, n, note[4], vel, rat, tie, tr, dev, mut;    /* tr: transposed (+1 up, 2 down); dev: 1 ratchet 2 rest 3 tie */
} ma_out_t;
/* the place in a list of n the style plays at k (WALK: its own, below) */
static uint32_t ma_pos(uint32_t st, uint32_t k, uint32_t n, uint32_t sd)
{
    uint32_t P, j, m, q;
    if (n < 2u)
        return 0;
    switch (st) {
    case MST_DN: return n - 1u - k % n;
    case MST_UPDN: P = 2u * n - 2u, j = k % P; return j < n ? j : P - j;
    case MST_DNUP: P = 2u * n - 2u, j = k % P; return j < n ? n - 1u - j : j - (n - 1u);
    case MST_UPANDDN: P = 2u * n, j = k % P; return j < n ? j : P - 1u - j;
    case MST_DNANDUP: P = 2u * n, j = k % P; return j < n ? n - 1u - j : j - n;
    case MST_CONV: j = k % n; return (j & 1u) ? n - 1u - j / 2u : j / 2u;
    case MST_DIVG: j = n - 1u - k % n; return (j & 1u) ? n - 1u - j / 2u : j / 2u;
    case MST_CONDIV: P = 2u * n - 2u, j = k % P; j = j < n ? j : P - j; return (j & 1u) ? n - 1u - j / 2u : j / 2u;
    case MST_PINKY: P = 2u * (n - 1u), j = k % P; return (j & 1u) ? n - 1u : j / 2u;
    case MST_PINKYUD:
        m = n - 1u, q = m > 1u ? 2u * m - 2u : 1u, j = (k / 2u) % q;
        return (k & 1u) ? n - 1u : (j < m ? j : q - j);
    case MST_THUMB: P = 2u * (n - 1u), j = k % P; return (j & 1u) ? 1u + j / 2u : 0u;
    case MST_THUMBUD:
        m = n - 1u, q = m > 1u ? 2u * m - 2u : 1u, j = (k / 2u) % q;
        return (k & 1u) ? 1u + (j < m ? j : q - j) : 0u;
    case MST_RND: return ma_h(sd, k, 11u) % n;
    case MST_RNDOTHER:
    case MST_RNDONCE: {                                     /* a shuffle of the n: each once (ONCE: the same one kept) */
        uint8_t p[16];
        uint32_t i, c = st == MST_RNDONCE ? 0u : k / n;
        for (i = 0; i < n && i < 16u; i++)
            p[i] = (uint8_t)i;
        for (i = n - 1u; i > 0; i--) {
            uint32_t r = ma_h(sd, c, 100u + i) % (i + 1u);
            uint8_t x = p[i];
            p[i] = p[r], p[r] = x;
        }
        return p[k % n];
    }
    case MST_WALK: {                                        /* a step up or down from the bottom, bouncing (64 a walk) */
        uint32_t w = 0, i;
        for (i = 1; i <= k % 64u; i++)
            w = !w ? 1u : w == n - 1u ? w - 1u : (ma_h(sd, i, 13u) & 1u) ? w + 1u : w - 1u;
        return w;
    }
    case MST_REPEAT: return n - 1u;                         /* (the list as played: the last) */
    default: return k % n;                                  /* UP, AS PLAYED */
    }
}
/* step s of lane L on the notes lst[n] (sorted, or as played for AS PLAYED / ORDER / REPEAT), in bar `bar` of the
 * cycle: what it plays. The page's preview and the arp call it alike */
static void ma_eval(const track_t *t, const ma_lane_t *L, uint32_t s, const uint8_t *lst, uint32_t n, uint32_t bar,
                    uint32_t spb, uint32_t salt, ma_out_t *o)
{
    const int16_t *v = L->v;
    uint32_t cyc = (uint32_t)clamp(v[MA_CYCLE], 1, 8), b = bar % cyc, src = (uint32_t)v[MA_SRC], st = (uint32_t)v[MA_STYLE];
    uint32_t mv = (uint32_t)v[MA_MOVE], var = cyc > 1u ? L->bar[b].var & 7u : (uint32_t)v[MA_VAR] & 7u;
    int32_t amt = v[MA_MAMT], hits = L->bar[b].hits ? L->bar[b].hits : v[MA_RHITS], rot = v[MA_RROT] + L->bar[b].rot;
    uint32_t sd = mv == MV_SEED ? (uint32_t)(amt * (int32_t)b) : 0u, seed = v[MA_SEED] ? (uint32_t)v[MA_SEED] + sd : salt;
    uint32_t rst = (uint32_t)clamp(v[MA_RSTEPS], 2, 16), reps = (uint32_t)clamp(v[MA_REPS], 1, 4), k, p, q, i, pedal = 0;
    uint32_t oct = (uint32_t)clamp(v[MA_OCT], 1, 4), pass, o8 = 0, octs;
    uint16_t gp = L->bar[b].pat;
    int32_t note;
    memset(o, 0, sizeof *o);
    o->vel = 100;
    if (!n || src == MAS_OFF)
        return;
    if (mv == MV_ROTATE)
        rot += amt * (int32_t)b;
    if (mv == MV_HITS)
        hits += amt * (int32_t)b;
    hits = clamp(hits, 0, 16), rot = ((rot % 16) + 16) % 16;
    o->on = 1;
    if (src == MAS_EUCLID)
        o->on = (uint8_t)ma_eu(s % rst, rst, (uint32_t)hits, (uint32_t)rot);
    else if (src == MAS_SEED)
        o->on = (uint8_t)((ma_h(v[MA_RROT] ? (uint32_t)v[MA_RROT] + sd : salt, s % rst, 7u) & 15u) < (uint32_t)hits);
    q = (s % spb) * 16u / spb;                              /* the step's place in its bar's 16 */
    if (mv == MV_ROTATE && amt)
        q = (q + 16u - (uint32_t)(((amt * (int32_t)b) % 16 + 16) % 16)) % 16u;
    if (v[MA_GSRC] == MGS_PATTERN && !((gp >> q) & 1u))
        o->on = 0;
    if (v[MA_GSRC] == MGS_MSGATE && !((MS_GPAT16[ma_gpat & 7u] >> ((s % spb) * 16u / spb)) & 1u))
        o->on = 0;
    k = s / reps;
    switch (var) {                                          /* VARIATION A-H (§12.3) */
    case 1: if (s % 3u == 2u) o->on = 0; break;             /* B skip every 3rd */
    case 3: k = s / 2u / reps; if (s & 1u) o->vel = 60; break;   /* D echo: each twice, the second quieter */
    case 4: k = s / 2u / reps; pedal = s & 1u; break;       /* E pedal: the lowest between every step */
    case 5: if (s % 16u == 15u) o->rat = 3; break;          /* F stutter-end */
    case 6:                                                 /* G half time, the second bar */
        if ((s / spb) & 1u) {
            if (s & 1u)
                o->on = 0;
            k = ((s / spb) * spb + (s % spb) / 2u) / reps;
        }
        break;
    default: break;
    }
    /* the note: the style's place, its octave (OCT MODE) */
    {
        uint32_t P = st == MST_UPDN || st == MST_DNUP || st == MST_CONDIV ? (n > 1u ? 2u * n - 2u : 1u) :
                     st == MST_UPANDDN || st == MST_DNANDUP ? 2u * n : st == MST_PINKY || st == MST_THUMB ? (n > 1u ? 2u * (n - 1u) : 1u) :
                     st == MST_PINKYUD || st == MST_THUMBUD ? (n > 2u ? 2u * (2u * (n - 1u) - 2u) : 2u) : n;
        pass = k / (P ? P : 1u);
    }
    p = pedal ? 0u : ma_pos(st, k, n, seed);
    octs = oct;
    switch ((uint32_t)v[MA_OMODE] & 3u) {
    case 1: o8 = octs - 1u - pass % octs; break;            /* DOWN */
    case 2: { uint32_t P2 = octs > 1u ? 2u * octs - 2u : 1u, j = pass % P2; o8 = j < octs ? j : P2 - j; } break;
    case 3: o8 = octs > 1u && (k & 1u) ? 1u + (k / 2u) % (octs - 1u) : 0u; break;   /* ALT */
    default: o8 = pass % octs; break;                       /* UP */
    }
    if (pedal)
        o8 = 0;
    /* NOTES: a hit plays another of the held notes, within DEPTH places (8: any) */
    if (!pedal && v[MA_NGEN] && n > 1u &&
        ma_gen((uint32_t)v[MA_NGEN] + 1u, v[MA_NA], v[MA_NB], v[MA_NC], s, sd, salt)) {
        uint32_t dp = (uint32_t)clamp(v[MA_DEPTH], 0, 7) + 1u, r = ma_h(seed, s, 21u), d = dp >= 8u ? n - 1u : dp;
        d = 1u + (r >> 4) % (d < n - 1u ? d : n - 1u);
        p = (r & 1u) ? (p + d) % n : (p + n - d % n) % n;
        o->mut = 1;
    }
    /* MUTATE: another held note, or an octave either way */
    if (!pedal && v[MA_MUTATE] && ma_h(seed, s, 31u) % 100u < (uint32_t)v[MA_MUTATE]) {
        uint32_t r = ma_h(seed, s, 32u);
        if ((r & 3u) != 0u && n > 1u)
            p = (p + 1u + (r >> 3) % (n - 1u)) % n;
        else
            o8 = (r & 4u) || o8 == 0u ? o8 + 1u : o8 - 1u;
        o->mut = 1;
    }
    if (var == 7u && ((s / spb) & 1u))                      /* H reverse every other bar */
        p = n - 1u - p;
    note = (int32_t)lst[p] + 12 * (int32_t)o8 + (var == 2u && s % 4u == 3u ? 12 : 0);   /* (C: an octave every 4th) */
    /* TRANSPOSE: DISTANCE x 1 .. STEPS, by its generator */
    if (v[MA_TSTEPS] > 0 && v[MA_TGEN]) {
        int32_t ts = v[MA_TSTEPS], x = 0;
        uint32_t B = (uint32_t)clamp(v[MA_TB], 1, 16);
        if (v[MA_TGEN] == MG_CYCLE) {                       /* a pass of the pattern each step further, then back */
            uint32_t pl = src == MAS_EUCLID || src == MAS_SEED ? rst : 16u, c = (s / pl) % (2u * (uint32_t)ts);
            x = (int32_t)(c <= (uint32_t)ts ? c : 2u * (uint32_t)ts - c);
        } else if (ma_gen((uint32_t)v[MA_TGEN], v[MA_TA], v[MA_TB], v[MA_TC], s, sd, salt)) {
            x = v[MA_TGEN] == MG_EUCLID ? 1 + (int32_t)((s / B) % (uint32_t)ts)
                                        : (int32_t)(ma_h(v[MA_TC] ? (uint32_t)v[MA_TC] + sd : salt, s, 41u) % (2u * (uint32_t)ts + 1u)) - ts;
        }
        if (x) {
            note = ma_shift(t, note, x * v[MA_DIST]);
            o->tr = (uint8_t)(x * v[MA_DIST] > 0 ? 1 : 2);
        }
    }
    o->note[0] = (uint8_t)clamp(note, 0, 127), o->n = 1;
    if (st == MST_CHORD && !pedal) {                        /* CHORD: the held notes together (4), the octave in turn */
        for (i = 0; i < n && i < 4u; i++)
            o->note[i] = (uint8_t)clamp((int32_t)lst[i] + 12 * (int32_t)(pass % octs) + (note - ((int32_t)lst[p] + 12 * (int32_t)o8)), 0, 127);
        o->n = (uint8_t)(n < 4u ? n : 4u);
    }
    /* DEVIATE: a ratchet, a rest, a tie (dice: DEVIATE %; a generator: its hits, DEVIATE % of them) */
    if (v[MA_DEVIATE] && ma_h(seed, s, 51u) % 100u < (uint32_t)v[MA_DEVIATE] &&
        (!v[MA_DGEN] || ma_gen((uint32_t)v[MA_DGEN] + 1u, v[MA_DA], v[MA_DB], v[MA_DC], s, sd, salt))) {
        uint32_t kd = ma_h(v[MA_DC] ? (uint32_t)v[MA_DC] + sd : seed, s, 52u) % 3u;
        o->dev = (uint8_t)(1u + kd);
        if (kd == 0u)
            o->rat = (uint8_t)(2u + (ma_h(seed, s, 53u) & 1u));
        else if (kd == 1u)
            o->on = 0;
        else
            o->tie = 1;
    }
    /* VELOCITY */
    switch ((uint32_t)v[MA_VEL] & 3u) {
    case MVL_RAMP: o->vel = (uint8_t)(o->vel * (40u + 87u * (s % 16u) / 15u) / 100u); break;
    case MVL_ACCENT: o->vel = (uint8_t)(ma_eu(s % 16u, 16u, (uint32_t)clamp(v[MA_ACCENT], 0, 16), 0u) ? 127u : o->vel * 70u / 100u); break;
    default: break;
    }
}

/* ---- playing ---- */
/* the HARM lane's notes reach the harmoniser as keys (smk_harm.h HM_SK: a key always gets a voice, a pad's interval
 * gives way and comes back), not as the sequence (HM_SQ, which arp_tick's caller sets: the lowest holder, dropped when
 * the pads hold the voices; the owner, 2026-12-06: "intervals stay on and the ARP notes aren't treated as keys") */
#ifdef SMK_HARM
#define MA_AS_KEY(l, x) do { uint8_t hs_ = hm_src; if (l) hm_src = HM_SK; x; hm_src = hs_; } while (0)
#else
#define MA_AS_KEY(l, x) do { (void)(l); x; } while (0)
#endif
static void ma_end(track_t *t, uint32_t l, uint32_t i)      /* sounding note i ends */
{
    if (mar[l].note[i]) {
        MA_AS_KEY(l, trk_note_off(t, mar[l].note[i]));
        seq_out_off(t, mar[l].note[i]);
        mar[l].note[i] = 0;
    }
}
static void ma_end_all(track_t *t, uint32_t l)
{
    uint32_t i;
    for (i = 0; i < 4u; i++)
        ma_end(t, l, i);
    mar[l].rat = 0;
}
static void ma_play(track_t *t, uint32_t l, uint32_t nt, uint32_t vel, uint32_t len)   /* (recorded: what you hear) */
{
    uint32_t i, j = 0;
    for (i = 0; i < 4u; i++)
        if (mar[l].note[i] == nt)
            ma_end(t, l, i);
    for (i = 0; i < 4u && mar[l].note[i]; i++)
        ;
    if (i == 4u) {                                          /* (all four sounding: the soonest to end gives way) */
        for (i = 1; i < 4u; i++)
            if (mar[l].off[i] < mar[l].off[j])
                j = i;
        ma_end(t, l, j);
        i = j;
    }
    vel = vel ? (vel > 127u ? 127u : vel) : 1u;
    MA_AS_KEY(l, trk_note_on(t, nt, vel));
    seq_out_on(t, nt, vel);
    if (((song.rec >> trk_index(t)) & 1u) && song.playing)
        rec_note(t, nt, vel, 0, 0);
    mar[l].note[i] = (uint8_t)nt, mar[l].off[i] = len ? len : 1u;
}
/* the notes the arp plays from, as they sound now: the held keys (through the scale as it is now, as arp_list),
 * CHORD: a lone key's triad in the scale, TRACKER: the sung note's (the harmoniser's tracker). Sorted unless AS
 * PLAYED / ORDER PLAYED / REPEAT; *last: the newest */
static uint32_t ma_notes(track_t *t, const ma_lane_t *L, uint8_t *lst)
{
    uint32_t n = 0, i, j, ti = trk_index(t), from = (uint32_t)L->v[MA_NFROM], st = (uint32_t)L->v[MA_STYLE];
    if (from == 2u) {                                       /* TRACKER: the sung note and two scale degrees over it */
#ifdef SMK_HARM
        uint32_t tn = hm.tnote;
        if (!tn || !hm_on)
            return 0;
        lst[0] = (uint8_t)tn, lst[1] = (uint8_t)clamp((int32_t)scale_up(t, tn, 2u), 0, 127);
        lst[2] = (uint8_t)clamp((int32_t)scale_up(t, tn, 4u), 0, 127);
        return 3;
#else
        return 0;
#endif
    }
    for (i = 0; i < t->nheld && n < 16u; i++) {
        uint32_t x = t->held[i], s = held_key[ti][i];
        if (s) {
            x = kb_pitch(t, (s & 31u) - 1u, (int32_t)(s >> 5) - 3);
            if (x == KB_SILENT)
                continue;
            x = (uint32_t)clamp((int32_t)x + held_dt[ti][i], 0, 127);
        }
        for (j = 0; j < n && lst[j] != x; j++)
            ;
        if (j == n)
            lst[n++] = (uint8_t)x;
    }
    if (from == 1u && n == 1u) {                            /* CHORD: one key, its triad in the scale */
        lst[1] = (uint8_t)clamp((int32_t)scale_up(t, lst[0], 2u), 0, 127);
        lst[2] = (uint8_t)clamp((int32_t)scale_up(t, lst[0], 4u), 0, 127);
        n = 3;
    }
    if (st != MST_PLAYED && st != MST_REPEAT && !L->v[MA_ORDER])
        for (i = 1; i < n; i++)
            for (j = i; j > 0 && lst[j - 1u] > lst[j]; j--) {
                uint8_t x = lst[j];
                lst[j] = lst[j - 1u], lst[j - 1u] = x;
            }
    return n;
}
/* the singer above the vocoder's THRESHOLD (SILENCE > THRESHOLD), on the input's own peak (the vocoder's detector runs
 * only while VOC does): open at once, shut 120 ms after the voice falls below it */
static uint32_t ma_vhold;
static void ma_voice_block(uint32_t adv)                    /* (once a block, before both lanes: ma_tick on track 1) */
{
    static const uint16_t THR[VOC_THR_N] = {                /* -54 .. -24 dBFS in 1 dB (32768 x 10^(dB/20)) */
        65, 73, 82, 92, 104, 116, 130, 146, 164, 184, 207, 232, 260, 292, 328, 368, 413, 463, 519, 583, 654, 734, 823, 924, 1036, 1163, 1305, 1464, 1642, 1843, 2068};
    uint32_t pk = uin_apk;
    uin_apk = 0;
    if (VOC_AUDIO_ON && pk >= THR[voc_thr % VOC_THR_N])
        ma_vhold = BEAT_U / 500u * (song.g[G_BPM] > 0 ? (uint32_t)song.g[G_BPM] : 120u);   /* (120 ms in clock units) */
    else
        ma_vhold = ma_vhold > adv ? ma_vhold - adv : 0u;
}
/* PLAYED: the capture's end, each note's place in the chord and its time on the grid (QUANTISE: OFF keeps it; else
 * per note the nearer of the straight grid and its triplet) */
static uint32_t ma_q(uint32_t x, uint32_t pq)
{
    static const uint8_t G[4][2] = {{1, 1}, {6, 4}, {12, 8}, {24, 16}};   /* ticks: 1/32, 1/32T; 1/16, 1/16T; 1/8, 1/8T */
    uint32_t a = G[pq & 3u][0], b = G[pq & 3u][1], qa = (x + a / 2u) / a * a, qb = (x + b / 2u) / b * b;
    uint32_t da = qa > x ? qa - x : x - qa, db = qb > x ? qb - x : x - qb;
    return da <= db ? qa : qb;
}
static void ma_cap_end(uint32_t l)
{
    ma_lane_t *L = &mal[l];
    uint8_t srt[MA_PLN];
    uint32_t i, j, m = 0, pq = (uint32_t)L->v[MA_PQUANT] & 3u, plen = (uint32_t)clamp(ma_mlen, 1, 16) * 192u;
    for (i = 0; i < L->pn; i++) {                           /* the distinct notes, low to high: a note's rank is its place */
        for (j = 0; j < m && srt[j] != mar[l].capn[i]; j++)
            ;
        if (j == m)
            srt[m++] = mar[l].capn[i];
    }
    for (i = 1; i < m; i++)
        for (j = i; j > 0 && srt[j - 1u] > srt[j]; j--) {
            uint8_t x = srt[j];
            srt[j] = srt[j - 1u], srt[j - 1u] = x;
        }
    for (i = 0; i < L->pn; i++) {
        uint32_t at = L->ev[i].at, len = L->ev[i].len ? L->ev[i].len : (uint32_t)(plen - at);
        for (j = 0; j < m && srt[j] != mar[l].capn[i]; j++)
            ;
        if (pq) {
            uint32_t e = ma_q(at + len, pq);
            at = ma_q(at, pq);
            len = e > at ? e - at : (pq == 1u ? 4u : pq == 2u ? 8u : 16u);
        }
        L->ev[i].at = (uint16_t)(at % plen), L->ev[i].len = (uint16_t)(len ? len : 1u), L->ev[i].rank = (uint8_t)j;
    }
    L->plen = (uint16_t)plen;
    mar[l].cap = 0, mar[l].pt = 0;
}
/* the keys (seq.c input_on / input_off, the lane's track): the velocity kept; PLAYED's capture */
static void ma_key(track_t *t, uint32_t note, uint32_t vel, int on)
{
    uint32_t l = ma_lane_of(t), i;
    if (t != &trk[0] && t != &trk[VOC_TRK])
        return;
    if (on)
        mar[l].vel = (uint8_t)vel;
    if (on && mar[l].cap == 1u) {                           /* the first key: the capture starts */
        mar[l].cap = 2, mar[l].ct = 0, mal[l].pn = 0;
        t->p[P_AMODE] = 0;                                  /* (capturing: the keys sound as played, not through the arp) */
        t->p[P_AHOLD] = 0;                                  /* (.. and not latched: with HOLD on, KBD HOLD (seq.c kh_on)
                                                             * kept every release from input_off, so no note ended and
                                                             * each ran to the pattern's end: the owner, 2026-12-06) */
    }
    if (mar[l].cap != 2u)
        return;
    if (on && mal[l].pn < MA_PLN) {
        i = mal[l].pn++;
        mal[l].ev[i].at = (uint16_t)(mar[l].ct / MA_TICK), mal[l].ev[i].len = 0, mal[l].ev[i].vel = (uint8_t)vel;
        mar[l].capn[i] = (uint8_t)note;
    } else if (!on) {
        for (i = mal[l].pn; i-- > 0;)
            if (mar[l].capn[i] == note && !mal[l].ev[i].len) {
                uint32_t d = mar[l].ct / MA_TICK - mal[l].ev[i].at;
                mal[l].ev[i].len = (uint16_t)(d ? d : 1u);
                break;
            }
    }
}
static void ma_played(track_t *t, uint32_t l, uint32_t adv, const uint8_t *lst, uint32_t n)
{
    const ma_lane_t *L = &mal[l];
    uint32_t span = (uint32_t)L->plen * MA_TICK, a, b, i;
    if (!L->plen || !L->pn || !n)
        return;
    if (song.playing) {
        uint64_t pos = (uint64_t)clk_beat * BEAT_U + clk_pos;
        b = (uint32_t)(pos % span);
        a = mar[l].started ? mar[l].pt : (b + span - adv) % span;
    } else {
        a = mar[l].started ? mar[l].pt : span - 1u;
        b = (a + adv) % span;
    }
    mar[l].started = 1, mar[l].pt = b;
    for (i = 0; i < L->pn; i++) {
        uint32_t at = (uint32_t)L->ev[i].at * MA_TICK, hit = a < b ? at > a && at <= b : at > a || at <= b;
        if (hit) {
            uint32_t r = L->ev[i].rank, nt = (uint32_t)clamp((int32_t)lst[r % n] + 12 * (int32_t)(r / n), 0, 127);
            ma_play(t, l, nt, L->v[MA_VEL] == MVL_FIXED ? 100u : L->ev[i].vel, (uint32_t)L->ev[i].len * MA_TICK);
        }
    }
}
/* once a block (seq.c arp_tick): the lane's arp */
static void ma_tick(track_t *t, uint32_t adv)
{
    uint32_t l = ma_lane_of(t), i, n, u, fire = 0, s = 0, bar, spb, slen;
    ma_lane_t *L = &mal[l];
    uint8_t lst[16];
    int open;
    ma_out_t o;
    if (t == &trk[0])
        ma_voice_block(adv);                                /* (track 1 ticks first: arp_tick's order) */
    t->p[P_AMODE] = (int16_t)(L->v[MA_SRC] && mar[l].cap != 2u ? AM_UP : 0);   /* (the keys to the arp, ARP's light) */
    t->p[P_AHOLD] = mar[l].cap == 2u ? 0 : L->v[MA_HOLD], t->p[P_AORDER] = L->v[MA_ORDER];   /* (PLAYED's capture: no latch) */
    for (i = 0; i < 4u; i++)                                /* the notes' ends */
        if (mar[l].note[i]) {
            if (mar[l].off[i] <= adv)
                ma_end(t, l, i);
            else
                mar[l].off[i] -= adv;
        }
    if (mar[l].cap == 2u) {                                 /* PLAYED: capturing, the motion's length */
        mar[l].ct += adv;
        if (mar[l].ct / MA_TICK >= (uint32_t)clamp(ma_mlen, 1, 16) * 192u)
            ma_cap_end(l);
    }
    if (mar[l].rat) {                                       /* a ratchet's next */
        if (mar[l].ratt <= adv) {
            mar[l].rat--;
            for (i = 0; i < mar[l].ratn; i++)
                ma_play(t, l, mar[l].ratnote[i], mar[l].ratvel, mar[l].ratu * (uint32_t)clamp(L->v[MA_GATE], 5, 100) / 100u);
            mar[l].ratvel = (uint8_t)(mar[l].ratvel * (100u - (uint32_t)clamp(L->v[MA_DECAY], 0, 100) / 2u) / 100u);
            mar[l].ratt = mar[l].ratu;
        } else {
            mar[l].ratt -= adv;
        }
    }
    n = ma_notes(t, L, lst);
    if (!L->v[MA_SRC] || !n) {
        if (!n)
            ma_end_all(t, l);
        mar[l].started = 0, t->arp_new = 0;
        return;
    }
    open = L->v[MA_GSRC] == MGS_VOICE || (L->v[MA_GSRC] == MGS_PATTERN && L->v[MA_GAND]) ? ma_vhold != 0u : 1;
    if (!open) {                                            /* the gate shut: what sounds ends, the arp waits */
        ma_end_all(t, l);
        mar[l].started = 0;
        return;
    }
    if (t->arp_new && L->v[MA_RETRIG] == 1) {               /* RETRIGGER NOTE: a new chord from its first step */
        mar[l].step = 0, mar[l].started = 0;
    }
    if (L->v[MA_SRC] == MAS_PLAYED) {
        t->arp_new = 0;
        if (mar[l].cap != 2u)
            ma_played(t, l, adv, lst, n);
        return;
    }
    u = ma_units(L), spb = ma_spb(L);
    if (song.playing && (uint32_t)L->v[MA_RATE] % MA_RATE_N != MA_FREE_R) {   /* on the transport's grid */
        uint64_t pos = (uint64_t)clk_beat * BEAT_U + clk_pos, ab;
        uint32_t into, r = (uint32_t)L->v[MA_RATE] % MA_RATE_N, sw = r >= 2u && r <= 6u ? (uint32_t)clamp(L->v[MA_SWING], 0, 100) * u / 200u : 0u;
        ab = pos / u, into = (uint32_t)(pos % u);
        slen = u;
        if (sw) {                                           /* odd steps sw late (grid_swing) */
            if (ab & 1u) {
                if (into < sw)
                    ab--, into += u, slen = u + sw;
                else
                    into -= sw, slen = u - sw;
            } else {
                slen = u + sw;
            }
        }
        if (!mar[l].started) {
            mar[l].started = 1;
            mar[l].abs = into * 4u >= slen * 3u ? ab : ab - 1u;   /* (the last quarter: the grid plays it) */
        }
        fire = ab != mar[l].abs;
        mar[l].abs = ab;
        if (L->v[MA_RETRIG] == 2)                           /* BAR: from the bar's first step */
            s = (uint32_t)((pos % (4ull * BEAT_U)) / u);
        else if (L->v[MA_RETRIG] == 0)
            s = (uint32_t)ab;
        else
            s = mar[l].step;
        bar = clk_beat / 4u;
    } else {                                                /* stopped, or FREE: from the first key */
        uint32_t r = (uint32_t)L->v[MA_RATE] % MA_RATE_N, sw = r >= 2u && r <= 6u ? (uint32_t)clamp(L->v[MA_SWING], 0, 100) * u / 200u : 0u;
        if (!mar[l].started) {
            mar[l].started = 1, mar[l].odd = 0;
            mar[l].pos = u - sw;
        }
        mar[l].lim = mar[l].odd ? u + sw : u - sw;
        mar[l].pos += adv;
        if (mar[l].pos >= mar[l].lim) {
            mar[l].pos = mar[l].pos - mar[l].lim < mar[l].lim ? mar[l].pos - mar[l].lim : 0;
            mar[l].odd ^= 1u;
            fire = 1;
        }
        slen = mar[l].odd ? u + sw : u - sw;
        s = mar[l].step;
        bar = s / spb;
    }
    t->arp_new = 0;
    if (!fire)
        return;
    mar[l].step++;
    mar[l].ls = s, mar[l].lb = bar;
    s += (uint32_t)clamp(L->v[MA_OFFSET], 0, 15);
    if (!L->v[MA_SEED] && s % 16u == 0u)
        mar[l].salt = rng();                                /* (SEED 0: new dice every pass) */
    ma_eval(t, L, s, lst, n, bar, spb, mar[l].salt, &o);
    if (!o.on)
        return;
    if (L->v[MA_VEL] == MVL_PLAYED && mar[l].vel)           /* (PLAYED: the keys' last velocity) */
        o.vel = (uint8_t)(o.vel * mar[l].vel / 100u);
    {
        uint32_t g = (uint32_t)clamp(L->v[MA_GATE], 5, 100), len = slen * g / 100u;
        if (o.tie)
            len = slen + slen * g / 100u;
        if (o.rat) {                                        /* ratchets: o.rat in the step */
            mar[l].ratu = slen / o.rat, mar[l].ratt = mar[l].ratu, mar[l].rat = (uint8_t)(o.rat - 1u);
            mar[l].ratn = o.n, mar[l].ratvel = o.vel;
            memcpy(mar[l].ratnote, o.note, 4);
            len = mar[l].ratu * g / 100u;
        }
        for (i = 0; i < o.n; i++)
            ma_play(t, l, o.note[i], o.vel, len);
    }
}
