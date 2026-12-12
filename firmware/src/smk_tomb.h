/* SPDX-License-Identifier: GPL-3.0-only */
/* TOMB: balls bouncing inside a spinning polygon; each wall hit is a note (the arp's MODE TOMB, seq.c).
 * In the spirit of a "tombola" sequencer: hold a chord, the balls play it as they bounce.
 *
 * Only the physics lives here: no UI, no sequencer, no allocation, integers only (the firmware has no float), so the
 * host test (tests/tomb_sim.c) runs exactly this code. One step per control tick (CTL samples, 1378 Hz at 44.1 kHz).
 *
 * 32-bit target (pi32v2): 64-bit multiplies only, every divide in 32 bits (the pi32v2 link has no 64-bit divide,
 * signed or not: smk_cem.h); tests/tomb_sim.c compiles this file for the target and fails on any __*divdi3 / moddi3.
 * The double constants below (TOMB_PS...) fold at compile time, as smk_cem.h's.
 *
 * Units: positions and velocities in Q24 (1.0 = the largest shape's circumradius; velocity per tick). The shape's
 * vertex k sits at angle theta + k * turn / sides, wall k runs from vertex k to k + 1, its outward normal at
 * theta + (2k + 1) * turn / (2 sides). Gravity pulls towards -y (down on the screen).
 *
 * The settings (tomb_cfg_t), each as the knob gives it:
 *   spin     -64..63   turns a second = spin / 64 (left: counter-clockwise)
 *   gravity    0..127  0 .. 12 units/s^2: 0 billiards, all over; up: the balls tumble along the bottom, hits there
 *   bounce     0..127  a hit sends the ball back at 0.40 .. 1.00 of its speed into the wall, and keeps 0.70 .. 1.00
 *                      of its speed along it (a rougher wall): 127 the balls go on for ever; lower, each chord dies
 *                      away (with SPIN the walls keep throwing it: it thins out to a soft, sparse hit or two)
 *   size       0..127  circumradius 0.35 .. 1.0: smaller, more hits a second
 *   sides      3..8    the shape (AUTO is the caller's: tomb_auto_sides)
 * A hit's velocity follows the speed it hits with. A hit softer than TOMB_V_HUSH is silent (a ball resting on the
 * floor under gravity does not buzz); each ball sounds at most once in TOMB_DEBOUNCE ticks. */
#pragma once
#include <stdint.h>

#ifndef TOMB_SINE
#define TOMB_SINE SINE                  /* int16_t[1025], Q15, 1024 a turn (build/gen/felucca_tables.h) */
#endif
#ifndef TOMB_TICK_HZ
#define TOMB_TICK_HZ 1378               /* FS / CTL: 44100 / 32 */
#endif

#define TOMB_MAXB 8                     /* balls (RAM: 20 B each) */
#define TOMB_MAXHIT 8                   /* hits one step can report */
#define TOMB_ONE (1 << 24)
#define TOMB_PS(u) ((int32_t)((u) * (double)TOMB_ONE / TOMB_TICK_HZ))          /* units/s -> Q24 per tick */
#define TOMB_PS2(u) ((int32_t)((u) * (double)TOMB_ONE / TOMB_TICK_HZ / TOMB_TICK_HZ))
#define TOMB_V_LAUNCH TOMB_PS(1.6)      /* a new chord's balls */
#define TOMB_V_MAX TOMB_PS(4.0)         /* the spinning walls add energy: capped here */
#define TOMB_V_HUSH TOMB_PS(0.2)        /* a softer hit is silent (velocity ~44: a faint tap) */
#define TOMB_V_DEAD TOMB_V_HUSH         /* without spin or gravity a ball this slow could never sound again: it stops */
#define TOMB_R_BALL (TOMB_ONE / 25)     /* ball radius 0.04 */
#define TOMB_DEBOUNCE 30                /* ticks (~22 ms) between two sounding hits of one ball */
#define TOMB_DTH ((int32_t)(2147483648.0 / 32 / TOMB_TICK_HZ))   /* SPIN 1 (1/64 turn a second): angle per tick */
#define TOMB_G_MAX TOMB_PS2(12.0)       /* GRAVITY 127: 12 units/s^2 */

typedef struct {
    int32_t x, y, vx, vy;               /* Q24 */
    uint16_t quiet;                     /* ticks since it last sounded (saturating) */
    uint8_t wall;                       /* the wall it last sounded on */
    uint8_t live;                       /* 0: stopped (no gravity, too slow) */
} tomb_ball_t;

typedef struct {
    uint32_t theta;                     /* the shape's angle, a turn = 2^32 */
    uint32_t seed;                      /* xorshift: the launches */
    uint8_t nballs;
    tomb_ball_t b[TOMB_MAXB];
} tomb_t;

