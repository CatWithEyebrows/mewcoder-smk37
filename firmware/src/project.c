/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Projects: four slots in .noinit RAM (the song sections A..D), so they survive resets and UBOOT
 * entry. With FELUCCA_FLASH every save also goes to flash through storage.c, and an empty RAM slot
 * is filled from flash on load. The working project is also kept in flash by itself (autosave, when
 * the transport is stopped and nothing sounds) and comes back at power-on: SLOOP starts where you
 * left it.
 *
 * Formats: 6 ("FUN6", written, SLOOP 2.6): format 5 with the ten parameters of 2.6 (P_ITYPE .. P_LPOL, just
 * before P_E0: the INSERT, the ANALOG filter TYPE, ENV SYNC, LFO 2) in a byte each, and each step's nudge (6 bits)
 * and fill condition (2 bits) in one byte: format 5 was full (3840 bytes, one flash object), this is 3816.
 * Read and converted: 5 ("FUN5", SLOOP 2.4 .. 2.5: format 4 plus, per track, the nudge of each step (micro), NLOCK
 * parameter locks, the steps' fill conditions (2 bits each) and P_TFLT, one parameter more just before P_E0;
 * converted by id, the 2.6 parameters at their defaults, a lock on P_E0.. moved with it), 4 ("FUN4", SLOOP 2.0 .. 2.3: PROJ_NP_V4 parameters, today's G_COUNT, 10-byte
 * steps with levels and ratchets, the drum track's 16 lanes; no nudge, no lock), 3 ("FUN3", SLOOP 1.x: 8-byte
 * steps, the drum track's notes become its lanes, the swings x 0.8 for the MPC scale), 2 ("FUN2") and 1
 * ("FUN1"), which held PROJ_NP_V2 parameters per track, mapped by count as user presets are (the first
 * PROJ_NP_V2 - 8 are P_LEVEL.. in order, the last 8 P_E0..P_E7; the parameters added since take their
 * defaults). Their engine bytes are kept: formats 1 and 2 had engines 0..7 (ANALOG .. WHEEL), and the
 * engines added since were appended, no index moved; the drum track's byte (it has no engine) becomes 0.
 *
 * Built on the host too (tests/project_test.c, -DPROJ_HOST): the part above the #ifndef
 * PROJ_HOST needs core.h, params.c (TP), drums.c (the lanes), the engines and trk_def_engine (ui.c). */
#ifndef UI_SMALL                 /* (2.7) compiled for size: not the audio path (gfx.c UI_SMALL); the host tests: nothing */
#define UI_SMALL
#endif
#define PROJ_MAGIC 0x46554E36u                 /* "FUN6": format 5 + the 2.6 parameters, nudge and condition in a byte */
#define PROJ_MAGIC_V5 0x46554E35u              /* "FUN5": format 4 + per-step nudge, parameter locks, fill conditions (SLOOP 2.4) */
#define PROJ_MAGIC_V4 0x46554E34u              /* "FUN4": four tracks, P_COUNT parameters each, 10-byte steps; read only */
#define PROJ_MAGIC_V3 0x46554E33u              /* "FUN3": SLOOP 1.x; read only */
#define PROJ_MAGIC_V2 0x46554E32u              /* "FUN2": four tracks, PROJ_NP_V2 parameters; read only */
#define PROJ_MAGIC_V1 0x46554E31u              /* "FUN1": one instrument; loads into track 1 */
#define PROJ_NP_V5 61u                         /* P_COUNT of format 5 (P_E0 was 53) */
#define PROJ_NP_V4 58u                         /* P_COUNT of format 4 (P_E0 was 50) */
#define PROJ_NP_V3 57u                         /* P_COUNT of format 3 (P_E0 was 49) */
#define PROJ_NG_V3 27u                         /* G_COUNT of formats 1..3 */
#define PROJ_NP_V2 53u                         /* P_COUNT of formats 1 and 2 (P_E0 was 45) */
#define PROJ_NG_V2 27u                         /* G_COUNT of formats 1 and 2 */
#define PROJ_NG 32u                            /* the globals of formats 4 and 5 (G_COUNT until 2.4). SLOOP 2.5's
                                                * G_DRDLY rides in the byte after sel (0 in older projects: off),
                                                * so the format and its size do not change */
_Static_assert(G_DRDLY == PROJ_NG && G_TXSRC == PROJ_NG + 5u,
               "the globals a project holds, then G_DRDLY (then 2.6's GLO > MIDI: settings of the FM-1)");
_Static_assert(G_FXFADE == G_CLKOUT + 1u && G_COUNT == G_FXFADE + 1u, "G_FXFADE (2.7.2) is the last global, a setting of the FM-1");
#define PROJ_NC6 ((uint32_t)P_ITYPE)           /* format 6: the parameters kept in 16 bits, P_LEVEL .. P_VLEAD (as 5), */
#define PROJ_NX6 ((uint32_t)(P_E0 - P_ITYPE))  /* the 2.6 ones in a byte (0..127), then P_E0 .. P_E7 */
_Static_assert(PROJ_NC6 == PROJ_NP_V5 - 8u && PROJ_NX6 == 10u, "format 6: format 5's parameters, then ten bytes");
typedef struct {                               /* one track; the drum track ignores engine / preset */
    int16_t p[PROJ_NC6];                       /* P_LEVEL .. P_VLEAD (pt_get, pt_set) */
    int16_t e[8];                              /* P_E0 .. P_E7 */
    uint8_t x[PROJ_NX6];                       /* P_ITYPE .. P_LPOL (2.6) */
    uint8_t engine, preset;
    union {
        step_t step[NSTEP];
        dstep_t dstep[NSTEP];                  /* (the drum track: 16 lanes, the same size) */
    };
    uint8_t mf[NSTEP];                         /* each step's nudge (core.h MICRO_*, 6 bits) | its fill condition << 6 */
    plock_t lock[NLOCK];                       /* and its parameter locks (step LOCK_FREE = none) */
} proj_trk_t;
typedef struct {
    uint32_t magic, size;
    int16_t g[PROJ_NG];
    uint8_t sel, drdly, rsv[2];                /* the selected track; 2.5: G_DRDLY */
    proj_trk_t t[NTRK];
    uint32_t sum;
} project_t;
static int16_t pt_get(const proj_trk_t *t, uint32_t id)   /* p[id] of a stored track */
{
    return id < PROJ_NC6 ? t->p[id] : id < P_E0 ? (int16_t)t->x[id - PROJ_NC6] : t->e[(id - P_E0) & 7u];
}
UI_SMALL static void pt_set(proj_trk_t *t, uint32_t id, int32_t v)
{
    if (id < PROJ_NC6)
        t->p[id] = (int16_t)v;
    else if (id < P_E0)
        t->x[id - PROJ_NC6] = (uint8_t)clamp(v, 0, 255);
    else
        t->e[(id - P_E0) & 7u] = (int16_t)v;
}
static int32_t pt_micro(const proj_trk_t *t, uint32_t i) { int32_t m = t->mf[i] & 63; return m >= 32 ? m - 64 : m; }
static uint32_t pt_fill(const proj_trk_t *t, uint32_t i) { return (uint32_t)t->mf[i] >> 6; }
UI_SMALL static void pt_set_mf(proj_trk_t *t, uint32_t i, int32_t micro, uint32_t fill)
{
    t->mf[i] = (uint8_t)(((uint32_t)micro & 63u) | (fill & 3u) << 6);
}
typedef struct {                               /* a track of format 5 (SLOOP 2.4 .. 2.5), read only */
    int16_t p[PROJ_NP_V5];
    uint8_t engine, preset;
    union {
        step_t step[NSTEP];
        dstep_t dstep[NSTEP];
    };
    int8_t micro[NSTEP];                       /* each step's nudge (core.h) */
    plock_t lock[NLOCK];                       /* and its parameter locks (step LOCK_FREE = none) */
    uint8_t fill[NSTEP / 4];                   /* and its fill condition, 2 bits a step (FC_*) */
} proj_trk_v5_t;
typedef struct {                               /* format 5, read only */
    uint32_t magic, size;
    int16_t g[PROJ_NG];
    uint8_t sel, drdly, rsv[2];
    proj_trk_v5_t t[NTRK];
    uint32_t sum;
} project_v5_t;
typedef struct {                               /* a track of format 4 (SLOOP 2.0 .. 2.3), read only */
    int16_t p[PROJ_NP_V4];
    uint8_t engine, preset;
    union {
        step_t step[NSTEP];
        dstep_t dstep[NSTEP];
    };
} proj_trk_v4_t;
typedef struct {                               /* format 4, read only */
    uint32_t magic, size;
    int16_t g[PROJ_NG];
    uint8_t sel, rsv[3];
    proj_trk_v4_t t[NTRK];
    uint32_t sum;
} project_v4_t;
typedef struct { uint8_t note[4], n, time, flags, vel; } step8_t;   /* the steps of formats 1..3 */
typedef struct {                               /* a track of format 3, read only */
    int16_t p[PROJ_NP_V3];
    uint8_t engine, preset;
    step8_t step[NSTEP];
} proj_trk_v3_t;
typedef struct {                               /* format 3 (SLOOP 1.x), read only */
    uint32_t magic, size;
    int16_t g[PROJ_NG_V3];
    uint8_t sel, rsv[3];
    proj_trk_v3_t t[NTRK];
    uint32_t sum;
} project_v3_t;
typedef struct {                               /* a track of formats 1 and 2, read only */
    int16_t p[PROJ_NP_V2];
    uint8_t engine, preset;
    step8_t step[NSTEP];
} proj_trk_v2_t;
typedef struct {                               /* format 2 (until 0.9), read only */
    uint32_t magic, size;
    int16_t g[PROJ_NG_V2];
    uint8_t sel, rsv[3];
    proj_trk_v2_t t[NTRK];
    uint32_t sum;
} project_v2_t;
typedef struct {                               /* format 1 (until 0.5 beta), read only */
    uint32_t magic, size;
    int16_t g[PROJ_NG_V2];
    proj_trk_v2_t t;
    uint32_t sum;
} project_v1_t;
_Static_assert(sizeof(project_v2_t) == 2552u && sizeof(project_v1_t) == 688u && sizeof(project_v3_t) == 2584u &&
               sizeof(project_v4_t) == 3112u && sizeof(project_v5_t) == 3840u, "formats 1 / 2 / 3 / 4 / 5 as they were stored");
_Static_assert(sizeof(project_t) <= 3840u, "format 6 fits one flash object (storage.c ST_PAYLOAD_MAX)");
project_t proj_slot[4] __attribute__((section(".noinit")));

UI_SMALL static uint32_t proj_hash(const void *p, uint32_t n)   /* FNV-1a over n bytes */
{
    const uint8_t *b = (const uint8_t *)p;
    uint32_t i, s = 0x811C9DC5u;
    for (i = 0; i < n; i++)
        s = (s ^ b[i]) * 16777619u;
    return s;
}
UI_SMALL static uint32_t proj_sum(const project_t *p) { return proj_hash(p, sizeof *p - 4u); }
UI_SMALL static int proj_ok(const project_t *q) { return q->magic == PROJ_MAGIC && q->size == sizeof *q && q->sum == proj_sum(q); }

/* ---- old formats -> format 5 */
/* an old step into a synth step (no level, no ratchet) */
UI_SMALL static void step_from8(step_t *d, const step8_t *s)
{
    memcpy(d->note, s->note, 4);
    d->n = s->n;
    d->time = s->time;
    d->flags = s->flags;
    d->vel = s->vel;
    d->lvl = d->rat = 0;
}
/* an old drum step (GM notes) into the drum track's lanes; its velocity / accent -> their level */
UI_SMALL static void dstep_from8(dstep_t *d, const step8_t *s)
{
    uint32_t i, lvl = (s->flags & SF_ACCENT) || s->vel > 115u ? LV_HARD : !s->vel ? LV_NORM : vel_lvl(s->vel);
    memset(d, 0, sizeof *d);
    if (s->time != ST_NOTE)
        return;
    for (i = 0; i < s->n && i < 4u; i++)
        dstep_set(d, lane_of_note(s->note[i] & 127u), lvl, 0);
}
UI_SMALL static int16_t swing_from_v3(int32_t v) { return (int16_t)clamp((v * 4 + 2) / 5, 0, 100); }   /* /250 -> /200 */

/* the globals of formats 1..3 (G_* unchanged since; any added later: their defaults) */
UI_SMALL static void proj_g_from_old(int16_t *g, const int16_t *g2)
{
    uint32_t i;
    for (i = 0; i < PROJ_NG; i++)
        g[i] = i < PROJ_NG_V3 ? g2[i] : GP[i].def;
    g[G_SWING] = swing_from_v3(g[G_SWING]);
}

/* no nudge, no lock, no condition (formats 1..4); the 2.6 parameters at their defaults (formats 1..5) */
UI_SMALL static void proj_trk_plain(proj_trk_t *d)
{
    uint32_t k;
    memset(d->mf, 0, sizeof d->mf);
    for (k = PROJ_NC6; k < P_E0; k++)
        pt_set(d, k, TP[k].def);
    for (k = 0; k < NLOCK; k++) {
        d->lock[k].step = LOCK_FREE;
        d->lock[k].param = 0;
        d->lock[k].val = 0;
    }
}

/* a track of format 3 -> today's (by id up to P_SLDEPTH; P_E0.. moved) */
UI_SMALL static void proj_trk_from_v3(proj_trk_t *d, const proj_trk_v3_t *s, int drum)
{
    uint32_t k, nc = PROJ_NP_V3 - 8u;
    proj_trk_plain(d);
    for (k = 0; k < PROJ_NC6; k++)
        d->p[k] = k < nc ? s->p[k] : TP[k].def;
    for (k = 0; k < 8u; k++)
        d->e[k] = s->p[nc + k];
    d->p[P_SSWING] = swing_from_v3(d->p[P_SSWING]);
    d->p[P_ASWING] = swing_from_v3(d->p[P_ASWING]);
    d->engine = drum ? 0u : s->engine;
    d->preset = drum ? 0u : s->preset;
    for (k = 0; k < NSTEP; k++) {
        if (drum)
            dstep_from8(&d->dstep[k], &s->step[k]);
        else
            step_from8(&d->step[k], &s->step[k]);
    }
}

/* a track of formats 1 and 2 -> format 3 (mapped by count, see the top) */
UI_SMALL static void proj_trk_v2_to_v3(proj_trk_v3_t *d, const proj_trk_v2_t *s, int drum)
{
    uint32_t k, nc = PROJ_NP_V2 - 8u;
    for (k = 0; k < PROJ_NP_V3 - 8u; k++)
        d->p[k] = k < nc ? s->p[k] : TP[k].def;
    for (k = 0; k < 8u; k++)
        d->p[PROJ_NP_V3 - 8u + k] = s->p[nc + k];
    d->engine = drum ? 0u : s->engine;          /* (indices 0..7 as they were) */
    d->preset = drum ? 0u : s->preset;
    memcpy(d->step, s->step, sizeof d->step);
}

/* a format 4 project (n bytes in *v4) -> slot q as format 6: the same, no nudge, no lock, no condition, no FILTER */
UI_SMALL static int proj_from_v4(project_t *q, const project_v4_t *v4, int n)
{
    uint32_t i;
    if (n != (int)sizeof *v4 || v4->magic != PROJ_MAGIC_V4 || v4->size != sizeof *v4 ||
        v4->sum != proj_hash(v4, sizeof *v4 - 4u))
        return 0;
    memset(q, 0, sizeof *q);
    q->magic = PROJ_MAGIC;
    q->size = sizeof *q;
    memcpy(q->g, v4->g, sizeof q->g);
    q->sel = v4->sel;
    for (i = 0; i < NTRK; i++) {
        uint32_t k;
        proj_trk_plain(&q->t[i]);
        for (k = 0; k < PROJ_NC6; k++)                 /* by id up to P_CHORD, the parameters added since: */
            q->t[i].p[k] = k < PROJ_NP_V4 - 8u ? v4->t[i].p[k] : TP[k].def;   /* their defaults; P_E0.. moved */
        for (k = 0; k < 8u; k++)
            q->t[i].e[k] = v4->t[i].p[PROJ_NP_V4 - 8u + k];
        q->t[i].engine = v4->t[i].engine;
        q->t[i].preset = v4->t[i].preset;
        memcpy(q->t[i].step, v4->t[i].step, sizeof q->t[i].step);
    }
    q->sum = proj_sum(q);
    return 1;
}

/* a format 5 project (n bytes in *v5) -> slot q as format 6: by id, the 2.6 parameters at their defaults, each step's
 * nudge and condition into its byte, the locks as they were (a lock on P_E0.. follows its parameter's new id) */
UI_SMALL static int proj_from_v5(project_t *q, const project_v5_t *v5, int n)
{
    uint32_t i, k;
    if (n != (int)sizeof *v5 || v5->magic != PROJ_MAGIC_V5 || v5->size != sizeof *v5 ||
        v5->sum != proj_hash(v5, sizeof *v5 - 4u))
        return 0;
    memset(q, 0, sizeof *q);
    q->magic = PROJ_MAGIC;
    q->size = sizeof *q;
    memcpy(q->g, v5->g, sizeof q->g);
    q->sel = v5->sel;
    q->drdly = v5->drdly;
    for (i = 0; i < NTRK; i++) {
        const proj_trk_v5_t *s = &v5->t[i];
        proj_trk_t *d = &q->t[i];
        proj_trk_plain(d);
        for (k = 0; k < PROJ_NC6; k++)
            d->p[k] = s->p[k];
        for (k = 0; k < 8u; k++)
            d->e[k] = s->p[PROJ_NP_V5 - 8u + k];
        d->engine = s->engine;
        d->preset = s->preset;
        memcpy(d->step, s->step, sizeof d->step);
        for (k = 0; k < NSTEP; k++)
            pt_set_mf(d, k, clamp(s->micro[k], MICRO_MIN, MICRO_MAX), (uint32_t)s->fill[k / 4u] >> (2u * (k % 4u)));
        for (k = 0; k < NLOCK; k++) {
            d->lock[k] = s->lock[k];
            if (s->lock[k].step != LOCK_FREE && s->lock[k].param >= PROJ_NP_V5 - 8u)   /* P_E0.. of format 5 */
                d->lock[k].param = (uint8_t)(s->lock[k].param - (PROJ_NP_V5 - 8u) + P_E0);
        }
    }
    q->sum = proj_sum(q);
    return 1;
}

/* a format 3 project -> slot q as format 6 */
UI_SMALL static void proj_from_v3_ok(project_t *q, const project_v3_t *v3)
{
    uint32_t i;
    memset(q, 0, sizeof *q);
    q->magic = PROJ_MAGIC;
    q->size = sizeof *q;
    proj_g_from_old(q->g, v3->g);
    q->sel = v3->sel;
    for (i = 0; i < NTRK; i++)
        proj_trk_from_v3(&q->t[i], &v3->t[i], i == TRK_DRUM);
    q->sum = proj_sum(q);
}
UI_SMALL static int proj_from_v3(project_t *q, const project_v3_t *v3, int n)
{
    if (n != (int)sizeof *v3 || v3->magic != PROJ_MAGIC_V3 || v3->size != sizeof *v3 ||
        v3->sum != proj_hash(v3, sizeof *v3 - 4u))
        return 0;
    proj_from_v3_ok(q, v3);
    return 1;
}

static project_v3_t proj_v3_tmp;               /* (formats 1, 2: through format 3) */
/* a format 2 project (n bytes in *v2) -> slot q as format 5 */
UI_SMALL static int proj_from_v2(project_t *q, const project_v2_t *v2, int n)
{
    project_v3_t *v3 = &proj_v3_tmp;
    uint32_t i;
    if (n != (int)sizeof *v2 || v2->magic != PROJ_MAGIC_V2 || v2->size != sizeof *v2 ||
        v2->sum != proj_hash(v2, sizeof *v2 - 4u))
        return 0;
    memset(v3, 0, sizeof *v3);
    memcpy(v3->g, v2->g, sizeof v3->g);
    v3->sel = v2->sel;
    for (i = 0; i < NTRK; i++)
        proj_trk_v2_to_v3(&v3->t[i], &v2->t[i], i == TRK_DRUM);
    proj_from_v3_ok(q, v3);
    return 1;
}

/* a format 1 project (n bytes in *v1) -> slot q as format 5: the instrument becomes track 1,
 * tracks 2..4 start empty (their sounds as at power-on) */
UI_SMALL static int proj_from_v1(project_t *q, const project_v1_t *v1, int n)
{
    project_v3_t *v3 = &proj_v3_tmp;
    uint32_t i;
    if (n != (int)sizeof *v1 || v1->magic != PROJ_MAGIC_V1 || v1->size != sizeof *v1 ||
        v1->sum != proj_hash(v1, sizeof *v1 - 4u))
        return 0;
    memset(v3, 0, sizeof *v3);
    memcpy(v3->g, v1->g, sizeof v3->g);
    proj_trk_v2_to_v3(&v3->t[0], &v1->t, 0);
    proj_from_v3_ok(q, v3);
    for (i = 1; i < NTRK; i++) {               /* the other tracks: their defaults, no steps */
        uint32_t k;
        for (k = 0; k < P_COUNT; k++)
            pt_set(&q->t[i], k, k >= P_E0 ? ENGINES[trk_def_engine(i)]->edit[k - P_E0].def : TP[k].def);
        q->t[i].engine = (uint8_t)trk_def_engine(i);
        q->t[i].preset = 0xFF;                 /* 0xFF: its default preset (project_load) */
        memset(q->t[i].step, 0, sizeof q->t[i].step);
        if (i != TRK_DRUM)
            for (k = 0; k < NSTEP; k++)
                q->t[i].step[k].time = ST_REST;
        proj_trk_plain(&q->t[i]);
    }
    q->sum = proj_sum(q);
    return 1;
}

/* n bytes of a stored project (any format) -> slot q as format 5; 0 = not a project */
UI_SMALL static int proj_import(project_t *q, const void *b, int n)
{
    if (n == (int)sizeof *q && proj_ok((const project_t *)b)) {
        memcpy(q, b, sizeof *q);
        return 1;
    }
    return proj_from_v5(q, (const project_v5_t *)b, n) || proj_from_v4(q, (const project_v4_t *)b, n) ||
           proj_from_v3(q, (const project_v3_t *)b, n) ||
           proj_from_v2(q, (const project_v2_t *)b, n) || proj_from_v1(q, (const project_v1_t *)b, n);
}

/* ---- the working project <-> a project_t */
/* 2.6: GLO > TEXTURE in a project (a song section has its own): in the slots of two globals a project no longer
 * applies (G_DRCH: a setting of the FM-1 now; G_INFO: the CPU readout) and the spare bytes. rsv[0]: 0x80 (there) | SRC
 * | WHEN << 4 | DUCK << 5, rsv[1]: RATE, g[G_DRCH]: LEVEL | (TONE + 64) << 7, g[G_INFO]: MOVE. Without the 0x80 (a
 * project before it, converted): the defaults, OFF */
UI_SMALL static void proj_tx_put(project_t *p)
{
    p->rsv[0] = (uint8_t)(0x80u | ((uint32_t)song.g[G_TXSRC] & 15u) | ((uint32_t)song.g[G_TXWHEN] & 1u) << 4 |
                          ((uint32_t)song.g[G_TXDUCK] & 1u) << 5 | 0x40u);   /* (0x40: saved by 2.7 or later) */
    p->rsv[1] = (uint8_t)song.g[G_TXRATE];
    p->g[G_DRCH] = (int16_t)((song.g[G_TXLVL] & 127) | ((song.g[G_TXTONE] + 64) & 127) << 7);
    p->g[G_INFO] = song.g[G_TXMOVE];
}
static void proj_tx_get(const project_t *p)
{
    static const uint8_t ID[7] = {G_TXSRC, G_TXLVL, G_TXTONE, G_TXMOVE, G_TXRATE, G_TXWHEN, G_TXDUCK};
    int32_t v[7];
    uint32_t i;
    if (!(p->rsv[0] & 0x80u)) {
        for (i = 0; i < 7u; i++)
            v[i] = GP[ID[i]].def;
    } else {
        v[0] = p->rsv[0] & 15u, v[5] = (p->rsv[0] >> 4) & 1u, v[6] = (p->rsv[0] >> 5) & 1u, v[4] = p->rsv[1];
        v[1] = p->g[G_DRCH] & 127, v[2] = ((p->g[G_DRCH] >> 7) & 127) - 64, v[3] = p->g[G_INFO];
    }
    for (i = 0; i < 7u; i++)
        song.g[ID[i]] = (int16_t)clamp(v[i], GP[ID[i]].min, GP[ID[i]].max);
}

/* (2.7) the DRUMS screen's SOUND page in a project: each sound's TUNE (4 bits) and DECAY (3 bits), two's complement
 * (0: as the kit has it), 16 x 7 bits in the drum track's engine values E1..E7 (the drum track has no engine: they
 * were free), and a check of them in g[G_SAVE] (never loaded: SAVE is a GO button). An older SLOOP keeps neither
 * (it limits E1..E7 to an engine's ranges and saves G_SAVE as 0): its project opens with every sound as the kit has it */
#define DRUM_TW_MARK 0x5400
UI_SMALL static uint32_t drum_tw_sum(const int16_t *e)
{
    uint32_t i, s = 0x5Au;
    for (i = 1; i < 8u; i++)
        s += ((uint32_t)(uint16_t)e[i] & 0xFFu) * (i * 2u + 1u) + ((uint32_t)(uint16_t)e[i] >> 8) * (i * 2u + 2u);
    return s & 0xFFu;
}
UI_SMALL static void drum_tw_put(project_t *p)
{
    uint16_t w[7] = {0};
    uint32_t l, b;
    for (l = 0; l < DRUM_LANES; l++) {
        uint32_t v = ((uint32_t)drum_tune[l] & 15u) | ((uint32_t)drum_dec[l] & 7u) << 4;
        for (b = 0; b < 7u; b++)
            if ((v >> b) & 1u)
                w[(l * 7u + b) / 16u] |= (uint16_t)(1u << ((l * 7u + b) % 16u));
    }
    for (l = 0; l < 7u; l++)
        p->t[TRK_DRUM].e[l + 1u] = (int16_t)w[l];
    p->g[G_SAVE] = (int16_t)(DRUM_TW_MARK | drum_tw_sum(p->t[TRK_DRUM].e));
}
static void drum_tw_get(const project_t *p)
{
    const int16_t *e = p->t[TRK_DRUM].e;
    uint32_t l, b, ok = (uint16_t)p->g[G_SAVE] == (DRUM_TW_MARK | drum_tw_sum(e));
    for (l = 0; l < DRUM_LANES; l++) {
        uint32_t v = 0;
        for (b = 0; ok && b < 7u; b++)
            if (((uint16_t)e[1u + (l * 7u + b) / 16u] >> ((l * 7u + b) % 16u)) & 1u)
                v |= 1u << b;
        drum_tune[l] = (int8_t)((int32_t)((v & 15u) ^ 8u) - 8);
        drum_dec[l] = (int8_t)((int32_t)(((v >> 4) & 7u) ^ 4u) - 4);
    }
}

#if BOARD_SMK37 && FELUCCA_FLASH && SMK_UAC_IN_PROBE && !SMK_UAC_PROBE
static void vocset_cap(const project_t *p);             /* the vocoder's settings with a project slot (below) */
static void vocset_load(const project_t *p);
static void vocset_drop(uint32_t slot);
static void vocset_save(void);
#define VOCSET_CAP(p) vocset_cap(p)
#define VOCSET_LOAD(p) vocset_load(p)
#define VOCSET_DROP(s) vocset_drop(s)
#define VOCSET_SAVE() vocset_save()
#else
#define VOCSET_CAP(p) ((void)0)
#define VOCSET_LOAD(p) ((void)0)
#define VOCSET_DROP(s) ((void)0)
#define VOCSET_SAVE() ((void)0)
#endif
#if SMK_VOC_LEAN
static uint8_t proj_gone;                               /* proj_apply: an engine the vocoder build leaves out (ANALOG) */
#endif
UI_SMALL static void proj_capture(project_t *p)        /* what is playing now, as a project */
{
    uint32_t i;
    memset(p, 0, sizeof *p);
    p->magic = PROJ_MAGIC;
    p->size = sizeof *p;
    for (i = 0; i < PROJ_NG; i++)
        p->g[i] = song.g[i];
    p->sel = song.sel;
    p->drdly = (uint8_t)song.g[G_DRDLY];
    proj_tx_put(p);
    for (i = 0; i < NTRK; i++) {
        uint32_t k;
        for (k = 0; k < P_COUNT; k++)
            pt_set(&p->t[i], k, trk[i].p[k]);
        p->t[i].engine = trk[i].eng_req;
        p->t[i].preset = trk[i].preset;
        memcpy(p->t[i].step, trk[i].step, sizeof trk[i].step);
        for (k = 0; k < NSTEP; k++)
            pt_set_mf(&p->t[i], k, trk[i].micro[k], (uint32_t)trk[i].fill[k / 4u] >> (2u * (k % 4u)));
        memcpy(p->t[i].lock, trk[i].lock, sizeof trk[i].lock);
    }
    drum_tw_put(p);                                     /* (2.7) the drum sounds' TUNE and DECAY */
    p->sum = proj_sum(p);
    VOCSET_CAP(p);                                      /* (a slot's: its vocoder settings) */
}

/* a project's tracks (and its globals, all: a load; or only the drum level / reverb / delay: a song
 * section) into the working one, every value back inside its range. The audio ISR must not run
 * meanwhile (the song sections: called from it; a load: IRQ off) */
static void proj_apply(const project_t *p, int all)
{
    uint32_t i, k;
    for (i = 0; i < PROJ_NG; i++)
        if (all ? i != G_SLOT && i != G_LOAD && i != G_SAVE && i != G_SYNC && i != G_MIDI && i != G_ROUTE && i != G_DRCH &&
                      i != G_INFO
                : i == G_DRLVL || i == G_DRREV)                 /* (2.6: the drum channel a setting of the FM-1, GLO > MIDI;
                                                                 * its slot and G_INFO's hold the TEXTURE) */
            song.g[i] = (int16_t)clamp(p->g[i], GP[i].min, GP[i].max);
    song.g[G_DRDLY] = (int16_t)clamp(p->drdly, GP[G_DRDLY].min, GP[G_DRDLY].max);   /* (a load and a section, as REV) */
    proj_tx_get(p);                                     /* GLO > TEXTURE (2.6): a load and a section */
    drum_tw_get(p);                                     /* (2.7) the drum sounds' TUNE and DECAY: a load and a section */
    for (k = 0; k < NTRK; k++) {
        track_t *t = &trk[k];
        const proj_trk_t *s = &p->t[k];
#if SMK_VOC_LEAN
        uint32_t e = k < NPART ? eng_live(s->engine) : 0u;
        proj_gone |= k < NPART && e != s->engine % NENGINES;   /* (an engine the vocoder build leaves out) */
#else
        uint32_t e = k < NPART ? s->engine % NENGINES : 0u;
#endif
        t->eng_req = (uint8_t)e;
        t->user = 0;                                    /* (no user preset slot is saved) */
        t->lk_n = 0;                                    /* (the locks in force: the values come from the project) */
        for (i = 0; i < P_COUNT; i++) {                 /* every value back inside its range */
            const param_desc_t *d = k == TRK_DRUM && i == P_E0 ? &DRUM_KIT_DESC :   /* the drum kit */
                                    i >= P_E0 && i <= P_E7 ? &ENGINES[e]->edit[i - P_E0] : &TP[i];
            t->p[i] = (int16_t)clamp(pt_get(s, i), d->min, d->max);
        }
        if (!(p->rsv[0] & 0x40u) && !t->p[P_AMODE])
            t->p[P_AHOLD] = 0;                          /* (2.7) saved before 2.7: HOLD with the arp OFF did nothing then; it
                                                         * is KBD HOLD now, so it starts OFF (no note held by surprise) */
        t->preset = (uint8_t)(ENGINES[e]->npresets ? (s->preset == 0xFFu ? 0u : s->preset) % ENGINES[e]->npresets : 0u);
        memcpy(t->step, s->step, sizeof t->step);
        memset(t->fill, 0, sizeof t->fill);
        for (i = 0; i < NSTEP; i++) {                   /* the nudges and conditions (3 means normal: 0) */
            uint32_t c = pt_fill(s, i);
            t->micro[i] = (int8_t)clamp(pt_micro(s, i), MICRO_MIN, MICRO_MAX);
            if (c != 3u)
                t->fill[i / 4u] |= (uint8_t)(c << (2u * (i % 4u)));
        }
        for (i = 0; i < NLOCK; i++) {
            const plock_t *l = &s->lock[i];
            uint32_t id = l->param;
            if (l->step < NSTEP && id < P_COUNT && p_lockable(id)) {
                const param_desc_t *d = k == TRK_DRUM && id == P_E0 ? &DRUM_KIT_DESC :
                                        id >= P_E0 && id <= P_E7 ? &ENGINES[e]->edit[id - P_E0] : &TP[id];
                t->lock[i].step = l->step;
                t->lock[i].param = (uint8_t)id;
                t->lock[i].val = (int16_t)clamp(l->val, d->min, d->max);
            } else {
                t->lock[i].step = LOCK_FREE;            /* no such step or parameter: the slot is free */
                t->lock[i].param = 0;
                t->lock[i].val = 0;
            }
        }
        if (k != TRK_DRUM)
            for (i = 0; i < NSTEP; i++) {
                step_t *st = &t->step[i];
                uint32_t j;
                if (st->n > 4u)
                    st->n = 4;
                if (st->time > ST_REST)
                    st->time = ST_REST;
                st->vel &= 127u;                    /* (after 2.8.3: past 127 from a file, up to twice as loud) */
                for (j = 0; j < 4u; j++)
                    st->note[j] &= 127u;
            }
        fm6_track_loaded(t);                            /* FM6: the project keeps PTCH, not the patch: its slot's */
    }
}

#ifndef PROJ_HOST
#if FELUCCA_ARRANGER
#include "arranger_scene.c"
#endif
static uint8_t sec_dirty, song_dirty;           /* live sections / the song: in RAM, not yet in flash */
#if FELUCCA_FLASH
/* slot from flash into RAM (format 5, or an old one converted) */
static union {
    project_t v6;
    project_v5_t v5;
    project_v4_t v4;
    project_v3_t v3;
    project_v2_t v2;
    project_v1_t v1;
} proj_tmp;
UI_SMALL static void *up_stage(void) { return &proj_tmp; }   /* upreset.c: a user preset bank staged for a write (sloop-lab) */
UI_SMALL static void proj_fetch(uint32_t slot)
{
    project_t *q = &proj_slot[slot & 3u];
    int n = st_load(OBJ_PROJECT0 + (slot & 3u), &proj_tmp, sizeof proj_tmp);
    if (!proj_import(q, &proj_tmp, n))
        q->magic = 0;
}
#include "fm6_bank.c"                           /* the FM6 patch bank (eng_fm6.c PTCH B1..B27): staged in proj_tmp */
#endif

static const char *const SEC_NAME[4] = {"A", "B", "C", "D"};   /* (2.7: the slots named as the song's sections) */
UI_SMALL static void project_save(uint32_t slot)
{
#if SMK_MESH_BUILD
    (void)slot;
    return;                                        /* (Mesh: never SLOOP's projects) */
#endif
    project_t *p = &proj_slot[slot & 3u];
#if FELUCCA_ARRANGER
    if (song.playing || transport_req) { ui_message("STOP BEFORE SAVE"); return; }
#endif
    proj_capture(p);
#if FELUCCA_FLASH
    if (flash_ok) {
        if (st_save(OBJ_PROJECT0 + (slot & 3u), p, sizeof *p))
            ui_message("SAVE ERROR");
        else
            ui_say("SAVED SECTION ", SEC_NAME[slot & 3u]);
        VOCSET_SAVE();
        return;
    }
#endif
    ui_message("SAVED (RAM)");
}

/* SAVE > PROJECT > ERASE (SLOOP 2.6, after a YouTube comment): the slot (section A..D) empty again. In flash as the
 * editor's restore leaves an empty slot (project_restore): an object of no bytes, which proj_fetch (older SLOOP too)
 * reads as no project. The song's steps that played that section are taken out (the default song if none is left),
 * so song mode still plays. Stopped only: a flash erase stops the audio ~50 ms */
UI_SMALL static void project_erase(uint32_t slot)
{
    slot &= 3u;
#if FELUCCA_ARRANGER
    if (song.playing || transport_req) { ui_message("STOP BEFORE ERASE"); return; }
#endif
    if (!proj_ok(&proj_slot[slot])) {
        ui_say("EMPTY SECTION ", SEC_NAME[slot]);
        return;
    }
#if FELUCCA_FLASH
    if (flash_ok && st_save(OBJ_PROJECT0 + slot, &proj_slot[slot], 0)) {
        ui_message("ERASE ERROR");
        return;
    }
#endif
    fm1_irq_off();
    memset(&proj_slot[slot], 0, sizeof proj_slot[slot]);
    sec_dirty &= (uint8_t)~(1u << slot);
    VOCSET_DROP(slot);
    if (live_sec == (int8_t)slot)
        live_sec = -1;
#if FELUCCA_ARRANGER
    if (arr_drop_scene(&arrangement, slot))
        song_dirty = 1;                                     /* (saved with the settings, when quiet) */
#endif
    fm1_irq_on();
    ui_say("ERASED SECTION ", SEC_NAME[slot]);
}

/* (2.8.4) a part whose sound is on an engine this firmware does not have (a project Clipper wrote: HYBRID,
 * FMX, VECTOR...; left in the flash when SLOOP is installed after Clipper): proj_apply wrapped the engine number round
 * onto another engine with the other one's values (Clipper's HYBRID played as 808 BOOM without its TRN -24: two
 * octaves high, until another sound was chosen). The part's default sound instead; its pattern and mix stay */
UI_SMALL static void proj_foreign_parts(const project_t *p)
{
    uint32_t k;
    for (k = 0; k < NPART; k++)
        if (p->t[k].preset != 0xFFu && p->t[k].engine >= NENGINES) {
            set_engine_of(&trk[k], TRK_DEF[k][0]);
            apply_preset_to(&trk[k], TRK_DEF[k][1]);
        }
}

/* a project into the working one: the transport stops, everything sounding is released */
UI_SMALL static void project_apply(const project_t *p)
{
    uint32_t k;
    transport_req = 2;
    panic_req = (1u << NTRK) - 1u;
    drum_mute = 0;                                      /* (the live mutes: a performance's, not the project's) */
    for (k = 0; k < NTRK; k++)
        ex_off[k] = 0;                                  /* (2.7.1) MIDI EXPRESSION: full again, as after CC 121 */
    fm1_irq_off();                                      /* the audio ISR must not see half a project */
    proj_apply(p, 1);
    song.sel = (uint8_t)(p->sel < NTRK ? p->sel : 0u);
    fm1_irq_on();
    for (k = 0; k < NPART; k++)                         /* a format 1 project: the default sounds of tracks 2, 3 */
        if (p->t[k].preset == 0xFFu) {
            apply_preset_to(&trk[k], TRK_DEF[k][1]);
            steps_clear(&trk[k]);
        }
    proj_foreign_parts(p);
    sync_reload = 1;
    ui.force = 1;
    VOCSET_LOAD(p);                                     /* (a slot's, if it has them: its vocoder settings) */
#if SMK_VOC_LEAN
    if (proj_gone)
        ui_say("NOT IN THIS BUILD", ": ANALOG");
    proj_gone = 0;
#endif
}

UI_SMALL static void project_load(uint32_t slot)
{
    project_t *p = &proj_slot[slot & 3u];
#if FELUCCA_ARRANGER
    if (song.playing || transport_req) { ui_message("STOP BEFORE LOAD"); return; }
#endif
#if FELUCCA_FLASH
    if (flash_ok && !proj_ok(p))
        proj_fetch(slot);
#endif
    if (!proj_ok(p)) {
        ui_say("EMPTY SECTION ", SEC_NAME[slot & 3u]);
        return;
    }
    project_apply(p);
    ui_say("LOADED SECTION ", SEC_NAME[slot & 3u]);
}

/* ---- the working project, kept in flash by itself: saved when it changed, the transport is stopped,
 * nothing sounds and the panel was not touched for AUTOSAVE_IDLE (a flash erase stops the audio for
 * ~50 ms: never while something plays); loaded at power-on (autosave_resume) */
#define AUTOSAVE_IDLE 2500u                    /* ms without input */
#define AUTOSAVE_GAP 20000u                    /* ms between two saves at least */
static project_t autosave_buf __attribute__((section(".pool")));
static uint32_t autosave_hash, autosave_ms, autosave_checked;

UI_SMALL static int audio_quiet(void)
{
    uint32_t p, i;
    for (p = 0; p < NPART; p++)
        for (i = 0; i < NVOICE; i++)
            if (trk[p].v[i].active)
                return 0;
    for (i = 0; i < NDRUM; i++)
        if (drums.v[i].active)
            return 0;
    return 1;
}

#if SMK_MESH_BUILD
static void mesh_store_tick(void);
#endif
UI_SMALL static void autosave_tick(void)                /* main loop */
{
#if SMK_MESH_BUILD
    mesh_store_tick();                                  /* (Mesh: its own working project, mesh_store.c) */
    return;
#endif
#if FELUCCA_FLASH
    uint32_t h, now = fm1_ms;
    if (!flash_ok || song.playing || transport_req || rec_wait || ft_on || ui.menu ||
        now - ui_input_ms < AUTOSAVE_IDLE || now - autosave_ms < AUTOSAVE_GAP || now - autosave_checked < 1000u)
        return;
    autosave_checked = now;
    proj_capture(&autosave_buf);
    h = autosave_buf.sum;
#if BOARD_SMK37 && FELUCCA_FLASH && SMK_UAC_IN_PROBE && !SMK_UAC_PROBE
    if (audio_quiet())
        VOCSET_SAVE();                                  /* the vocoder's settings, if changed: kept as the project is */
#endif
    if (h == autosave_hash || !audio_quiet())
        return;
    if (st_save(OBJ_AUTOSAVE, &autosave_buf, sizeof autosave_buf) == 0)
        autosave_hash = h;
    autosave_ms = fm1_ms;
#endif
}

static uint8_t drch_seed;                           /* a settings object as 2.5 wrote it: the drum channel was the
                                                     * project's then (autosave_resume takes it from a 2.5 autosave) */
UI_SMALL static void autosave_resume(void)              /* power-on: the project as it was left (felucca_init) */
{
#if FELUCCA_FLASH
    project_t *q = &autosave_buf;
    int n;
    if (!flash_ok)
        return;
    n = st_load(OBJ_AUTOSAVE, &proj_tmp, sizeof proj_tmp);
    if (!proj_import(q, &proj_tmp, n))
        return;
    autosave_hash = q->sum;
    if (drch_seed && !(q->rsv[0] & 0x80u) && q->g[G_DRCH] >= 0 && q->g[G_DRCH] <= 16 && q->g[G_DRCH] != midi_set[3]) {
        midi_set[3] = (uint8_t)q->g[G_DRCH];          /* (2.6) updated from 2.5: GLO > DRUMS > CH as it was there (a
                                                     * project's then, a setting of the FM-1 now), kept in the settings */
        settings_later = 1;
    }
    drch_seed = 0;
    proj_apply(q, 1);
    song.sel = (uint8_t)(q->sel < NTRK ? q->sel : 0u);
    proj_foreign_parts(q);                         /* (2.8.4) Clipper's working project: its own sounds, default */
    for (n = 0; n < NPART; n++)
        trk[n].engine = trk[n].eng_req;        /* (nothing sounds yet: no fade) */
#endif
}

/* settings + learned panel table: one flash object. The flash copy wins at
 * boot (the .noinit copies are garbage after a power-off). */
typedef struct {
    uint32_t magic, palette, lowcut, zoom;
    panel_t panel;
#if FELUCCA_ARRANGER
    arr_config_t arrangement;
#endif
    uint32_t lights;                               /* SLOOP 2.3: the backlight (panel.c lights_word); appended,
                                                    * so 2.2 still reads its part (st_load cuts at its size) */
} persist_t;
_Static_assert(sizeof(side_rec_t) == 80u && sizeof(side_rec_t) <= ST_SIDE_MAX, "the side record: theme, favourites");
static side_rec_t side_out;
#define PERSIST_SIZE_V22 __builtin_offsetof(persist_t, lights)   /* the settings as 2.2 wrote them (no lights) */
_Static_assert(sizeof(persist_t) == PERSIST_SIZE_V22 + 4u, "lights: the last word, no padding before it");
#if FELUCCA_ARRANGER
_Static_assert(__builtin_offsetof(persist_t, arrangement) == 48u && sizeof(arr_config_t) == 36u,
               "the web editor's Song page edits bytes 48..83 of the settings (web/editor.html ARR)");
#endif
#if FELUCCA_ARRANGER
#define PERSIST_MAGIC 0x50455233u                  /* "PER3": includes the song order */
#else
#define PERSIST_MAGIC 0x50455232u
#endif
#if FELUCCA_FLASH
static persist_t persist_saved;
static void dsu_boot(void);
#endif

#if BOARD_SMK37 && FELUCCA_FLASH
/* SMK-37: the wheels' calibration (HARDWARE CALIBRATION, smk_wheel.h) in an object of its own (storage.c OBJ_WCAL), so
 * the settings object stays as SLOOP's; none, older data or out of range: the wheels calibrate themselves */
static smk_wcal_t wcal_saved;
static void wcal_boot(void)
{
    smk_wcal_t c;
    if (st_load(OBJ_WCAL, &c, sizeof c) == (int)sizeof c && c.magic == SMK_WCAL_MAGIC)
        wcal = c;                                  /* (each wheel's part checked where it is used) */
    wcal_saved = wcal;
}
static void wcal_save(void)
{
#if SMK_MESH_BUILD
    return;                                        /* (Mesh: in its own settings, mesh_store.c) */
#endif
    if (memcmp(&wcal, &wcal_saved, sizeof wcal) && st_save(OBJ_WCAL, &wcal, sizeof wcal) == 0)
        wcal_saved = wcal;
}
/* SMK-37: DAW mode (MODE, CHANNEL, LOCAL, CC MAP, KNOBS, the USER map: smk_daw.h daw_store_t) in an object of its own
 * (storage.c OBJ_DAW); none or older data: SYNTH, channel 1, LOCAL OFF, the DEFAULT map, ABSOLUTE */
static daw_store_t daw_saved __attribute__((section(".pool")));
static void daw_boot(void)
{
    int n = st_load(OBJ_DAW, &daw_saved, sizeof daw_saved);
    if (n > 0)
        daw_store_take((const uint8_t *)&daw_saved, (uint32_t)n);
    daw_store_fill(&daw_saved);
}
static void daw_save(void)
{
    daw_store_t d;
    daw_store_fill(&d);
    if (memcmp(&d, &daw_saved, sizeof d) && st_save(OBJ_DAW, &d, sizeof d) == 0)
        daw_saved = d;
}
/* SMK-37: the HOME menu's own settings (KEY VELOCITY, TRS MIDI OUT, BEND UP / DOWN, LIMITER, KNOB LAYOUT) in an object
 * of their own (storage.c OBJ_SMKSET), so SLOOP's settings word and MIDI part stay SLOOP's. Earlier SMK-37 builds kept
 * them in spare bits of those (the settings word's bits 28..31, the MIDI part's last three bytes): with no object yet,
 * they are read from there once (smkset_boot) and written here from the next save on */
#define SMKSET_MAGIC 0x54534B53u                   /* "SKST" */
typedef struct {
    uint32_t magic;
    uint8_t vel, trs, bup, bdn, lim, klay, ulay, sfx;   /* bup / bdn: smk_wheel.h bend_*_byte; ulay: USB LAYOUT, sfx:
                                                     * STEM FX (0 in the records before them: STEREO, SLICER) */
    uint8_t srate, sfilt, xfl, lin;                 /* STEM RATE, STEM FILTER (usb.c), PUNCH > XFADE, CURVE
                                                     * (smk_tpunch.h). A record of 12 bytes (before them) reads as 0:
                                                     * 48 KHZ, FULL, 2.9 MS, EQUAL; an older build reads the first 12
                                                     * bytes of this one (st_load: up to its size) */
    uint8_t sqcarry, sqlb, sqgrid, spare;           /* the stem page's FLIP RETURN, LOOP BACK length, RAMP grid
                                                     * (smk_seqfx.h; a 12- or 16-byte record: their defaults, SLIP,
                                                     * 1 bar, 1/4) */
    uint8_t saver, pmask, pflags, rsv;              /* (2026-11-20; a 20-byte record: their defaults) LIGHTS >
                                                     * SCREENSAVER (cats_idle ^ CATS_IDLE_DEF: 0 = 5 min); the punch's
                                                     * stems switched off (^ 15: 0 = all on); bit 0 REPEAT TRIPLETS OFF,
                                                     * bits 1..3 FREEZE DELAY ^ 2 (0 = 1/4) */
    uint8_t br[4][9];                               /* BEAT REPEAT, each track's settings (smk_seqfx.h; 0 = defaults) */
} smkset_t;
#define SMKSET_V1 12u
#define SMKSET_V2 16u
#define SMKSET_V3 20u
_Static_assert(sizeof(smkset_t) == 60u, "smkset: 12 bytes, the stems' 4, the stem page's 4, 4, BEAT REPEAT's 36");
static smkset_t smkset_saved;
static uint8_t smkset_old_ml[3], smkset_old_have;  /* the MIDI part's last three bytes as read (midi_part_read) */
static void smkset_fill(smkset_t *s)
{
    memset(s, 0, sizeof *s);
    s->magic = SMKSET_MAGIC;
    s->vel = (uint8_t)(vel_mode % VEL_N);
    s->trs = (uint8_t)(trs_out != 0u);
    s->bup = (uint8_t)bend_up_byte(bend_up);
    s->bdn = (uint8_t)bend_dn_byte(bend_dn, bend_up);
    s->lim = (uint8_t)(lim_classic != 0u);
    s->klay = (uint8_t)(knob_layout != 0u);
    s->ulay = (uint8_t)(usb_layout % UL_N);
    s->sfx = (uint8_t)(stem_fx % SFX_N);
    s->srate = (uint8_t)(stem_rate & 3u);          /* (bit 1: 16 bit; an older build reads bit 0 only) */
    s->sfilt = (uint8_t)(stem_light != 0u);
    s->xfl = (uint8_t)(tp_xfl % TPX_N);
    s->lin = (uint8_t)(tp_lin != 0u);
    s->sqcarry = (uint8_t)(sq_carry != 0u);
    s->sqlb = (uint8_t)(sq_lb % SQ_LB_N);
    s->sqgrid = (uint8_t)(sq_grid % SQ_GRID_N);
    s->saver = (uint8_t)((cats_idle % CATS_IDLE_N) ^ CATS_IDLE_DEF);
    s->pmask = (uint8_t)((tp_sel & 15u) ^ 15u);
    s->pflags = (uint8_t)(!br_trip | (stem_lv % STLV_N) << 1);   /* (bits 1..2: STEM LEVEL; FREEZE DELAY's until
                                                     * 2026-11-21) */
    s->rsv = br_var;
    {
        uint32_t k, i;
        for (k = 0; k < NTRK; k++)
            for (i = 0; i < BR_NS; i++)
                s->br[k][i] = (uint8_t)(br_s[k][i] ^ BR_DEF[i]);
    }
#if SMK_UAC_IN_PROBE && !SMK_UAC_PROBE
    s->spare = (uint8_t)(voc_gdel % 11u | (voc_saws % VCS_N) << 4);   /* GATE DELAY, CARRIER's saws (the vocoder
                                                     * build; 0 in the others) */
#endif
}
/* a record of n bytes (as read from flash, or the editor's restore, backup object 12): 1 taken (the settings set from
 * it), 0 not one (nothing changes) */
static int smkset_take(const uint8_t *b, uint32_t n)
{
    smkset_t s;
    memset(&s, 0, sizeof s);
    if (n != sizeof s && n != SMKSET_V3 && n != SMKSET_V2 && n != SMKSET_V1)
        return 0;
    memcpy(&s, b, n);
    if (s.magic != SMKSET_MAGIC)
        return 0;
    {
        vel_mode = (uint8_t)(s.vel < VEL_N ? s.vel : VEL_DYNAMIC);
        trs_out = (uint8_t)(s.trs != 0u);
        bend_up = (uint8_t)bend_up_of_byte(s.bup);
        bend_dn = (uint8_t)bend_dn_of_byte(s.bdn, bend_up);
        lim_classic = (uint8_t)(s.lim & 1u);
        knob_layout = (uint8_t)(s.klay & 1u);
        usb_layout = (uint8_t)(s.ulay < UL_N ? s.ulay : UL_STEREO);   /* (main.c: before usb_start; Mesh: its own four, item
                                                     * 11 - until 2026-12-07 a pre-item-11 check kept only WET/DRY/SYN,
                                                     * the others came back as STEREO at boot) */
        stem_fx = (uint8_t)(s.sfx < SFX_N ? s.sfx : SFX_SLICER);
        stem_rate = (uint8_t)(s.srate & 3u);
        stem_light = (uint8_t)(s.sfilt & 1u);
        tp_xfl = (uint8_t)(s.xfl < TPX_N ? s.xfl : TPX_128);
        tp_lin = (uint8_t)(s.lin & 1u);
        if (n >= SMKSET_V3 + 4u) {                 /* (2026-11-20: the screensaver) */
            uint32_t ix = (s.saver ^ CATS_IDLE_DEF) & 7u, k, i;
            cats_idle = (uint8_t)(ix < CATS_IDLE_N ? ix : CATS_IDLE_DEF);
            tp_sel = (uint8_t)((s.pmask ^ 15u) & 15u);  /* (the punch's page 2; older: the defaults) */
            br_trip = (uint8_t)!(s.pflags & 1u);
            stem_lv = (uint8_t)(((s.pflags >> 1) & 3u) < STLV_N ? (s.pflags >> 1) & 3u : 0u);
            br_var = (uint8_t)(s.rsv <= 10u ? s.rsv : 0u);
            for (k = 0; k < NTRK; k++)
                for (i = 0; i < BR_NS; i++) {
                    uint32_t v = s.br[k][i] ^ BR_DEF[i];
                    br_s[k][i] = (uint8_t)(v > BR_MAX[i] ? BR_DEF[i] : i == BR_GATE && !v ? 1u : v);
                }
        }
        if (n >= SMKSET_V3) {                      /* (an older record has none: the defaults stay) */
            sq_carry = (uint8_t)(s.sqcarry & 1u);
            sq_lb = (uint8_t)(s.sqlb < SQ_LB_N ? s.sqlb : 1u);
            sq_grid = (uint8_t)(s.sqgrid < SQ_GRID_N ? s.sqgrid : 0u);
#if SMK_UAC_IN_PROBE && !SMK_UAC_PROBE
            voc_gdel = (uint8_t)((s.spare & 15u) <= 10u ? s.spare & 15u : 0u);
            voc_saws = (uint8_t)(((s.spare >> 4) & 3u) % VCS_N);
#endif
        }
        knob_layout_apply();
    }
    return 1;
}
static void smkset_boot(void)                      /* after the settings (persist_boot, dsu_boot) */
{
    smkset_t s;
    int n;
    n = st_load(OBJ_SMKSET, &s, sizeof s);
    if (n > 0 && smkset_take((const uint8_t *)&s, (uint32_t)n)) {
        smkset_fill(&smkset_saved);
        return;
    }
    /* none: an earlier SMK-37 build's settings, or none at all (the defaults stay) */
    if (persist_saved.magic == PERSIST_MAGIC) {
        uint32_t w = persist_saved.lights;
        vel_mode = (uint8_t)vel_of_word(w);        /* bits 28..30 (older data: DYNAMIC) */
        trs_out = (uint8_t)!(w >> 31);             /* bit 31, 1 = OFF (older data: ON) */
        usb_rate = 0, theme_on = 0, rec_quant_off = 0;   /* (SLOOP 2.7's settings in those bits: their defaults, AUTO,
                                                          * palette, QUANT ON; the next save writes them) */
        cpu1_off = 0, cpu1_units = -1, knob_accel_off = 0;   /* (bits 26, 27: spare in the 2.6-based SMK-37 builds, so
                                                              * 2ND CORE ON, KNOB ACCEL ON, as 2.7 reads 2.6's word) */
    }
    if (smkset_old_have) {
        bend_up = (uint8_t)bend_up_of_byte(smkset_old_ml[0]);             /* (0: the default) */
        bend_dn = (uint8_t)bend_dn_of_byte(smkset_old_ml[1], bend_up);    /* (2.6.4: 0, its BEND RANGE both ways) */
        lim_classic = (uint8_t)(smkset_old_ml[2] & 1u);                   /* (0: SOFT) */
        knob_layout = (uint8_t)((smkset_old_ml[2] >> 1) & 1u);            /* (0: FM-1) */
        knob_layout_apply();
        fm1_irq_off();                             /* (SLOOP 2.7's GLO > MIDI 3 in those bytes: FX CH, DR MAP, CLK OUT,
                                                    * REMOTE off, their defaults; the ISR reads them) */
        midi_set[6] = midi_set[7] = midi_set[8] = midi_set[9] = 0;
        song.g[G_FXCH] = song.g[G_DRMAP] = song.g[G_CLKOUT] = song.g[G_RMCH] = 0;
        flt_reso = 0;                              /* (2.7.2's FILTER RESO, bits 2..5 of the old BEND DOWN byte: OFF) */
        fm1_irq_on();
    }
    memset(&smkset_saved, 0, sizeof smkset_saved); /* (written at the next save) */
}
static void smkset_save(void)
{
#if SMK_MESH_BUILD
    return;                                        /* (Mesh: in its own settings, mesh_store.c) */
#endif
    smkset_t s;
    smkset_fill(&s);
    if (memcmp(&s, &smkset_saved, sizeof s) && st_save(OBJ_SMKSET, &s, sizeof s) == 0)
        smkset_saved = s;
}
#if SMK_UAC_IN_PROBE && !SMK_UAC_PROBE
/* the vocoder build: AUDIO IN and the vocoder's settings (VOCODER, CARRIER, SILENCE) kept over a power-off (cur), and
 * each project slot's (sec[]: saved with it, applied when it loads; a slot saved before this, or restored from the
 * editor, has none: the settings stay as they are). An object of its own (storage.c OBJ_VOCSET): the project format
 * and the other builds stay as they are. AUDIO IN is the unit's, never a project's */
#define VOCSET_MAGIC 0x53434F56u                   /* "VOCS" */
typedef struct { uint8_t mode, lvl, dry, hf, cut, res, vm, pink, br, thr, have, uin; } vocv_t;
typedef struct {
    uint32_t magic;
    vocv_t cur, sec[4];
    uint8_t tilt, colour, blend, agc;    /* BRIDGE TONE (2026-11-01; the unit's, not a project's): an object of 64 bytes
                                          * (before it) loads with these at their defaults; SILENCE > AGC (the byte spare
                                          * before it, 0: OFF) */
    uint8_t norm, emsel, rsv[2];         /* BRIDGE TONE > NORMAL (an object of 68 bytes: OFF); VOCODER EMPHASIS (the
                                          * vocoder page, 2026-11-02: a spare byte before it, 0: FLAT / NORMAL) */
    vocpg_t pcur, psec[4];               /* the vocoder page's (smk_vocoder.h vpg), now and each project slot's; an object
                                          * of 72 bytes (before it) loads with the page at its defaults (the owner,
                                          * 2026-11-02: old saves load) */
    uint8_t eatt, erel, trl, trr;        /* ENVELOPE > ATTACK, RELEASE (2026-11-11; an object of 472 bytes: 0, as before);
                                          * INPUT > TRIM L, TRIM R as dB, signed (the bytes spare before them: 0 dB) */
    uint8_t mixv, brmode, harm, rsv3;    /* 1: DRY and HF (cur, sec[]) on the 12-step scale (smk_vocoder.h VOC_MIX_N);
                                          * an object of 476 bytes: the old 5-step scale, mapped (VOC_MIX_OLD);
                                          * ENVELOPE > BRIDGE MODE (2026-11-11: a spare byte, 0: FIXED); HOME >
                                          * HARMONY (2026-11-12: a spare byte, 0: OFF; bit 0 smk_harm.h hm_on,
                                          * bit 1 INTERVALS hm_int, 0: FIXED) */
    uint8_t hset[22];                    /* the HARMONY page (Stage 1b, 2026-11-12: smk_harm.h hset_t), and FADER BANK E /
                                          * F: PITCH, FEEDBACK, WET / DRY, VOICE IN and the sends; hhave 0 (an object
                                          * of 480 bytes, before them): the defaults */
    int8_t hpit;
    uint8_t hfb, hwd, hsend[4], hhave, hspread, spair;   /* (+ G3 K5 SPREAD, USB > STEREO PAIR: Stage 1c, the spare
                                          * bytes: 0 = none, RET, as before) */
    uint8_t pcap[3], pchave;             /* POLY CAP (harmoniser-spec.md §13w-2): T1..T3 now; pchave bit k: slot k's below
                                          * (an object of 512 bytes, before them: OFF, none) */
    uint8_t pcsec[4][4];                 /* .. each project slot's (saved with it, applied when it loads) */
    uint8_t lin[4];                      /* LANE IN T2, T3, DRUMS (harmoniser-spec.md §14; ^ HM_LIN_0: 0 = 0 dB), a spare
                                          * (an object of 532 bytes, before them: 0 dB) */
    uint8_t fslope, fwarm, fdrift, fmark;   /* HOME > FILTER (the filter build, cem-filter-spec.md: smk_cem.h): SLOPE, WARMTH
                                          * ^ CEM_WARM_DEF, DRIFT ^ CEM_DRIFT_DEF (an object of 536 bytes, before them:
                                          * the defaults); fmark bit 0: saved by the filter build (else FULL HQ loads ON,
                                          * its new default), bit 4 + k: slot k's RING below */
    uint8_t ftype[4];                    /* HOME > TRACK FILTER: T1, T2, T3, DRUMS (0 SVF, as before) */
    uint8_t ring[4];                     /* FADER BANK RING: T1 .. T3 now, a spare */
    uint8_t ringsec[4][4];               /* .. each project slot's (saved with it, applied when it loads; none: off) */
} vocset_t;
#define VOCSET_V1 64u                    /* (the object's size before BRIDGE TONE) */
#define VOCSET_V2 68u                    /* (.. before NORMAL) */
#define VOCSET_V3 72u                    /* (.. before the vocoder page) */
#define VOCSET_V4 472u                   /* (.. before ENVELOPE) */
#define VOCSET_V5 476u                   /* (.. before the 12-step DRY / HF) */
#define VOCSET_V6 480u                   /* (.. before the HARMONY page) */
#define VOCSET_V7 512u                   /* (.. before POLY CAP) */
#define VOCSET_V8 532u                   /* (.. before LANE IN) */
#define VOCSET_V9 536u                   /* (.. before the filter build's) */
#if SMK_HARM_BUILD
#define VOCSET_HSET_SZ sizeof(hset_t)
#define VOCV_MODE() (hm_on ? hm_vmode : voc_mode)   /* (HARMONY on: the mode set aside, not AUDIO's lock) */
#else                                    /* (Mewcoder: the harmoniser's bytes kept as read, so a harmoniser build
                                         * reading the same save finds its own settings) */
