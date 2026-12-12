/* SPDX-License-Identifier: GPL-3.0-only */
/* TOMB (firmware/src/smk_tomb.h) on the host: the firmware's own physics, run tick by tick as the arp will run it,
 * checked, and heard.
 *   checks   the balls never leave the shape (every shape 3..8, spin, gravity, size, at the extremes); the same seed
 *            the same hits; BOUNCE 127 without spin or gravity keeps the energy; a low BOUNCE dies away to silence;
 *            gravity puts the hits on the bottom wall; the speed stays under its cap; GRID lands every note on the grid
 *   hears    a few scenes to DIR/<scene>.wav (a preview bell and a small reverb here: not the firmware's sound) and
 *            DIR/<scene>.svg (the shape, the balls' traces for the first seconds, the hits coloured by note)
 *   tests/tomb_sim.sh [DIR]   (default build/tomb; it also checks the target build: tests/tomb_target.c) */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "felucca_tables.h"
#include "../firmware/src/smk_tomb.h"

static int fails;
static void check(const char *what, int ok)
{
    printf("tomb: %-96s %s\n", what, ok ? "ok" : "FAIL");
    fails += !ok;
}

#define TICK_S (1.0 / TOMB_TICK_HZ)
static const double Q = TOMB_ONE;

/* the geometry in double, from the state, for the checks: how far outside its shape (in R) a ball is */
static double outside(const tomb_t *t, const tomb_cfg_t *c, uint32_t i)
{
    uint32_t n = c->sides, k;
    double R = tomb_radius(c) / Q, th = t->theta / 4294967296.0 * 2 * M_PI, a = R * cos(M_PI / n), worst = -1e9;
    for (k = 0; k < n; k++) {
        double ph = th + (2.0 * k + 1) * M_PI / n, d = t->b[i].x / Q * cos(ph) + t->b[i].y / Q * sin(ph);
        if (d - a > worst)
            worst = d - a;
    }
    return worst / R;
}

/* ------------------------------------------------------------------ a scene --- */
typedef struct {
    const char *name, *about;
    tomb_cfg_t c;
    uint8_t auto_sides, by_wall, per_note;  /* SHAPE AUTO; NOTES WALL; BALLS (BALL: per note, WALL: in all) */
    uint8_t grid;                           /* 0 FREE, else notes on the 1/grid of a bar */
    uint8_t length;                         /* LENGTH 0..127 */
    double secs, relaunch;                  /* relaunch: a new chord every so many seconds (0: once) */
    int notes[8], nnotes;
} scene_t;

typedef struct { double at; int note, vel, ball, wall; double x, y; } ev_t;
#define MAXEV 20000
static ev_t ev[MAXEV];
static int nev;

typedef struct {
    double worst_out, vmax;
    unsigned wall_hits[8];
    unsigned long long hash;
} stats_t;

/* the traces for the picture, one per ball, in the shape's own frame (turned back by its angle: the walls stand
 * still, so each hit lands on the wall it struck) */
#define MAXTR 2000
static float trx[TOMB_MAXB][MAXTR], tryy[TOMB_MAXB][MAXTR];
static int ntr[TOMB_MAXB];
static void to_shape(const tomb_t *t, double x, double y, double *ox, double *oy)
{
    double th = t->theta / 4294967296.0 * 2 * M_PI;
    *ox = x * cos(th) + y * sin(th);
    *oy = -x * sin(th) + y * cos(th);
}

#define BPM 90.0
/* LENGTH: 20 ms .. 2 s, exponential (FREE and GRID alike) */
static double note_len(int length) { return 0.02 * pow(100.0, length / 127.0); }

static uint32_t balls_for(const scene_t *s) { return s->by_wall ? s->per_note : (uint32_t)(s->nnotes * s->per_note); }