typedef struct {
    int8_t spin;
    uint8_t gravity, bounce, size, sides;
} tomb_cfg_t;

typedef struct {
    uint8_t ball, wall, vel;            /* vel 1..127 */
} tomb_hit_t;

static uint32_t tomb_rng(tomb_t *t)
{
    uint32_t s = t->seed ? t->seed : 0x2545F491u;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return t->seed = s;
}

/* sine / cosine of a 2^32-a-turn angle, Q15, the table interpolated */
static int32_t tomb_sin(uint32_t a)
{
    uint32_t i = a >> 22, f = (a >> 6) & 0xFFFFu;
    int32_t s0 = TOMB_SINE[i], s1 = TOMB_SINE[i + 1u];
    return s0 + (int32_t)(((int64_t)(s1 - s0) * (int32_t)f) >> 16);
}
static int32_t tomb_cos(uint32_t a) { return tomb_sin(a + 0x40000000u); }

/* AUTO: one wall per held note, 3 (a triangle) to 8 */
static uint32_t tomb_auto_sides(uint32_t notes) { return notes < 3u ? 3u : notes > 8u ? 8u : notes; }

static int32_t tomb_radius(const tomb_cfg_t *c)                          /* the circumradius, Q24 */
{
    return TOMB_ONE / 100 * 35 + (TOMB_ONE / 100 * 65) * (int32_t)c->size / 127;   /* (fits: 167772 * 65 * 127) */
}

static void tomb_spawn(tomb_t *t, tomb_ball_t *b)                      /* near the centre, a random direction */
{
    uint32_t a = tomb_rng(t), r = tomb_rng(t) % (uint32_t)(TOMB_ONE / 5), d = tomb_rng(t);
    int32_t v = TOMB_V_LAUNCH - TOMB_V_LAUNCH / 5 + (int32_t)(tomb_rng(t) % (uint32_t)(2 * TOMB_V_LAUNCH / 5));
    b->x = (int32_t)(((int64_t)tomb_cos(a) * (int32_t)r) >> 15);
    b->y = (int32_t)(((int64_t)tomb_sin(a) * (int32_t)r) >> 15);
    b->vx = (int32_t)(((int64_t)tomb_cos(d) * v) >> 15);
    b->vy = (int32_t)(((int64_t)tomb_sin(d) * v) >> 15);
    b->quiet = TOMB_DEBOUNCE;
    b->wall = 0xFFu;
    b->live = 1;
}

/* a new chord: n balls from the centre */
static void tomb_launch(tomb_t *t, uint32_t n)
{
    uint32_t i;
    t->nballs = (uint8_t)(n > TOMB_MAXB ? TOMB_MAXB : n);
    for (i = 0; i < t->nballs; i++)
        tomb_spawn(t, &t->b[i]);
}

/* the chord changed while held: the balls there go on, new ones join from the centre, the last ones leave */
static void tomb_set_balls(tomb_t *t, uint32_t n)
{
    uint32_t i;
    if (n > TOMB_MAXB)
        n = TOMB_MAXB;
    for (i = t->nballs; i < n; i++)
        tomb_spawn(t, &t->b[i]);
    t->nballs = (uint8_t)n;
}

/* one control tick: the shape turns, the balls fly, fall and bounce. The sounding hits go to hit[] (at most
 * TOMB_MAXHIT), their count returned */