#define VOCSET_HSET_SZ 22u
#define VOCV_MODE() voc_mode
#endif
_Static_assert(sizeof(vocset_t) == VOCSET_V9 + 28u && VOCSET_V9 == VOCSET_V8 + 4u && __builtin_offsetof(vocset_t, fslope) == VOCSET_V9 &&
               VOCSET_V8 == VOCSET_V7 + 20u && __builtin_offsetof(vocset_t, pcap) == VOCSET_V7 &&
               __builtin_offsetof(vocset_t, hset) == VOCSET_V6 &&
               VOCSET_HSET_SZ == sizeof(((vocset_t *)0)->hset), "vocset: the HARMONY page after the 480 bytes");
_Static_assert(VOCSET_V6 == VOCSET_V5 + 4u && VOCSET_V5 == VOCSET_V4 + 4u && VOCSET_V4 == VOCSET_V3 + 5u * 80u && sizeof(vocpg_t) == 80u &&
               __builtin_offsetof(vocset_t, tilt) == VOCSET_V1 && __builtin_offsetof(vocset_t, norm) == VOCSET_V2 &&
               __builtin_offsetof(vocset_t, pcur) == VOCSET_V3, "vocset: the magic, 5 x 12 bytes, tone, NORMAL, the page");
static vocset_t vocset, vocset_saved;
static void vocv_get(vocv_t *v)
{
    v->mode = VOCV_MODE(), v->lvl = voc_level, v->dry = voc_dry, v->hf = voc_hf, v->cut = voc_cut, v->res = voc_res;
    v->vm = voc_vmode, v->pink = voc_pink, v->br = voc_bridge, v->thr = voc_thr;
#if SMK_MESH_BUILD
    v->thr = (uint8_t)(voc_thr | 0x80u);              /* (1 dB steps, marked: an unmarked one is the 6 dB index) */
#endif
    v->have = 1, v->uin = (uint8_t)(uin_mode != 0u);   /* (TEST: kept as ON) */
}
static void vocv_put(const vocv_t *v)
{
    voc_mode = (uint8_t)(v->mode % VM_N), voc_level = (uint8_t)(v->lvl % VOC_LEVEL_N);
#if SMK_HARM_BUILD
    if (hm_on || hm_want) {                            /* (HARMONY on, or about to be: the vocoder stays off) */
        hm_vmode = voc_mode, voc_mode = VM_OFF;
        if (!hm_on)
            hm_vpark = 1;
    }
#endif
    voc_dry = (uint8_t)(v->dry % VOC_MIX_N), voc_hf = (uint8_t)(v->hf % VOC_MIX_N);
    voc_cut = (uint8_t)(v->cut & 127u), voc_res = (uint8_t)(v->res & 127u);
    voc_vmode = (uint8_t)(v->vm % VV_N), voc_pink = (uint8_t)(v->pink % VOC_NOISE_N);
    voc_bridge = (uint8_t)(v->br % VOC_BR_N), voc_thr = (uint8_t)(v->thr % VOC_THR_N);
#if SMK_MESH_BUILD
    voc_thr = (uint8_t)(v->thr & 0x80u ? (v->thr & 0x7Fu) % VOC_THR_N : (v->thr % 6u) * 6u);   /* (a 6 dB index: its dB) */
#endif
}
static void vpg_put(const vocpg_t *v)          /* a page record, its values in range */
{
    uint32_t i;
    vpg = *v;
    vpg.mute &= (1u << VOC_CH) - 1u;
    for (i = 0; i < VOC_CH; i++) {
        vpg.emph[i] = (uint8_t)(vpg.emph[i] > 100u ? 100u : vpg.emph[i]);
        vpg.add[i] = (uint8_t)(vpg.add[i] > 100u ? 100u : vpg.add[i]);
        vpg.fn[i] = (uint8_t)(vpg.fn[i] % (i < VOC_PAIRS ? VF_N : VF_BRG));   /* (ch 11 .. 20: no bridging) */
    }
    for (i = 0; i < VOC_PAIRS; i++)
        vpg.brg[i] = (uint8_t)(vpg.brg[i] > 100u ? 100u : vpg.brg[i]);
    vpg.byp = (uint8_t)(vpg.byp % VB_N), vpg.brsel = (uint8_t)(vpg.brsel % VS_N);
    vpg.addsel = (uint8_t)(vpg.addsel % VS_N), vpg.actl = (uint8_t)(vpg.actl & 1u), vpg.have = 1;
    vpg.nzc = (uint8_t)(vpg.nzc > 100u ? 100u : vpg.nzc);
}
static void vocset_cap(const project_t *p)
{
    uint32_t k = (uint32_t)(p - proj_slot);
    if (p >= proj_slot && k < 4u) {
        vocv_get(&vocset.sec[k]);
        vocset.psec[k] = vpg;
        vocset.psec[k].have = 1;
        memcpy(vocset.pcsec[k], hm_pcap, sizeof hm_pcap);   /* (POLY CAP with the project, §13w-2) */
        vocset.pchave |= (uint8_t)(1u << k);
#if SMK_CEM
        for (uint32_t j = 0; j < 3u; j++)              /* (RING with the project, cem-filter-spec.md §5c) */
            vocset.ringsec[k][j] = (uint8_t)(smk_ring[j] & 127);
        vocset.fmark |= (uint8_t)(16u << k);
#endif
    }
}
static void vocset_load(const project_t *p)
{
    uint32_t k = (uint32_t)(p - proj_slot);
    if (p >= proj_slot && k < 4u && vocset.sec[k].have)
        vocv_put(&vocset.sec[k]);
    if (p >= proj_slot && k < 4u && vocset.psec[k].have)
        vpg_put(&vocset.psec[k]);
    if (p >= proj_slot && k < 4u && ((vocset.pchave >> k) & 1u)) {
        uint32_t j;
        for (j = 0; j < 3u; j++)
            hm_pcap[j] = (uint8_t)(vocset.pcsec[k][j] > HM_PCAP_AUTO ? HM_PCAP_AUTO : vocset.pcsec[k][j]);
    }
#if SMK_CEM
    if (p >= proj_slot && k < 4u) {                     /* RING: the slot's, or off (saved before it: as it was) */
        uint32_t j, h = (vocset.fmark >> (4u + k)) & 1u;
        for (j = 0; j < 3u; j++)
            smk_ring[j] = (int16_t)(h ? vocset.ringsec[k][j] & 127u : 0u);
    }
#endif
}
static void vocset_drop(uint32_t slot)
{
    vocset.sec[slot & 3u].have = 0, vocset.psec[slot & 3u].have = 0;
    vocset.pchave &= (uint8_t)~(1u << (slot & 3u));
    vocset.fmark &= (uint8_t)~(16u << (slot & 3u));
}
/* an object of n bytes (as read from flash, or the editor's restore, backup object 14): 1 taken (the settings, the page
 * and each slot's set from it), 0 not one (nothing changes) */