static void run(const scene_t *s, stats_t *st, double trace_secs)
{
    tomb_t t;
    tomb_cfg_t c = s->c;
    tomb_hit_t h[TOMB_MAXHIT];
    uint32_t tick, nt = (uint32_t)(s->secs * TOMB_TICK_HZ), i;
    double next_launch = s->relaunch, grid_s = s->grid ? 240.0 / BPM / s->grid : 0;
    int pend[8], npend = 0, pvel[8], pball[8], pwall[8];
    double ppx[8], ppy[8];
    memset(&t, 0, sizeof t);
    memset(st, 0, sizeof *st);
    st->worst_out = -1;
    t.seed = 12345u;
    memset(ntr, 0, sizeof ntr);
    if (s->auto_sides)
        c.sides = (uint8_t)tomb_auto_sides((uint32_t)s->nnotes);
    tomb_launch(&t, balls_for(s));
    nev = 0;
    for (tick = 0; tick < nt; tick++) {
        double now = tick * TICK_S;
        uint32_t nh;
        if (s->relaunch && now >= next_launch) {
            tomb_launch(&t, balls_for(s));
            next_launch += s->relaunch;
        }
        nh = tomb_step(&t, &c, h);
        for (i = 0; i < t.nballs; i++) {
            double o = outside(&t, &c, i), v = hypot(t.b[i].vx, t.b[i].vy);
            if (o > st->worst_out)
                st->worst_out = o;
            if (v > st->vmax)
                st->vmax = v;
            if (now < trace_secs && tick % 4 == 0 && ntr[i] < MAXTR) {
                double ox, oy;
                to_shape(&t, t.b[i].x / Q, t.b[i].y / Q, &ox, &oy);
                trx[i][ntr[i]] = (float)ox;
                tryy[i][ntr[i]++] = (float)oy;
            }
        }
        for (i = 0; i < nh; i++) {
            int note = s->notes[tomb_note_index(&h[i], s->by_wall, (uint32_t)s->nnotes)];
            st->wall_hits[h[i].wall & 7]++;
            st->hash = st->hash * 1000003u ^ (tick * 131u + h[i].ball * 17u + h[i].wall * 7u + h[i].vel);
            if (s->grid) {                  /* GRID: held for the next grid point, each note once there, 4 at most */
                int j, dup = 0;
                for (j = 0; j < npend; j++)
                    dup |= pend[j] == note;
                if (!dup && npend < 4) {
                    to_shape(&t, t.b[h[i].ball].x / Q, t.b[h[i].ball].y / Q, &ppx[npend], &ppy[npend]);
                    pend[npend] = note, pvel[npend] = h[i].vel, pball[npend] = h[i].ball, pwall[npend] = h[i].wall;
                    npend++;
                }
            } else if (nev < MAXEV) {
                double ox, oy;
                to_shape(&t, t.b[h[i].ball].x / Q, t.b[h[i].ball].y / Q, &ox, &oy);
                ev[nev++] = (ev_t){now, note, h[i].vel, h[i].ball, h[i].wall, ox, oy};
            }
        }
        if (s->grid && npend) {             /* the grid point inside this tick plays them */
            double g0 = floor(now / grid_s) * grid_s;
            if (g0 + grid_s <= now + TICK_S) {
                int j;
                for (j = 0; j < npend && nev < MAXEV; j++)
                    ev[nev++] = (ev_t){g0 + grid_s, pend[j], pvel[j], pball[j], pwall[j], ppx[j], ppy[j]};
                npend = 0;
            }
        }
    }
}