static uint32_t tomb_step(tomb_t *t, const tomb_cfg_t *c, tomb_hit_t *hit)
{
    uint32_t n = c->sides < 3u ? 3u : c->sides > 8u ? 8u : c->sides, k, i, nh = 0;
    int32_t ux[8], uy[8];
    int32_t R = tomb_radius(c), Rb = R - TOMB_R_BALL;
    /* the apothem less the ball: cos(half a wall's angle) of the circumradius */
    uint32_t half = 0x80000000u / n;                                     /* half a wall's angle: turn / (2 sides) */
    int32_t dth = c->spin * TOMB_DTH;                                    /* spin/64 turns a second */
    int32_t w = (int32_t)(((int64_t)dth * 1608) >> 16);   /* rad per tick, Q24: dth * 2 pi / 2^32 * 2^24 */
    int32_t g = TOMB_G_MAX * (int32_t)c->gravity / 127;
    int32_t e = 13108 + 19660 * (int32_t)c->bounce / 127;              /* Q15: 0.40 .. 1.0 (32768: no loss) */
    int32_t ft = (32768 + e) >> 1;                                       /* the sliding part kept: 0.70 .. 1.0 */
    int32_t a = (int32_t)(((int64_t)tomb_cos(half) * R) >> 15) - TOMB_R_BALL;
    t->theta += (uint32_t)dth;
    for (k = 0; k < n; k++) {
        uint32_t ph = t->theta + (2u * k + 1u) * half;
        ux[k] = tomb_cos(ph);
        uy[k] = tomb_sin(ph);
    }
    for (i = 0; i < t->nballs; i++) {
        tomb_ball_t *b = &t->b[i];
        int32_t best = 0;
        int64_t v2;
        if (b->quiet < 0xFFFFu)
            b->quiet++;
        if (!b->live && !g)
            continue;
        b->live = 1;
        b->vy -= g;
        b->x += b->vx;
        b->y += b->vy;
        for (k = 0; k < n; k++) {
            int32_t d = (int32_t)(((int64_t)b->x * ux[k] + (int64_t)b->y * uy[k]) >> 15);
            int32_t wx, wy, rx, ry, vn, tx, ty, en;
            if (d <= a)
                continue;
            b->x -= (int32_t)(((int64_t)(d - a) * ux[k]) >> 15);         /* back inside */
            b->y -= (int32_t)(((int64_t)(d - a) * uy[k]) >> 15);
            wx = (int32_t)(-((int64_t)w * b->y) >> 24);                  /* the wall's own velocity there */
            wy = (int32_t)(((int64_t)w * b->x) >> 24);
            rx = b->vx - wx;                                             /* the ball as the wall sees it */
            ry = b->vy - wy;
            vn = (int32_t)(((int64_t)rx * ux[k] + (int64_t)ry * uy[k]) >> 15);
            if (vn <= 0)
                continue;                                                /* (already leaving it) */
            /* off the wall: the normal part back at BOUNCE (e), the sliding part kept at (1 + e) / 2 (BOUNCE 127 a
             * smooth wall, lower a rougher one: a chord dies away instead of sliding round the walls for ever) */
            tx = rx - (int32_t)(((int64_t)vn * ux[k]) >> 15);
            ty = ry - (int32_t)(((int64_t)vn * uy[k]) >> 15);
            en = (int32_t)(((int64_t)e * vn) >> 15);
            b->vx = wx + (int32_t)(((int64_t)tx * ft) >> 15) - (int32_t)(((int64_t)en * ux[k]) >> 15);
            b->vy = wy + (int32_t)(((int64_t)ty * ft) >> 15) - (int32_t)(((int64_t)en * uy[k]) >> 15);
            if (vn > best && vn >= TOMB_V_HUSH && b->quiet >= TOMB_DEBOUNCE) {
                best = vn;
                b->wall = (uint8_t)k;
            }
        }
        {   /* a corner (two walls in one tick) can leave a ball outside the circumcircle's ball: back in */
            int64_t r2 = (int64_t)b->x * b->x + (int64_t)b->y * b->y, m = (int64_t)Rb * Rb;
            if (r2 > m) {
                b->x -= b->x >> 4;
                b->y -= b->y >> 4;
            }
        }
        v2 = (int64_t)b->vx * b->vx + (int64_t)b->vy * b->vy;
        if (v2 > (int64_t)TOMB_V_MAX * TOMB_V_MAX) {     /* the spinning corners throw hard (6 units/s at full SPIN):
                                                          * back to the cap, the speed as max + 3/8 min (-3 .. +7 %),
                                                          * the ratio in a 32-bit divide */
            uint32_t ax = (uint32_t)(b->vx < 0 ? -b->vx : b->vx), ay = (uint32_t)(b->vy < 0 ? -b->vy : b->vy);
            uint32_t mag = ax > ay ? ax + (ay * 3u >> 3) : ay + (ax * 3u >> 3);
            if (mag > (uint32_t)TOMB_V_MAX) {
                int32_t r = (int32_t)(((uint32_t)TOMB_V_MAX << 15) / mag);
                b->vx = (int32_t)(((int64_t)b->vx * r) >> 15);
                b->vy = (int32_t)(((int64_t)b->vy * r) >> 15);
            }
        } else if (!g && !c->spin && v2 < (int64_t)TOMB_V_DEAD * TOMB_V_DEAD) {
            b->vx = b->vy = 0;
            b->live = 0;                                                 /* died away: silent until a new chord */
        }
        if (best && nh < TOMB_MAXHIT) {
            int32_t vel = 40 + 87 * (best > 2 * TOMB_V_MAX ? 2 * TOMB_V_MAX : best) / TOMB_V_MAX;
            hit[nh].ball = (uint8_t)i;
            hit[nh].wall = b->wall;
            hit[nh].vel = (uint8_t)(vel > 127 ? 127 : vel);
            nh++;
            b->quiet = 0;
        }
    }
    return nh;
}

/* which note a hit plays: NOTES = BALL, ball i plays note i (balls per note: BALLS, round the list);
 * NOTES = WALL, wall k plays note k (round the list). An index into the caller's note list of len notes */
static uint32_t tomb_note_index(const tomb_hit_t *h, uint32_t by_wall, uint32_t len)
{
    return len ? (by_wall ? h->wall : h->ball) % len : 0u;
}