static int vocset_take(const uint8_t *b, uint32_t n)
{
    static vocset_t s;                                 /* (472 bytes: not on the stack) */
    uint32_t k;
    if (n != sizeof s && n != VOCSET_V9 && n != VOCSET_V8 && n != VOCSET_V7 && n != VOCSET_V6 && n != VOCSET_V5 && n != VOCSET_V4 && n != VOCSET_V3 &&
        n != VOCSET_V2 && n != VOCSET_V1)
        return 0;
    memset(&s, 0, sizeof s);                           /* (an older, shorter object: the rest none / OFF) */
    memcpy(&s, b, n);
    if (s.magic != VOCSET_MAGIC)
        return 0;
    {
        if (n < VOCSET_V3)                             /* (saved before NORMAL: OFF) */
            s.norm = 0, s.emsel = 0, s.rsv[0] = s.rsv[1] = 0;
        if (n == VOCSET_V1)                            /* (saved before BRIDGE TONE: its defaults) */
            s.tilt = voc_tilt, s.colour = voc_colour, s.blend = voc_blend, s.agc = 0;
        if (!s.mixv) {                                 /* (DRY and HF saved on the 5-step scale: the same level on
                                                        * the 12-step one) */
            s.cur.dry = VOC_MIX_OLD[s.cur.dry % 5u], s.cur.hf = VOC_MIX_OLD[s.cur.hf % 5u];
            for (k = 0; k < 4u; k++)
                s.sec[k].dry = VOC_MIX_OLD[s.sec[k].dry % 5u], s.sec[k].hf = VOC_MIX_OLD[s.sec[k].hf % 5u];
            s.mixv = 1;
        }
        vocset = s;
        voc_tilt = (uint8_t)(s.tilt % VOC_TILT_N), voc_colour = (uint8_t)(s.colour % VOC_COLOUR_N);
        voc_blend = (uint8_t)(s.blend & 1u), voc_agc = (uint8_t)(s.agc % VOC_AGC_N), voc_norm = (uint8_t)(s.norm & 1u);
        voc_emsel = (uint8_t)(s.emsel & voc_norm);
        voc_mwa = (uint8_t)(s.rsv[0] % VOC_MWA_N);
        voc_eatt = (uint8_t)(s.eatt % VOC_EATT_N), voc_erel = (uint8_t)(s.erel % VOC_EREL_N);   /* (older: 0, 0) */
        voc_brmode = (uint8_t)(s.brmode & 1u);         /* (older: FIXED) */
        voc_fullhq = (uint8_t)((s.brmode >> 1) & 1u);  /* QUALITY > FULL HQ (older: OFF) */
#if SMK_CEM
        if (!(s.fmark & 1u))
            voc_fullhq = 1;                            /* (saved before the filter build: ON, the new default) */
        cem_slope = (uint8_t)(s.fslope & 1u);          /* HOME > FILTER, TRACK FILTER, RING (older: the defaults) */
        cem_warm = (uint8_t)((s.fwarm ^ CEM_WARM_DEF) > 100u ? CEM_WARM_DEF : s.fwarm ^ CEM_WARM_DEF);
        cem_drift = (uint8_t)((s.fdrift ^ CEM_DRIFT_DEF) > 100u ? CEM_DRIFT_DEF : s.fdrift ^ CEM_DRIFT_DEF);
        for (k = 0; k < 4u; k++)
            cem_tt[k] = (uint8_t)(s.ftype[k] % TFT_N);
        for (k = 0; k < 3u; k++)
            smk_ring[k] = (int16_t)(s.ring[k] & 127u);
#endif
#if SMK_HARM_BUILD
        hm_set(s.harm & 1u);                           /* (older: OFF; taken at the next block, fx.c hm_apply) */
        hm_int = (uint8_t)((s.harm >> 1) & 1u);         /* (older: FIXED) */
        hm_thin = (uint8_t)(((s.harm >> 2) & 15u) ^ HM_THIN_DEF);   /* LANE THIN, LANE RATE, LANE MONO (harmoniser-spec.md
                                                         * §13v; older: 0 = the defaults) */
        hm_lrate = (uint8_t)(s.rsv3 & 15u), hm_lmono = (uint8_t)(!((s.rsv3 >> 4) & 1u));
#endif
        for (k = 0; k < 3u; k++)                       /* POLY CAP (§13w-2; older, before it: AUTO, the default) */
            hm_pcap[k] = (uint8_t)(n <= VOCSET_V7 || s.pcap[k] > HM_PCAP_AUTO ? HM_PCAP_AUTO : s.pcap[k]);
#if SMK_HARM_BUILD
        for (k = 1; k < 4u; k++)                       /* LANE IN (§14; older: 0 dB) */
            hm_lin[k] = (int16_t)((s.lin[k - 1u] ^ HM_LIN_0) & 127u);
        if (s.hhave) {                                 /* the HARMONY page and banks E / F (older: as they are) */
            hset_t h;
            memcpy(&h, s.hset, sizeof h);
            hs_fix(&h);
            hs = h;
            hm_pitch = (int16_t)clamp(s.hpit, -64, 63), hm_fb = (int16_t)(s.hfb & 127u), hm_wd = (int16_t)(s.hwd & 127u);
            for (k = 0; k < 4u; k++)
                hm_send[k] = (uint8_t)(s.hsend[k] & 127u);
            hm_spread = (uint8_t)(s.hspread > 100u ? 100u : s.hspread);
            smk_pair = (uint8_t)(s.spair % SP_N);
        } else {
            hs = HS_DEF;                               /* (saved before the page: its defaults, 1a's sound) */
        }
#else
        smk_pair = (uint8_t)(s.spair % SP_N);          /* USB > STEREO PAIR (older: 0, RET) */
#endif
        {                                              /* TRIM L / R: signed dB, -18 .. +6 (older: 0 dB) */
            int32_t tl = (int8_t)s.trl, tr = (int8_t)s.trr;
            tl = tl < -(int32_t)VOC_TRIM_0 ? -(int32_t)VOC_TRIM_0 : tl > (int32_t)(VOC_TRIM_N - 1u - VOC_TRIM_0) ? (int32_t)(VOC_TRIM_N - 1u - VOC_TRIM_0) : tl;
            tr = tr < -(int32_t)VOC_TRIM_0 ? -(int32_t)VOC_TRIM_0 : tr > (int32_t)(VOC_TRIM_N - 1u - VOC_TRIM_0) ? (int32_t)(VOC_TRIM_N - 1u - VOC_TRIM_0) : tr;
            voc_trim[0] = (uint8_t)(tl + (int32_t)VOC_TRIM_0), voc_trim[1] = (uint8_t)(tr + (int32_t)VOC_TRIM_0);
        }
        voc_setup = (uint8_t)(s.rsv[1] & 3u);          /* SETUP, IN L, IN R (2026-11-11: the last spare byte; 0: FULL,
                                                        * TRACK 3, TRACK 3, as before) */
        voc_inl = (uint8_t)(((s.rsv[1] >> 2) & 7u) % VR_N), voc_inr = (uint8_t)(((s.rsv[1] >> 5) & 7u) % VR_N);
        if (s.pcur.have)
            vpg_put(&s.pcur);
        if (s.cur.have) {
            vocv_put(&s.cur);
            uin_mode = (uint8_t)(s.cur.uin & 1u);
        }
        for (k = 0; k < 4u; k++) {                     /* (each slot's page record in range when it loads: vpg_put) */
            vocset.sec[k].have &= 1u;
            vocset.psec[k].have &= 1u;
        }
    }
    return 1;
}
static void vocset_boot(void)                      /* after smkset_boot */
{
    static vocset_t s;
    int n = st_load(OBJ_VOCSET, &s, sizeof s);
    if (n > 0)
        (void)vocset_take((const uint8_t *)&s, (uint32_t)n);
    vocset.magic = VOCSET_MAGIC;
    vocset_saved = vocset;
}
static void vocset_fill(void)                      /* the object as it is now (a save, the editor's backup) */
{
    vocv_get(&vocset.cur);
    vocset.tilt = voc_tilt, vocset.colour = voc_colour, vocset.blend = voc_blend, vocset.agc = voc_agc;
    vocset.norm = voc_norm, vocset.emsel = voc_emsel, vocset.pcur = vpg;
    vocset.rsv[0] = voc_mwa;                       /* MOD WHEEL (VOCODER) (2026-11-06: the spare byte, 0: VIBRATO) */
    vocset.rsv[1] = (uint8_t)(voc_setup % VSU_N | (voc_inl % VR_N) << 2 | (voc_inr % VR_N) << 5);
    vocset.eatt = (uint8_t)(voc_eatt % VOC_EATT_N), vocset.erel = (uint8_t)(voc_erel % VOC_EREL_N);
    vocset.trl = (uint8_t)(int8_t)((int32_t)(voc_trim[0] % VOC_TRIM_N) - (int32_t)VOC_TRIM_0);
    vocset.trr = (uint8_t)(int8_t)((int32_t)(voc_trim[1] % VOC_TRIM_N) - (int32_t)VOC_TRIM_0);
    vocset.mixv = 1;
    vocset.brmode = (uint8_t)((voc_brmode & 1u) | (voc_fullhq & 1u) << 1);
#if SMK_CEM
    vocset.fslope = cem_slope & 1u, vocset.fwarm = (uint8_t)(cem_warm ^ CEM_WARM_DEF);
    vocset.fdrift = (uint8_t)(cem_drift ^ CEM_DRIFT_DEF), vocset.fmark |= 1u;
    for (uint32_t k = 0; k < 4u; k++)
        vocset.ftype[k] = (uint8_t)(cem_tt[k] % TFT_N);
    for (uint32_t k = 0; k < 3u; k++)
        vocset.ring[k] = (uint8_t)(smk_ring[k] & 127);
#endif
#if SMK_HARM_BUILD
    vocset.harm = (uint8_t)((hm_want & 1u) | (hm_int & 1u) << 1 | ((hm_thin ^ HM_THIN_DEF) & 15u) << 2);   /* (as
                                                     * asked: the block's start may not have taken it yet) */
    vocset.rsv3 = (uint8_t)((hm_lrate & 15u) | (hm_lmono ? 0u : 16u));
    memcpy(vocset.pcap, hm_pcap, sizeof vocset.pcap);
    memcpy(vocset.hset, &hs, sizeof vocset.hset);
    vocset.hpit = (int8_t)clamp(hm_pitch, -64, 63), vocset.hfb = (uint8_t)(hm_fb & 127), vocset.hwd = (uint8_t)(hm_wd & 127);
    memcpy(vocset.hsend, hm_send, sizeof vocset.hsend);
    vocset.hhave = 1;
    vocset.hspread = hm_spread, vocset.spair = (uint8_t)(smk_pair % SP_N);
    vocset.lin[0] = (uint8_t)((hm_lin[1] & 127) ^ HM_LIN_0), vocset.lin[1] = (uint8_t)((hm_lin[2] & 127) ^ HM_LIN_0);
    vocset.lin[2] = (uint8_t)((hm_lin[3] & 127) ^ HM_LIN_0);
#else                                                  /* (Mewcoder: the harmoniser's bytes as read) */
    memcpy(vocset.pcap, hm_pcap, sizeof vocset.pcap);
    vocset.spair = (uint8_t)(smk_pair % SP_N);
#endif
}
static void vocset_save(void)
{
#if SMK_MESH_BUILD
    return;                                        /* (Mesh: with its projects, mesh_store.c) */
#endif
    vocset_fill();
    if (memcmp(&vocset, &vocset_saved, sizeof vocset) && st_save(OBJ_VOCSET, &vocset, sizeof vocset) == 0)
        vocset_saved = vocset;
}
#endif
#endif