/* ------------------------------------------------------- the preview sound --- */
#define SR 44100
static void render_wav(const scene_t *s, const char *path)
{
    size_t n = (size_t)((s->secs + 4.0) * SR), i;
    float *L = calloc(n, sizeof *L), *Rr = calloc(n, sizeof *Rr);
    double len = note_len(s->length), peak = 0;
    int e;
    for (e = 0; e < nev; e++) {         /* a soft FM bell: 1:3.5, the index falling; its level by the hit's velocity */
        double f = 440.0 * pow(2.0, (ev[e].note - 69) / 12.0), amp = 0.12 * pow(ev[e].vel / 127.0, 1.5);
        double pan = s->by_wall ? (double)ev[e].wall / (s->c.sides > 1 ? s->c.sides - 1 : 1)
                                : (double)ev[e].ball / (balls_for(s) > 1 ? balls_for(s) - 1 : 1);
        size_t at = (size_t)(ev[e].at * SR), k, dur = (size_t)((len + 1.2) * SR);
        double gl = cos(pan * M_PI / 2) * 0.8 + 0.2, gr = sin(pan * M_PI / 2) * 0.8 + 0.2;
        for (k = 0; k < dur && at + k < n; k++) {
            double tt = (double)k / SR, env = tt < 0.004 ? tt / 0.004 : tt < len ? exp(-(tt - 0.004) * 1.5)
                        : exp(-(len - 0.004) * 1.5) * exp(-(tt - len) * 9.0);
            double idx = 2.2 * exp(-tt * 6.0), x = sin(2 * M_PI * f * tt + idx * sin(2 * M_PI * f * 3.5 * tt));
            L[at + k] += (float)(x * env * amp * gl);
            Rr[at + k] += (float)(x * env * amp * gr);
        }
    }
    {   /* a small Schroeder reverb, ~25 % wet: four combs, two allpasses each side */
        static const int CL[4] = {1557, 1617, 1491, 1422}, AL[2] = {225, 556};
        float *wet[2] = {calloc(n, sizeof(float)), calloc(n, sizeof(float))}, *in[2] = {L, Rr};
        int ch, j;
        for (ch = 0; ch < 2; ch++) {
            for (j = 0; j < 4; j++) {
                int d = CL[j] * 2 + ch * 23;
                float *b = calloc((size_t)d, sizeof *b), lp = 0;
                size_t p = 0;
                for (i = 0; i < n; i++) {
                    float y = b[p];
                    lp = y * 0.7f + lp * 0.3f;
                    b[p] = in[ch][i] + lp * 0.84f;
                    wet[ch][i] += y * 0.25f;
                    if (++p == (size_t)d)
                        p = 0;
                }
                free(b);
            }
            for (j = 0; j < 2; j++) {
                int d = AL[j] * 2 + ch * 11;
                float *b = calloc((size_t)d, sizeof *b);
                size_t p = 0;
                for (i = 0; i < n; i++) {
                    float bo = b[p], y = -wet[ch][i] + bo;
                    b[p] = wet[ch][i] + bo * 0.5f;
                    wet[ch][i] = y;
                    if (++p == (size_t)d)
                        p = 0;
                }
                free(b);
            }
        }
        for (i = 0; i < n; i++) {
            L[i] = L[i] * 0.8f + wet[0][i] * 0.35f;
            Rr[i] = Rr[i] * 0.8f + wet[1][i] * 0.35f;
            if (fabs(L[i]) > peak) peak = fabs(L[i]);
            if (fabs(Rr[i]) > peak) peak = fabs(Rr[i]);
        }
        free(wet[0]);
        free(wet[1]);
    }
    {
        FILE *f = fopen(path, "wb");
        uint32_t data = (uint32_t)(n * 4), u;
        uint16_t w;
        double gain = peak > 0.89 ? 0.89 / peak : 1.0;
        if (!f) { perror(path); exit(1); }
        fwrite("RIFF", 1, 4, f); u = 36 + data; fwrite(&u, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
        u = 16; fwrite(&u, 4, 1, f); w = 1; fwrite(&w, 2, 1, f); w = 2; fwrite(&w, 2, 1, f);
        u = SR; fwrite(&u, 4, 1, f); u = SR * 4; fwrite(&u, 4, 1, f); w = 4; fwrite(&w, 2, 1, f);
        w = 16; fwrite(&w, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
        for (i = 0; i < n; i++) {
            int16_t a = (int16_t)lrint(L[i] * gain * 32767), b = (int16_t)lrint(Rr[i] * gain * 32767);
            fwrite(&a, 2, 1, f);
            fwrite(&b, 2, 1, f);
        }
        fclose(f);
    }
    free(L);
    free(Rr);
}

/* ------------------------------------------------------------- the picture --- */
static void render_svg(const scene_t *s, const char *path, double trace_secs)
{
    static const char *COL[8] = {"#ff5a5f", "#ffb400", "#3ecf8e", "#4ea8ff", "#b18cff", "#ff7ad9", "#7ae0ff", "#f0f0f0"};
    FILE *f = fopen(path, "w");
    tomb_cfg_t c = s->c;
    double R, sc = 180;
    int i, b, j;
    if (s->auto_sides)
        c.sides = (uint8_t)tomb_auto_sides((uint32_t)s->nnotes);
    R = tomb_radius(&c) / Q;
    fprintf(f, "<svg xmlns='http://www.w3.org/2000/svg' viewBox='-200 -215 400 430' width='400' height='430'>"
               "<rect x='-200' y='-215' width='400' height='430' fill='#111'/>");
    fprintf(f, "<polygon fill='none' stroke='#666' stroke-width='4' points='");
    for (i = 0; i < c.sides; i++)
        fprintf(f, "%.1f,%.1f ", sc * R * cos(2 * M_PI * i / c.sides), -sc * R * sin(2 * M_PI * i / c.sides));
    fprintf(f, "'/>");
    for (b = 0; b < TOMB_MAXB; b++) {       /* the traces: one polyline per ball, in its note's colour */
        if (ntr[b] < 2)
            continue;
        fprintf(f, "<polyline fill='none' stroke-opacity='0.45' stroke-width='1' stroke='%s' points='",
                COL[s->by_wall ? b % 8 : (b % s->nnotes) % 8]);
        for (j = 0; j < ntr[b]; j++)
            fprintf(f, "%.1f,%.1f ", sc * trx[b][j], -sc * tryy[b][j]);
        fprintf(f, "'/>");
    }
    for (i = 0; i < nev && ev[i].at < trace_secs; i++) {   /* the hits, coloured by the note they played */
        int k;
        for (k = 0; k < s->nnotes && s->notes[k] != ev[i].note; k++)
            ;
        fprintf(f, "<circle cx='%.1f' cy='%.1f' r='%.1f' fill='%s'/>", sc * ev[i].x, -sc * ev[i].y,
                    1.5 + 3.0 * ev[i].vel / 127.0, COL[k % 8]);
    }
    fprintf(f, "<text x='-192' y='-198' fill='#eee' font-family='monospace' font-size='13'>%s</text>"
               "<text x='-192' y='-182' fill='#bbb' font-family='monospace' font-size='10'>%s</text>", s->name, s->about);
    fprintf(f, "<text x='-192' y='207' fill='#888' font-family='monospace' font-size='10'>first %.0f s, in the "
               "shape's frame; dots: hits%s</text></svg>\n", trace_secs,
            s->grid ? " (played on the grid)" : "");
    fclose(f);
}

/* ------------------------------------------------------------------ main --- */
#define C4 60
static const scene_t SCENES[] = {
    {"billiards", "BALL, no spin, no gravity, BOUNCE 127",
     {0, 0, 127, 100, 0}, 1, 0, 1, 0, 70, 20, 0, {C4, C4 + 4, C4 + 7, C4 + 11}, 4},
    {"spin", "BALL, SPIN 24: the walls throw the balls",
     {24, 0, 127, 100, 0}, 1, 0, 1, 0, 70, 20, 0, {C4, C4 + 4, C4 + 7, C4 + 11}, 4},
    {"tumble", "hexagon, GRAVITY 90, SPIN 12, 2 balls a note",
     {12, 90, 127, 110, 6}, 0, 0, 2, 0, 50, 20, 0, {57, 60, 64}, 3},
    {"fade", "WALL, pentagon (AUTO), BOUNCE 70: each chord dies away",
     {8, 0, 70, 90, 0}, 1, 1, 3, 0, 95, 24, 8, {C4, C4 + 2, C4 + 4, C4 + 7, C4 + 9}, 5},
    {"wallhex", "WALL, a triad on a hexagon: the chord twice round",
     {-16, 40, 127, 80, 6}, 0, 1, 4, 0, 80, 20, 0, {C4, C4 + 3, C4 + 7}, 3},
    {"grid", "tumble on the 1/16 grid (90 BPM)",
     {12, 90, 127, 110, 6}, 0, 0, 2, 16, 50, 20, 0, {57, 60, 64}, 3},
    {"drone", "ambient: SIZE 127, SPIN 4, GRAVITY 10, BOUNCE 110, long notes",
     {4, 10, 110, 127, 0}, 1, 1, 2, 0, 120, 40, 0, {48, 55, 62, 64, 71, 76}, 6},
};

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "build/tomb";
    char p2[512], p3[512];
    stats_t st, st2;
    size_t si;
    for (si = 0; si < sizeof SCENES / sizeof *SCENES; si++) {
        const scene_t *s = &SCENES[si];
        int w, top = 0;
        snprintf(p2, sizeof p2, "%s/%s.svg", dir, s->name);
        snprintf(p3, sizeof p3, "%s/%s.wav", dir, s->name);
        run(s, &st, 4.0);
        render_svg(s, p2, 4.0);
        render_wav(s, p3);
        for (w = 1; w < 8; w++)
            if (st.wall_hits[w] > st.wall_hits[top])
                top = w;
        printf("tomb: scene %-9s %5d notes, %5.1f a second, deepest %+.4f R, vmax %.2f/s, busiest wall %d\n", s->name,
               nev, nev / s->secs, st.worst_out, st.vmax / Q * TOMB_TICK_HZ, top);
        if (s->grid) {
            int e, on = 1;
            double g = 240.0 / BPM / s->grid;
            for (e = 0; e < nev; e++)
                on &= fabs(ev[e].at / g - floor(ev[e].at / g + 0.5)) < 1e-6;
            check("GRID: every note on the 1/16 grid", on && nev > 0);
        }
    }

    {   /* the balls never leave the shape: every shape, the extremes of every setting */
        static const int8_t SPIN[] = {-64, -20, 0, 20, 63};
        static const uint8_t G[] = {0, 127}, SIZE[] = {0, 127}, B[] = {0, 127};
        double worst = -1, vmax = 0;
        int sides, a, b, c, d, silent = 0;
        for (sides = 3; sides <= 8; sides++)
            for (a = 0; a < 5; a++)
                for (b = 0; b < 2; b++)
                    for (c = 0; c < 2; c++)
                        for (d = 0; d < 2; d++) {
                            scene_t s = {"sweep", "", {SPIN[a], G[b], B[d], SIZE[c], (uint8_t)sides}, 0, 0, 8, 0, 60,
                                         15, 0, {60}, 1};
                            run(&s, &st, 0);
                            if (st.worst_out > worst)
                                worst = st.worst_out;
                            if (st.vmax > vmax)
                                vmax = st.vmax;
                            silent += B[d] == 127 && nev == 0;
                        }
        printf("tomb: sweep: deepest %+.4f R outside a wall, fastest %.2f units/s (cap %.1f)\n", worst,
               vmax / Q * TOMB_TICK_HZ, TOMB_V_MAX / Q * TOMB_TICK_HZ);
        check("the balls stay inside: 3..8 sides x SPIN x GRAVITY x SIZE x BOUNCE, 8 balls, 15 s each", worst < 0.002);
        check("the speed stays under its cap (+5 %): the spinning walls add energy", vmax < TOMB_V_MAX * 1.05);
        check("BOUNCE 127 always plays (no setting goes silent)", silent == 0);
    }
    {   /* the same seed, the same hits */
        run(&SCENES[2], &st, 0);
        run(&SCENES[2], &st2, 0);
        check("deterministic: the same seed, the same hits", st.hash == st2.hash && st.hash != 0);
    }
    {   /* BOUNCE 127, no spin, no gravity: the energy kept (60 s) */
        scene_t s = {"keep", "", {0, 0, 127, 64, 5}, 0, 0, 4, 0, 60, 60, 0, {60}, 1};
        tomb_t t;
        tomb_hit_t h[TOMB_MAXHIT];
        double e0 = 0, e1 = 0;
        uint32_t k, i;
        memset(&t, 0, sizeof t);
        t.seed = 777u;
        tomb_launch(&t, 4);
        for (i = 0; i < t.nballs; i++)
            e0 += (double)t.b[i].vx * t.b[i].vx + (double)t.b[i].vy * t.b[i].vy;
        for (k = 0; k < 60u * TOMB_TICK_HZ; k++)
            tomb_step(&t, &s.c, h);
        for (i = 0; i < t.nballs; i++)
            e1 += (double)t.b[i].vx * t.b[i].vx + (double)t.b[i].vy * t.b[i].vy;
        printf("tomb: energy after 60 s at BOUNCE 127: %.2f %% of the launch\n", 100 * e1 / e0);
        check("BOUNCE 127, no spin, no gravity: the energy within 5 % after 60 s", fabs(e1 / e0 - 1) < 0.05);
    }
    {   /* a low BOUNCE dies away: silent within 10 s, no spin, no gravity */
        scene_t s = {"die", "", {0, 0, 0, 64, 6}, 0, 0, 6, 0, 60, 20, 0, {60}, 1};
        double last = 0;
        int e;
        run(&s, &st, 0);
        for (e = 0; e < nev; e++)
            last = ev[e].at;
        printf("tomb: BOUNCE 0: %d notes, the last at %.2f s\n", nev, last);
        check("BOUNCE 0: plays, then silent within 10 s", nev > 0 && last < 10.0);
    }
    {   /* SPIN keeps throwing the balls: a low BOUNCE must still thin the chord out (notes in the last 5 s of 20 vs
         * the first 2 s, a second each) */
        scene_t s = {"spinfade", "", {12, 0, 0, 90, 5}, 0, 0, 5, 0, 60, 20, 0, {60}, 1};
        int e, first = 0, late = 0;
        run(&s, &st, 0);
        for (e = 0; e < nev; e++) {
            first += ev[e].at < 2.0;
            late += ev[e].at >= 15.0;
        }
        printf("tomb: SPIN 12, BOUNCE 0: %.1f notes a second in the first 2 s, %.1f in the last 5 s\n", first / 2.0,
               late / 5.0);
        check("SPIN 12, BOUNCE 0: the chord thins out (the last 5 s under a quarter of the start's rate)",
              first > 0 && late / 5.0 < first / 2.0 / 4);
    }
    {   /* gravity, no spin: the bottom wall (hexagon at angle 0: wall 4's normal points down) takes the most hits */
        scene_t s = {"fall", "", {0, 127, 100, 100, 6}, 0, 0, 6, 0, 60, 20, 0, {60}, 1};
        unsigned tot = 0;
        int w;
        run(&s, &st, 0);
        for (w = 0; w < 6; w++)
            tot += st.wall_hits[w];
        printf("tomb: GRAVITY 127, no spin: %u of %u hits on the bottom wall\n", st.wall_hits[4], tot);
        check("GRAVITY 127, no spin: most hits on the bottom wall", tot && st.wall_hits[4] * 2 > tot);
    }
    printf("tomb: %s (previews in %s: *.wav, *.svg)\n", fails ? "FAILED" : "all passed", dir);
    return fails != 0;
}