UI_SMALL static void persist_boot(void)                    /* before settings_init / panel_init */
{
#if FELUCCA_ARRANGER
    arr_defaults(&arrangement);
#endif
#if BOARD_SMK37
    daw_reset_user();                              /* SMK-37: the USER map starts as the DEFAULT (flash: daw_boot) */
#endif
#if FELUCCA_FLASH
    persist_t p;
    uint32_t f = irq_save();
    flash_ok = FL_JEDEC_OK(FL_FAR(fl_jedec_ram)());      /* the expected 1 MiB part, else stay RAM-only */
#if SMK_SN
    if (flash_ok)
        FL_FAR(fl_uid_ram)(smk_uid);               /* SMK-37: the USB serial number (usb.c), before usb_start */
#endif
    irq_restore(f);
    if (!flash_ok)
        return;
    fl_plain_window_init();                        /* flash above 0x93000 (SMK 0x9D000) reads as plaintext through XIP
                                                    * (user sample sets are played from there) */
#if !SMK_MESH_BUILD                                 /* (Mesh: SLOOP's store is SLOOP's: read, never managed) */
    st_owner_check();                              /* SMK: never parse another ported firmware's store (storage.c) */
#if BOARD_SMK37
    st_stock_boot();                               /* SMK-37: the stock mapping's marker over our samples: released */
#endif
#endif
    {
        uint32_t k;
        for (k = 0; k < SMP_USER_SLOTS; k++)
            smp_user_scan(k);
    }
    {
        int n = st_load(OBJ_SETTINGS, &p, sizeof p);
        if (n == (int)PERSIST_SIZE_V22 && p.magic == PERSIST_MAGIC)
            p.lights = 0;                          /* from 2.2: backlight off */
        if (((n == (int)sizeof p || n == (int)PERSIST_SIZE_V22) && p.magic == PERSIST_MAGIC)
#if FELUCCA_ARRANGER
            || (n == (int)(16u + sizeof(panel_t)) && p.magic == 0x50455232u)
#endif
            ) {
            settings.magic = SETTINGS_MAGIC;
            settings.palette = p.palette;
            settings.lowcut = p.lowcut;
            settings.zoom = p.zoom;
            if (p.panel.magic == PANEL_MAGIC)
                panel = p.panel;
            if (p.magic == PERSIST_MAGIC)
                lights_from_word(p.lights);
            else
                p.lights = 0;
#if FELUCCA_ARRANGER
            if (p.magic == PERSIST_MAGIC && arr_valid(&p.arrangement, 15u))
                arrangement = p.arrangement;
            else
                p.arrangement = arrangement;
#endif
            persist_saved = p;
            {   /* 2.7: the theme and the favourites, in the side record of the same copy (gfx.c, storage.c st_side) */
                side_rec_t r;
                if (st_side_load(OBJ_SETTINGS, &r, sizeof r) == 0)
                    side_take(&r);
            }
        } else if (n == (int)(8u + sizeof(panel_t)) && p.magic == 0x50455231u) {   /* "PER1": palette, panel */
            const uint32_t *w = (const uint32_t *)&p;
            panel_t old;
            memcpy(&old, w + 2, sizeof old);
            settings.magic = SETTINGS_MAGIC;
            settings.palette = w[1];
            settings.lowcut = 0;
            settings.zoom = 0;
            if (old.magic == PANEL_MAGIC)
                panel = old;
        }
    }
    {   /* projects: fill empty RAM slots from flash, so the slot list is right after power-on. A slot
         * still valid in RAM (a warm reset: an update, UPDATE MODE, a crash) may never have reached
         * flash (a live section stored while playing): marked to be written when quiet */
        uint32_t i;
        for (i = 0; i < 4u && !SMK_MESH_BUILD; i++)     /* (Mesh: never a SLOOP project, mesh_store.c) */
            if (!proj_ok(&proj_slot[i])) {
                proj_fetch(i);
            } else {
                int n = st_load(OBJ_PROJECT0 + i, &proj_tmp, sizeof proj_tmp);
                if (n != (int)sizeof proj_slot[i] || memcmp(&proj_tmp.v6, &proj_slot[i], sizeof proj_slot[i]))
                    sec_dirty |= (uint8_t)(1u << i);
            }
    }
    dsu_boot();                                    /* SLOOP 2.5: the SYN kits (after the settings) */
#if BOARD_SMK37
    wcal_boot();                                   /* SMK-37: the wheels' calibration */
    daw_boot();                                    /* SMK-37: DAW mode */
    smkset_boot();                                 /* SMK-37: the HOME menu's own settings */
#if SMK_UAC_IN_PROBE && !SMK_UAC_PROBE
    vocset_boot();                                 /* the vocoder build: AUDIO IN, the vocoder's settings */
#endif
#endif
    up_boot();                                     /* user presets */
    fm6_bank_boot();                               /* the FM6 patch bank (fm6_bank.c) */
#endif
}

UI_SMALL static int project_used(uint32_t slot) { return proj_ok(&proj_slot[slot & 3u]); }

#if FELUCCA_FLASH
/* SLOOP 2.5: the settings object holds the SYN kits after persist_t (drum_synth.c dsu): firmware before 2.5 reads
 * its persist_t and leaves the rest (st_load cuts at its size); its own next save drops them. 2.6: then the MIDI LEARN
 * map (seq.c ml_tab, ML_N entries), only while something is learned; 2.5 reads an object with the map as one without
 * its SYN kits (their defaults), one without it as its own */
/* the settings object's third part (2.6): the MIDI LEARN map (seq.c ml_tab, ML_N entries, 2 bytes each, low first),
 * then GLO > MIDI: CH1 CH2 CH3, the drum channel | OTHER << 7, GLO > MIDI 2's BEND, 3 spare (earlier SMK-37 builds:
 * BEND UP, BEND DOWN, LIMITER | KNOB LAYOUT << 1; read until OBJ_SMKSET exists). Written only while it is not
 * the default (nothing learned, channels 1 2 3 10, OTHER SEL, BEND 2): else the object is exactly 2.5's. 2.6 test
 * builds wrote 32 (the map) or 36 bytes (and the channels) */
#define MIDI_PART (2u * ML_N + 8u)
_Static_assert(sizeof(persist_t) + sizeof(dsu_bank_t) + MIDI_PART <= ST_PAYLOAD_MAX, "the settings object fits its sector");
static uint8_t midi_saved[MIDI_PART];
static uint8_t drch_seed;                           /* a settings object as 2.5 wrote it: the drum channel was the
                                                     * project's then (autosave_resume takes it from a 2.5 autosave) */               /* the part as flash has it (settings_save: written when it differs) */
UI_SMALL static void midi_part_fill(uint8_t *b)
{
    uint32_t k;
    for (k = 0; k < ML_N; k++)
        b[2u * k] = (uint8_t)ml_tab[k], b[2u * k + 1u] = (uint8_t)(ml_tab[k] >> 8);
    b[2u * ML_N] = midi_set[0], b[2u * ML_N + 1u] = midi_set[1], b[2u * ML_N + 2u] = midi_set[2];
    b[2u * ML_N + 3u] = (uint8_t)(midi_set[3] | (drum_preview != 0u) << 5 | (step_adv_off != 0u) << 6 | midi_set[4] << 7);
                                                    /* (2.7.1: bit 5 DRUM PREVIEW, bit 6 STEP ADVANCE OFF: bits 2.7 does not read) */
    b[2u * ML_N + 4u] = (uint8_t)(midi_set[5] | (fxfade > 15u ? 15u : fxfade) << 4);   /* BEND (bits 0-3); 2.7.2: FX FADE bits 4-7 (0 = none: the byte reads as 2.6's BEND) */
    b[2u * ML_N + 5u] = midi_set[6];                /* (2.7) GLO > MIDI 3: FX CH (2.6 read this spare byte as nothing) */
    b[2u * ML_N + 6u] = (uint8_t)(midi_set[7] | midi_set[9] << 1 |
                                  (flt_reso > 10u ? 10u : flt_reso) << 2);   /* (2.7) GLO > MIDI 3: DR MAP, bit 1 CLK OUT
                                                                      * (a spare byte to 2.6); 2.7.2: FILTER RESO in bits
                                                                      * 2..5 (0 = none: the byte then reads as 2.7's) */
    b[2u * ML_N + 7u] = midi_set[8];                /* (2.7) GLO > MIDI 3: REMOTE (the last spare byte) */
}
UI_SMALL static int midi_part_default(const uint8_t *b)
{
    static const uint8_t def[10] = MIDI_SET_DEF;
    uint32_t k;
    for (k = 0; k < 2u * ML_N; k++)
        if (b[k])
            return 0;
    return b[2u * ML_N] == def[0] && b[2u * ML_N + 1u] == def[1] && b[2u * ML_N + 2u] == def[2] &&
           b[2u * ML_N + 3u] == (uint8_t)(def[3] | def[4] << 7) && b[2u * ML_N + 4u] == def[5] && b[2u * ML_N + 5u] == def[6] &&
           b[2u * ML_N + 6u] == (uint8_t)(def[7] | def[9] << 1) && b[2u * ML_N + 7u] == def[8];
}
/* n: 32 (the map), 36 (and the channels) or MIDI_PART; every entry checked (a CC that learns, a parameter this knows, a
 * channel 0..16, a range 1..12) */
UI_SMALL static void midi_part_read(const uint8_t *b, uint32_t n)
{
    uint32_t k, e;
    fm1_irq_off();                                  /* (the ISR reads the map and the channels: never half of them) */
    for (k = 0; k < ML_N; k++) {
        e = (uint32_t)b[2u * k] | (uint32_t)b[2u * k + 1u] << 8;
        ml_tab[k] = (uint16_t)((e >> 9) && ml_free_cc(e & 127u) && ml_id(e >> 9) < P_COUNT ? e : 0u);
    }
    if (n >= 2u * ML_N + 4u) {
        for (k = 0; k < 3u; k++)
            midi_set[k] = (uint8_t)(b[2u * ML_N + k] <= 16u ? b[2u * ML_N + k] : k + 1u);
        midi_set[3] = (uint8_t)((b[2u * ML_N + 3u] & 31u) <= 16u ? b[2u * ML_N + 3u] & 31u : 10u);
        midi_set[4] = (uint8_t)(b[2u * ML_N + 3u] >> 7);
        drum_preview = (uint8_t)((b[2u * ML_N + 3u] >> 5) & 1u);   /* (2.7.1) menu DRUM PREVIEW; older: OFF */
        step_adv_off = (uint8_t)((b[2u * ML_N + 3u] >> 6) & 1u);   /* (2.7.1) menu STEP ADVANCE; older: ON */
        song.g[G_CH1] = midi_set[0], song.g[G_CH2] = midi_set[1], song.g[G_CH3] = midi_set[2];
        song.g[G_DRCH] = midi_set[3], song.g[G_CHOTH] = midi_set[4];
    }
    if (n >= MIDI_PART) {
        midi_set[5] = (uint8_t)((b[2u * ML_N + 4u] & 15u) >= 1u && (b[2u * ML_N + 4u] & 15u) <= 12u ? b[2u * ML_N + 4u] & 15u : 2u);
        song.g[G_BEND] = midi_set[5];
        fxfade = (uint8_t)((b[2u * ML_N + 4u] >> 4) & 15u);         /* (2.7.2) FX FADE (bits 4-7); older: 0 */
        song.g[G_FXFADE] = fxfade;
        midi_set[6] = (uint8_t)(b[2u * ML_N + 5u] <= 16u ? b[2u * ML_N + 5u] : 0u);   /* (2.7) FX CH */
        song.g[G_FXCH] = midi_set[6];
        midi_set[7] = (uint8_t)(b[2u * ML_N + 6u] & 1u);             /* (2.7) DR MAP */
        midi_set[9] = (uint8_t)((b[2u * ML_N + 6u] >> 1) & 1u);      /* (2.7) CLK OUT */
        flt_reso = (uint8_t)((b[2u * ML_N + 6u] >> 2) & 15u);        /* (2.7.2) FILTER RESO (bits 2..5); older: 0 */
        if (flt_reso > 10u)
            flt_reso = 10u;
        song.g[G_DRMAP] = midi_set[7];
        song.g[G_CLKOUT] = midi_set[9];
        midi_set[8] = (uint8_t)(b[2u * ML_N + 7u] <= 16u ? b[2u * ML_N + 7u] : 0u);   /* (2.7) REMOTE */
        song.g[G_RMCH] = midi_set[8];
#if BOARD_SMK37
        /* earlier SMK-37 builds' BEND UP / DOWN, LIMITER | KNOB LAYOUT: for smkset_boot, while there is no OBJ_SMKSET */
        smkset_old_ml[0] = b[2u * ML_N + 5u], smkset_old_ml[1] = b[2u * ML_N + 6u], smkset_old_ml[2] = b[2u * ML_N + 7u];
        smkset_old_have = 1;
#endif
    }
    fm1_irq_on();
}
UI_SMALL static int settings_write(const persist_t *p)
{
    uint8_t mp[MIDI_PART];
    int rc;
    if (!dsu_valid(&dsu))
        dsu_defaults();
    midi_part_fill(mp);
    /* the third part only when it is not the default: without, the object is exactly 2.5's (2.5 reads it whole, SYN
     * kits included; with it, it takes the object for one without them). 2.7: the theme in the side record */
    side_fill(&side_out);
    st_side = &side_out;
    st_side_len = sizeof side_out;
    rc = st_save3(OBJ_SETTINGS, p, sizeof *p, &dsu, sizeof dsu, mp, midi_part_default(mp) ? 0u : sizeof mp);
    st_side = 0;
    if (rc)
        return -1;
    dsu_dirty = 0;
    fav_dirty = 0;
    memcpy(midi_saved, mp, sizeof midi_saved);
    return 0;
}
static void dsu_boot(void)                          /* the SYN kits (and the MIDI part) from the settings object, else */
{                                                   /* the defaults */
    st_hdr_t h;
    uint32_t len = sizeof(persist_t) + sizeof(dsu_bank_t), k;
    dsu_defaults();
    for (k = 0; k < ML_N; k++)
        ml_tab[k] = 0;
    if (st_current(OBJ_SETTINGS, &h) >= 0 &&
        (h.len == len || h.len == len + 2u * ML_N || h.len == len + 2u * ML_N + 4u || h.len == len + MIDI_PART) &&
        dsu_valid((const dsu_bank_t *)(st_buf + sizeof(persist_t)))) {
        memcpy(&dsu, st_buf + sizeof(persist_t), sizeof dsu);
        for (k = 0; k < DSU_N; k++)
            dsu_fix_kit(&dsu.k[k]);
        if (h.len > len)
            midi_part_read(st_buf + len, h.len - len);
        drch_seed = h.len == len;
    }
    midi_part_fill(midi_saved);
    dsu_dirty = 0;
}
#endif

UI_SMALL static void persist_fill(persist_t *p)              /* the settings as they are now */
{
    memset(p, 0, sizeof *p);
    p->magic = PERSIST_MAGIC;
    p->palette = settings.palette;
    p->lowcut = settings.lowcut;
    p->zoom = settings.zoom;
    p->panel = panel;
    p->lights = lights_word();
#if FELUCCA_ARRANGER
    p->arrangement = arrangement;
#endif
}

UI_SMALL static void settings_save(void)
{
#if SMK_MESH_BUILD
    return;                                        /* (Mesh: in its own settings, mesh_store.c) */
#endif
#if FELUCCA_FLASH
    persist_t p;
    if (!flash_ok)
        return;
    persist_fill(&p);
#if BOARD_SMK37
    wcal_save();
    daw_save();
    smkset_save();
    VOCSET_SAVE();
#endif
    {
        uint8_t mp[MIDI_PART];
        midi_part_fill(mp);
        if (!memcmp(&p, &persist_saved, sizeof p) && !memcmp(mp, midi_saved, sizeof mp) && !fav_dirty)
            return;                                /* unchanged: no erase cycle */
    }
    if (settings_write(&p) == 0)
        persist_saved = p;
#endif
}

#if FELUCCA_FLASH
_Static_assert(sizeof(project_t) <= ST_PAYLOAD_MAX, "project does not fit one flash sector");

/* ---- backup restore (editor.c BK_PUT): each object checked as a load checks it, then written through the
 * same A/B commit as a save. rc: 0 ok, 2 not a valid object, 3 stop the song first, 4 flash */
UI_SMALL static int panel_valid(const panel_t *q)           /* a permutation of the buttons and of the knobs */
{
    uint32_t i, b = 0, e = 0;
    if (q->magic != PANEL_MAGIC)
        return 0;
    for (i = 0; i < NB; i++) {
        if (q->btn[i] >= 14u || (b >> q->btn[i]) & 1u)
            return 0;
        b |= 1u << q->btn[i];
    }
    for (i = 0; i < NE; i++) {
        if (q->enc[i] >= 7u || (e >> q->enc[i]) & 1u || (q->dir[i] != 1 && q->dir[i] != -1))
            return 0;
        e |= 1u << q->enc[i];
    }
    return 1;
}

UI_SMALL static uint32_t settings_restore(const void *raw, uint32_t n)
{
    persist_t p;
    if (n != sizeof p && n != PERSIST_SIZE_V22)
        return 2;
    memset(&p, 0, sizeof p);
    memcpy(&p, raw, n);
    if (p.magic != PERSIST_MAGIC || p.palette >= NPALETTES || p.lowcut > 1u || p.zoom > 1u || !panel_valid(&p.panel))
        return 2;
#if FELUCCA_ARRANGER
    if (!arr_valid(&p.arrangement, 15u))
        return 2;
    if ((song.playing || transport_req) && memcmp(&p.arrangement, &arrangement, sizeof arrangement))
        return 3;                                    /* SLOOP 2.5: a new song order only when stopped (as on the SONG screen) */
#endif
    if (!flash_ok || settings_write(&p))
        return 4;
    persist_saved = p;
    settings.palette = p.palette;
    settings.lowcut = p.lowcut;
    settings.zoom = p.zoom;
    panel = p.panel;
#if FELUCCA_ARRANGER
    arrangement = p.arrangement;
#endif
    lights_from_word(p.lights);
    song.g[G_SYNC] = (int16_t)lights_sync;
    song.g[G_MIDI] = (int16_t)lights_mout;
    song.g[G_ROUTE] = (int16_t)lights_min;
    palette_set(settings.palette);
    fx_lowcut = (uint8_t)(settings.lowcut != 0);
    ui.force = 1;
    return 0;
}

/* slot 0..3 (n 0: empty), or 4: the working project (loaded now) */
UI_SMALL static uint32_t project_restore(uint32_t slot, const void *raw, uint32_t n)
{
    if (song.playing || transport_req)
        return 3;
    if (slot < 4u && !n) {
        if (!flash_ok || st_save(OBJ_PROJECT0 + slot, raw, 0))
            return 4;
        memset(&proj_slot[slot], 0, sizeof proj_slot[slot]);
        sec_dirty &= (uint8_t)~(1u << slot);
        VOCSET_DROP(slot);
        return 0;
    }
    if (!proj_import(&autosave_buf, raw, (int)n))
        return 2;
    if (slot == 4u) {
        project_apply(&autosave_buf);
        return 0;
    }
    if (!flash_ok || st_save(OBJ_PROJECT0 + slot, &autosave_buf, sizeof autosave_buf))
        return 4;
    memcpy(&proj_slot[slot], &autosave_buf, sizeof proj_slot[slot]);
    sec_dirty &= (uint8_t)~(1u << slot);
    VOCSET_DROP(slot);                                  /* (the editor's project: no vocoder settings) */
    return 0;
}
#endif
#if FELUCCA_ARRANGER
UI_SMALL static void arrangement_save(void)
{
    if (song.playing || transport_req) { ui_message("STOP BEFORE SAVE"); return; }
    settings_save();
#if FELUCCA_FLASH
    if (flash_ok) {
        ui_message(memcmp(&persist_saved.arrangement, &arrangement, sizeof arrangement) ? "SAVE ERROR" : "SONG SAVED");
        return;
    }
#endif
    ui_message("SONG IN RAM ONLY");
}

/* ---- live sections (SAVE + key, ui_layers.c). A section is a project slot (A..D = 1..4): stored into RAM
 * at once (playing too), written to flash once the transport is stopped and nothing sounds (an erase
 * stops the audio for ~50 ms); a song recorded with SONG REC is saved the same way. */
UI_SMALL static void section_store(uint32_t s)
{
    s &= 3u;
    fm1_irq_off();                                      /* (the audio ISR may be applying a section) */
    proj_capture(&proj_slot[s]);
    live_sec = (int8_t)s;
    fm1_irq_on();
    sec_dirty |= (uint8_t)(1u << s);
}
UI_SMALL static void section_load(uint32_t s)                    /* stopped: the section is the loop now */
{
    s &= 3u;
    project_apply(&proj_slot[s]);
    live_sec = (int8_t)s;
}
UI_SMALL static void sections_write(void)                        /* the dirty sections and song into flash */
{
    uint32_t i;
#if FELUCCA_FLASH
    if (flash_ok)
        for (i = 0; i < 4u; i++)
            if (((sec_dirty >> i) & 1u) && st_save(OBJ_PROJECT0 + i, &proj_slot[i], sizeof proj_slot[i]) == 0)
                sec_dirty &= (uint8_t)~(1u << i);       /* (a failed write stays dirty: tried again later) */
    if (flash_ok)
        VOCSET_SAVE();                                  /* (the sections' vocoder settings) */
    if (!flash_ok)
#endif
        sec_dirty = 0;
    (void)i;
    if (song_dirty || fav_dirty) {                      /* (2.7: the favourites too) */
        song_dirty = 0;
        settings_save();
    }
}
/* before an intentional reset (an update, UPDATE MODE, UBOOT from the host): the audio is stopped, so
 * whatever is only in RAM goes to flash now: the live sections, the song, the working project */
UI_SMALL static void persist_flush_now(void)
{
    sections_write();
#if FELUCCA_FLASH
    if (flash_ok && !arrangement_clock.running) {     /* (a song playing: the tracks hold a section) */
        proj_capture(&autosave_buf);
        if (autosave_buf.sum != autosave_hash && st_save(OBJ_AUTOSAVE, &autosave_buf, sizeof autosave_buf) == 0)
            autosave_hash = autosave_buf.sum;
    }
#endif
}
UI_SMALL static void sections_flush(void)                        /* main loop */
{
    static uint32_t tried;
    if (srec_done) {
        song_dirty = srec_done != 0xFFu;
        if (song_dirty) {
            char b[8];
            fmt_int(b, srec_done);
            ui_say("SONG PARTS ", b);
        } else {
            ui_message("NO SONG");
        }
        srec_done = 0;
    }
    if ((uint32_t)song.g[G_SYNC] != lights_sync) {      /* GLO > SYSTEM > SYNC: kept with the settings */
        lights_sync = (uint8_t)song.g[G_SYNC];
        settings_later = 1;
    }
    if ((uint32_t)(song.g[G_MIDI] != 0) != lights_mout) {   /* GLO > SYSTEM > MIDI: the same */
        lights_mout = (uint8_t)(song.g[G_MIDI] != 0);
        settings_later = 1;
    }
    if ((uint32_t)song.g[G_ROUTE] != lights_min) {        /* GLO > SYSTEM > IN: the same (2.6: CH n too) */
        lights_min = (uint8_t)song.g[G_ROUTE];
        settings_later = 1;
    }
    {   /* 2.6: GLO > MIDI (CH1 CH2 CH3 OTHER) and GLO > DRUMS > CH: the same */
        static const uint8_t gid[10] = {G_CH1, G_CH2, G_CH3, G_DRCH, G_CHOTH, G_BEND, G_FXCH, G_DRMAP, G_RMCH, G_CLKOUT};
        uint32_t k;
        for (k = 0; k < 10u; k++)
            if ((uint32_t)song.g[gid[k]] != midi_set[k]) {
                midi_set[k] = (uint8_t)song.g[gid[k]];
                settings_later = 1;
            }
        if ((uint32_t)song.g[G_FXFADE] != fxfade) {   /* (2.7.2) GLO > MASTER 2 > FADE: a setting of the FM-1 */
            fxfade = (uint8_t)song.g[G_FXFADE];
            settings_later = 1;
        }
    }
#if BOARD_SMK37
    {   /* the punch's page 2 (BEAT REPEAT's settings, the stems punched, PUNCH 2) and LANE IN: kept as GLO's are, saved
         * once stopped and quiet (smkset, vocset: settings_save). Not the latches or MUTE (a performance's) */
        static uint32_t seen;
        uint32_t h = 2166136261u, k, i;
        for (k = 0; k < NTRK; k++)
            for (i = 0; i < BR_NS; i++)
                h = (h ^ br_s[k][i]) * 16777619u;
        h = (h ^ tp_sel) * 16777619u, h = (h ^ br_trip) * 16777619u, h = (h ^ br_var) * 16777619u;
        h = (h ^ stem_lv) * 16777619u;
#if SMK_HARM_BUILD
        for (k = 1; k < 4u; k++)
            h = (h ^ (uint32_t)hm_lin[k]) * 16777619u;
#endif
        if (seen && h != seen)
            settings_later = 1;
        seen = h;
    }
#endif
    if (settings_later) {                               /* the menu closed while playing */
        settings_later = 0;
        song_dirty = 1;                                 /* (settings_save when quiet, with the song) */
    }
    if ((!sec_dirty && !song_dirty) || song.playing || transport_req || !audio_quiet() || fm1_ms - ui_input_ms < 1500u ||
        fm1_ms - tried < 5000u)
        return;
    tried = fm1_ms;                                     /* (a failed write: again in 5 s, not every frame) */
    sections_write();
    if (sec_dirty)
        ui_message("SAVE ERROR: RETRYING");
}
#endif
#endif /* PROJ_HOST */
