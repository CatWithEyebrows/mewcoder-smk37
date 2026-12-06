/* SPDX-License-Identifier: GPL-3.0-only */
/* Mewcoder Mesh on the host: the whole firmware (felucca.c and all it includes, as built for the unit: BOARD_SMK37,
 * SMK_VOC_LEAN, SMK_HARM_BUILD, SMK_MESH_BUILD ...), its registers in host RAM and its LCD / flash / clock stood in
 * (tests/mesh_host_prep.py, tests/mesh_host/). The test drives the panel as a player does (buttons, knobs, pads,
 * faders, keys), runs the audio between frames, and writes every screen to DIR/mesh-*.ppm. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <signal.h>
#include <math.h>
/* the registers: a sparse RAM, 4 KB pages on first touch */
#define HOST_NPAGE 256u
static struct { uint32_t base; uint8_t *p; } host_pg[HOST_NPAGE];
static void *host_io(uint32_t a)
{
    uint32_t b = a & ~0xFFFu, i;
    for (i = 0; i < HOST_NPAGE && host_pg[i].p; i++)
        if (host_pg[i].base == b)
            return host_pg[i].p + (a & 0xFFFu);
    if (i == HOST_NPAGE) {
        fprintf(stderr, "host_io: out of pages at %08x\n", a);
        exit(2);
    }
    host_pg[i].base = b;
    host_pg[i].p = calloc(1, 0x1000u);
    return host_pg[i].p + (a & 0xFFFu);
}
#define memset felucca_memset
#define memcpy felucca_memcpy
#define memcmp felucca_memcmp
#define memmove felucca_memmove
#define strlen felucca_strlen
#define __attribute__(x)
#include "felucca.c"
#undef __attribute__
#undef memset
#undef memcpy
#undef memcmp
#undef memmove
#undef strlen
uint32_t _data_start[1], _data_end[1], _data_load[1], _bss_start[1], _bss_end[1];
uint32_t _pool_start[1], _pool_end[1], _rt_start[1], _rt_end[1], _rt_load[1];
uint32_t _c1_start[1], _c1_end[1], _c1_load[1];
uint32_t _rh_start[1], _rh_end[1], _rh_load[1];
uint32_t _lr_start[1], _lr_end[1];
char _ustack_top[1], _ustack_lo[1], _sstack_top[1], _sstack_lo[1], _guard0[1], _guard1[1], _etext[1];
const char fm1_fatal_stubs[1];
uint32_t _c1_ustack[1], _c1_sstack_top[1];
void fm1_c1_entry(void) {}
void isr_timer5(void) {}
void isr_alnk0(void) {}

/* ------------------------------------------------------------------ the unit, as main.c runs it --- */
static uint32_t host_halves;
static const char *host_stage = "";
static int host_feed;                            /* a voice into AUDIO IN (the USB ring, as uac_rx writes it) */
static uint32_t host_ph;
static double host_e;                             /* the output's energy since host_e_clear */
static uint32_t host_en;
static void host_e_clear(void) { host_e = 0, host_en = 0; }
static double host_rms(void) { return host_en ? sqrt(host_e / host_en) : 0.0; }
static void host_audio_half(void)                 /* one half buffer, as fm1_alnk0_irq renders it (one core) */
{
    uint32_t b;
    if (host_feed)                                /* a sung "aah" at 110 Hz: a saw with a vowel's tilt, -14 dBFS */
        for (b = 0; b < HALF_FRAMES; b++) {
            int32_t x;
            host_ph += (uint32_t)(110.0 * 4294967296.0 / FS);
            x = (int32_t)(host_ph >> 16) - 32768;
            x = x / 5 + (int32_t)(6000.0 * sin(host_ph * (6.283185307 * 5.0 / 4294967296.0)));
            uin_ring[uin_w & (UIN_N - 1u)] = (uint32_t)(uint16_t)x | (uint32_t)(uint16_t)x << 16;
            uin_w++;
        }
    felucca_dbg.in_audio = 1;
    for (b = 0; b < HALF_FRAMES; b += CTL)
        audio_block(abuf + 2u * b, CTL);
    for (b = 0; b < HALF_FRAMES; b++) {
        double l = abuf[2u * b], r = abuf[2u * b + 1u];
        host_e += (l * l + r * r) * 0.5;
        host_en++;
    }
#if MIX_PIPE
    mix_tail_wait();
#endif
    felucca_dbg.in_audio = 0;
    host_halves++;
}
static void host_ms(uint32_t n)                   /* n ms pass: the clock, the audio it would have rendered */
{
    static uint32_t owed;
    while (n--) {
        fm1_ms++;
        host_ticks += 1000u * FM1_TICKS_PER_US;
        owed += FS;
        while (owed >= HALF_FRAMES * 1000u) {
            owed -= HALF_FRAMES * 1000u;
            host_audio_half();
        }
    }
}
static int32_t host_knob = 512 * 16;
static void frame(void)                           /* one pass of fm1_main's loop (main.c), then 16 ms */
{
    int cats;
    {
        int32_t a = fm1_adc_read(FM1_ADC_MASTER);
        if (a >= 0) {
            host_knob += (a * 16 - host_knob) / 8;
            song.master_q12 = smk_master_q12((uint32_t)(host_knob / 16), LIM_CLS);
        }
    }
    felucca_dbg.ui_frames++;
    host_stage = "cats_service";
    cats = cats_service();
    if (!cats) {
        host_stage = "ui_input";
        ui_input();
    }
    host_stage = "ui_leds";
    ui_leds();
    if (!cats) {
        host_stage = "smk_faders";
        smk_faders();
    }
    host_stage = "smk_wheels";
    smk_wheels();
    host_stage = "padled_flush";
    padled_flush();
    if (!cats) {
        host_stage = "ui_draw";
        ui_draw();
    }
    host_stage = "autosave_tick";
    autosave_tick();
    host_stage = "sections_flush";
    sections_flush();
    if (!cats_on) {
        host_stage = "ui_input";
        ui_input();
    }
    host_stage = "host_ms";
    host_ms(16);
}
static void boot(void)
{
    uint32_t i;
    for (i = 0; i < sizeof host_nor; i++)
        host_nor[i] = 0xFFu;
    persist_boot();
    settings_init();
    lcd_init();
    fm1_input_init();
    panel_init();
    felucca_init();
    lcd_fill(0, 0, 240, 240, C_BLACK);
    host_ms(100);
}

/* ------------------------------------------------------------------ the panel, as a player uses it --- */
static void press(uint32_t id) { fm1_in.buttons |= 1u << id; fm1_in.pressed |= 1u << id; frame(); }
static void release(uint32_t id) { fm1_in.buttons &= ~(1u << id); fm1_in.released |= 1u << id; frame(); }
static void tap(uint32_t id) { press(id); release(id); }
static void turn(uint32_t k, int32_t n) { fm1_in.enc_steps[k & 7u] += (int16_t)n; frame(); }
static void pad(uint32_t p, uint32_t vel) { smk__padq(p, vel); frame(); }
static void pad_tap(uint32_t p) { pad(p, 100); pad(p, 0); }
static void fader(uint32_t f, uint32_t v) { fm1_in.fader[f & 3u] = (uint8_t)v; frame(); frame(); }
static void idle(uint32_t n) { while (n--) frame(); }

/* ------------------------------------------------------------------ the screens --- */
static const char *outdir = "build/host";
static uint32_t shots;
static char host_step[96] = "boot";
static void host_fault(int sig)                   /* a trap (-fsanitize=bounds: a read past a table), a fault: say where */
{
    fprintf(stderr, "mesh: FAULT (signal %d) after the screen %u, \"%s\", in %s\n", sig, shots, host_step, host_stage);
    exit(3);
}
#ifdef HOST_DBGHELP
void host_win_init(void);                       /* (tests/mesh_host/host_win.c: a trap's function and line, Windows) */
#endif
static void shot(const char *name)
{
    char fn[512];
    FILE *f;
    uint32_t i;
    ui.force = 1;
    frame();
    snprintf(fn, sizeof fn, "%s/mesh-%03u-%s.ppm", outdir, shots++, name);
    snprintf(host_step, sizeof host_step, "%s", name);
    f = fopen(fn, "wb");
    if (!f) {
        perror(fn);
        exit(2);
    }
    fprintf(f, "P6\n240 240\n255\n");
    for (i = 0; i < 240u * 240u; i++) {
        uint16_t c = host_screen[i];
        uint8_t rgb[3] = {(uint8_t)((c >> 8) & 0xF8u), (uint8_t)((c >> 3) & 0xFCu), (uint8_t)(c << 3)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static int fails;
static void check(int ok, const char *what)
{
    printf("mesh: %-90s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok)
        fails++;
}

enum { BT_KB, BT_FB, BT_LEFT, BT_RIGHT, BT_OCTDN, BT_OCTUP, BT_ARP, BT_NREP, BT_SCALE, BT_CHORD, BT_GLOBE, BT_BT,
       BT_PATCH, BT_PARA, BT_FX, BT_SEQ, BT_PLAY, BT_REC };   /* (smk_input.h: the SMK-37's button ids) */
static const char *const BTN_N[18] = {"knobbank", "faderbank", "left", "right", "octdn", "octup", "arp", "noterep",
                                      "scale", "chord", "globe", "bt", "patch", "para", "fx", "seq", "play", "rec"};
static uint32_t host_rng = 1;
static uint32_t rnd(uint32_t n) { host_rng = host_rng * 1664525u + 1013904223u; return (host_rng >> 8) % n; }
#if SMK_MESH_BUILD
/* the FX STAGE (mesh_stage.h) on its own: an impulse into the send, the return read back (fx_buses, the reverb silent) */
static int32_t st_l[FS * 4], st_r[FS * 4];
static void stage_run(uint32_t mode, uint32_t time, int32_t fb, uint32_t lim, int32_t low, int32_t high, uint32_t ns,
                      int burst)
{
    static int32_t zin[CTL], din[CTL], wl[CTL], wr[CTL];
    uint32_t b, i;
    memset(dly_buf, 0, sizeof dly_buf);
    memset(&sg, 0, sizeof sg);
    sg.mode = 0xFF;
    fx.dly_w = 0, fx.dly_acc = 0, fx.idle_n[1] = 0;
    rev_frz = 0;
    stg.mode = (uint8_t)mode, stg.time = (uint8_t)time, stg.lim = (uint8_t)lim, stg.rate = 40, stg.rret = 100;
    stg.low = (int8_t)low, stg.high = (int8_t)high;
    song.g[G_DFDBK] = (int16_t)fb, song.g[G_DMIX] = 127, song.g[G_BPM] = 120;
    for (b = 0; b * CTL < ns; b++) {
        for (i = 0; i < CTL; i++) {
            uint32_t t = b * CTL + i;
            din[i] = burst ? (t < (uint32_t)burst ? (int32_t)(20000.0 * sin(t * 0.0713)) : 0) : (t == 0u ? 30000 : 0);
        }
        fx_buses(zin, din, zin, wl, wr, CTL);
        for (i = 0; i < CTL && b * CTL + i < ns; i++)
            st_l[b * CTL + i] = wl[i], st_r[b * CTL + i] = wr[i];
    }
}
static uint32_t st_peak(const int32_t *x, uint32_t a, uint32_t e)   /* where |x| is largest in [a, e) */
{
    uint32_t i, at = a;
    int32_t pk = -1;
    for (i = a; i < e; i++) {
        int32_t v = x[i] < 0 ? -x[i] : x[i];
        if (v > pk)
            pk = v, at = i;
    }
    return at;
}
static double st_rms(const int32_t *x, uint32_t a, uint32_t e)
{
    double s = 0;
    uint32_t i;
    for (i = a; i < e; i++)
        s += (double)x[i] * x[i];
    return e > a ? sqrt(s / (e - a)) : 0;
}
static void check(int ok, const char *what);
static void stage_test(void)
{
    uint32_t len = FS / 4u, p1, p2, pa, pb, mode = sg.mode;   /* (1/8 at 120 BPM: 250 ms, TIME 5) */
    char t[120];
    stage_run(STG_DELAY, 5u, 80, 0, 0, 0, FS * 2u, 0);
    p1 = st_peak(st_l, 100u, len + len / 2u), p2 = st_peak(st_l, len + len / 2u, 2u * len + len / 2u);
    snprintf(t, sizeof t, "stage DELAY 1/8 @120: repeats at %u, %u (want %u, %u), %d then %d", p1, p2, len, 2u * len,
             st_l[p1], st_l[p2]);
    check(p1 + 3u >= len && p1 <= len + 3u && p2 + 6u >= 2u * len && p2 <= 2u * len + 6u &&
          abs(st_l[p2]) < abs(st_l[p1]) && abs(st_l[p1]) > 1000, t);
    stage_run(STG_DELAY, 21u, 60, 0, 0, 0, FS * 2u, 0);
    p1 = st_peak(st_l, 100u, FS + FS / 2u);
    snprintf(t, sizeof t, "stage DELAY 1 s: the repeat at %u (want %u)", p1, (uint32_t)FS);
    check(p1 + 3u >= FS && p1 <= FS + 3u, t);
    stage_run(STG_ADT, 0, 0, 0, 0, 0, FS / 4u, 0);
    pa = st_peak(st_l, 100u, 3000u), pb = st_peak(st_r, 100u, 3000u);
    snprintf(t, sizeof t, "stage ADT: L at %u, R at %u (want 750..1014, 1059..1323)", pa, pb);
    check(pa >= 745u && pa <= 1020u && pb >= 1055u && pb <= 1330u, t);
    stage_run(STG_FLANGE, 0, 100, 0, 0, 0, FS / 4u, 0);
    pa = st_peak(st_l, 4u, 2000u);
    snprintf(t, sizeof t, "stage FLANGE: the read at %u (want 22..330)", pa);
    check(pa >= 20u && pa <= 335u, t);
    stage_run(STG_REVERSE, 5u, 0, 0, 0, 0, FS * 2u, (int)(FS / 8u));
    snprintf(t, sizeof t, "stage REVERSE: the burst backwards, rms %.0f over the next 0.5 s", st_rms(st_l, FS / 8u, FS / 8u + FS / 2u));
    check(st_rms(st_l, FS / 8u, FS / 8u + FS / 2u) > 300.0, t);
    stage_run(STG_REPEAT, 5u, 0, 0, 0, 0, FS * 3u, 0);   /* (REPEAT from silence holds silence) */
    check(st_rms(st_l, 0, FS * 3u) == 0.0, "stage REPEAT: nothing in, nothing held");
    {   /* REPEAT after DELAY heard a burst: the loop goes on with nothing in */
        static int32_t zin[CTL], din[CTL], wl[CTL], wr[CTL];
        uint32_t b, i;
        double e = 0;
        stage_run(STG_DELAY, 5u, 40, 0, 0, 0, FS / 2u, (int)(FS / 4u));
        stg.mode = STG_REPEAT;
        for (b = 0; b < (FS * 3u) / CTL; b++) {
            fx_buses(zin, din, zin, wl, wr, CTL);
            if (b * CTL > FS * 2u)
                for (i = 0; i < CTL; i++) e += (double)wl[i] * wl[i];
        }
        e = sqrt(e / (FS - CTL));
        snprintf(t, sizeof t, "stage REPEAT: still playing 2..3 s later, rms %.0f", e);
        check(e > 300.0, t);
    }
    {   /* the loop's gain: SAFE at FEEDBACK 127 with LOW +18 dB decays; H949 at 127 holds (the knee), never grows past full */
        double a, z;
        stage_run(STG_DELAY, 2u, 127, 0, 18, 4, FS * 4u, (int)(FS / 2u));
        a = st_rms(st_l, FS, FS * 2u), z = st_rms(st_l, FS * 3u, FS * 4u);
        snprintf(t, sizeof t, "stage SAFE, FB 127, EQ +18/+4: rms %.0f at 1-2 s, %.0f at 3-4 s (decays)", a, z);
        check(z < a * 0.7, t);
        stage_run(STG_DELAY, 2u, 127, 1, 18, 4, FS * 4u, (int)(FS / 2u));
        a = st_rms(st_l, FS, FS * 2u), z = st_rms(st_l, FS * 3u, FS * 4u);
        p1 = st_peak(st_l, 0, FS * 4u);
        snprintf(t, sizeof t, "stage H949, FB 127, EQ +18/+4: rms %.0f, %.0f; peak %d (held under 2 x 32767)", a, z, st_l[p1]);
        check(abs(st_l[p1]) <= 65536 && z > 100.0, t);
    }
    memset(dly_buf, 0, sizeof dly_buf);
    memset(&sg, 0, sizeof sg);
    sg.mode = (uint8_t)mode;
    fx.dly_w = 0;
}
#endif
#if SMK_MESH_BUILD
/* the ARP (mesh_arp.h, §12): its steps from ma_eval, its timing from ma_tick, PLAYED's capture */
static void arp_eval16(ma_lane_t *L, const uint8_t *lst, uint32_t n, uint8_t *out)
{
    uint32_t s, spb = ma_spb(L);
    ma_out_t o;
    for (s = 0; s < 16u; s++) {
        ma_eval(&trk[VOC_TRK], L, s, lst, n, s / spb, spb, 0u, &o);
        out[s] = o.on ? o.note[0] : 0u;
    }
}
static int arp_seq(ma_lane_t *L, uint32_t style, const uint8_t *want, uint32_t m)
{
    static const uint8_t CEG[3] = {60, 64, 67};
    uint8_t got[16];
    uint32_t i;
    L->v[MA_STYLE] = (int16_t)style;
    arp_eval16(L, CEG, 3, got);
    for (i = 0; i < m; i++)
        if (got[i] != want[i])
            return 0;
    return 1;
}
static uint32_t arp_steps(uint32_t rate, uint32_t ms)    /* steps fired over ms at 120 BPM, stopped (from the first key) */
{
    track_t *t = &trk[VOC_TRK];
    uint32_t s0;
    mal[0].v[MA_RATE] = (int16_t)rate;
    t->held[0] = 60, t->held[1] = 64, t->nheld = 2;
    held_key[VOC_TRK][0] = held_key[VOC_TRK][1] = 0;
    mar[0].started = 0, mar[0].step = 0;
    t->arp_new = 1;
    host_ms(20);
    s0 = mar[0].step;
    host_ms(ms);
    return mar[0].step - s0;
}
static void arp_test(void)
{
    static ma_lane_t L;
    uint8_t got[16];
    uint32_t i, k;
    ma_defaults(0);
    L = mal[0];
    L.v[MA_SRC] = MAS_ARP;
    {   /* the styles on C E G */
        static const uint8_t UD[] = {60, 64, 67, 64, 60, 64}, CV[] = {60, 67, 64, 60}, PK[] = {60, 67, 64, 67, 60},
                             TH[] = {60, 64, 60, 67, 60}, DN[] = {67, 64, 60, 67}, UAD[] = {60, 64, 67, 67, 64, 60, 60};
        check(arp_seq(&L, MST_UPDN, UD, 6), "arp: UP-DOWN on C E G plays C E G E C E");
        check(arp_seq(&L, MST_CONV, CV, 4), "arp: CONVERGE plays C G E");
        check(arp_seq(&L, MST_PINKY, PK, 5), "arp: PINKY UP plays C G E G");
        check(arp_seq(&L, MST_THUMB, TH, 5), "arp: THUMB UP plays C E C G");
        check(arp_seq(&L, MST_DN, DN, 4), "arp: DOWN plays G E C");
        check(arp_seq(&L, MST_UPANDDN, UAD, 7), "arp: UP & DOWN repeats the ends");
        for (k = 0; k < MST_N; k++) {                   /* every style: a note every step, each one of the held */
            static const uint8_t CEG[3] = {60, 64, 67};
            int ok = 1;
            L.v[MA_STYLE] = (int16_t)k;
            arp_eval16(&L, CEG, 3, got);
            for (i = 0; i < 16u; i++)
                ok &= got[i] == 60u || got[i] == 64u || got[i] == 67u;
            if (!ok) {
                char w[64];
                snprintf(w, sizeof w, "arp: style %s plays the held notes", NM_ASTY[k]);
                check(0, w);
            }
        }
        L.v[MA_STYLE] = MST_UP;
    }
    {   /* EUCLID: 7 of 16, 3 of 8 */
        uint32_t h = 0;
        static const uint8_t CEG[3] = {60, 64, 67};
        L.v[MA_SRC] = MAS_EUCLID, L.v[MA_RSTEPS] = 16, L.v[MA_RHITS] = 7;
        arp_eval16(&L, CEG, 3, got);
        for (i = 0; i < 16u; i++)
            h += got[i] != 0u;
        check(h == 7u, "arp: EUCLID 7 of 16 plays 7");
        for (h = 0, i = 0; i < 8u; i++)
            h += ma_eu(i, 8, 3, 0);
        check(h == 3u, "arp: Euclid 3 of 8");
        /* the moving gate: CYCLE 2, MOVE HITS +2: bar 2 plays 9 */
        L.v[MA_CYCLE] = 2, L.v[MA_MOVE] = MV_HITS, L.v[MA_MAMT] = 2;
        for (h = 0, i = 16; i < 32u; i++) {
            ma_out_t o;
            ma_eval(&trk[VOC_TRK], &L, i, CEG, 3, 1, 16, 0, &o);
            h += o.on;
        }
        check(h == 9u, "arp: a moving gate, HITS +2 a bar: the second bar 9 of 16");
        /* a bar's own VARIATION: bar 2 B (skip every 3rd) */
        L.v[MA_SRC] = MAS_ARP, L.v[MA_MOVE] = MV_NONE, L.bar[1].var = 1;
        for (h = 0, i = 16; i < 32u; i++) {
            ma_out_t o;
            ma_eval(&trk[VOC_TRK], &L, i, CEG, 3, 1, 16, 0, &o);
            h += o.on;
        }
        check(h == 11u, "arp: the VARIATION chain: bar 2's B skips every 3rd (11 of 16)");
        L.bar[1].var = 0, L.v[MA_CYCLE] = 1;
        /* the GATE PATTERN: steps 9-16 off */
        L.v[MA_GSRC] = MGS_PATTERN, L.bar[0].pat = 0x00FFu;
        arp_eval16(&L, CEG, 3, got);
        for (h = 0, i = 0; i < 16u; i++)
            h += got[i] != 0u && i < 8u ? 1u : got[i] != 0u ? 100u : 0u;
        check(h == 8u, "arp: GATE PATTERN: the bar's first 8 play, the rest are shut");
        L.v[MA_GSRC] = MGS_KEYS, L.bar[0].pat = 0xFFFFu;
        /* TRANSPOSE CYCLE: 2 STEPS of +12: a pass up, a pass up again, then back */
        L.v[MA_TGEN] = MG_CYCLE, L.v[MA_TSTEPS] = 2, L.v[MA_DIST] = 12;
        {
            ma_out_t a, b, c, d;
            int16_t q = trk[VOC_TRK].p[P_QUANT];
            trk[VOC_TRK].p[P_QUANT] = 0;                 /* (semitones: the lane's QUANT off) */
            ma_eval(&trk[VOC_TRK], &L, 0, CEG, 3, 0, 16, 0, &a);
            ma_eval(&trk[VOC_TRK], &L, 16, CEG, 3, 1, 16, 0, &b);
            ma_eval(&trk[VOC_TRK], &L, 32, CEG, 3, 2, 16, 0, &c);
            ma_eval(&trk[VOC_TRK], &L, 48, CEG, 3, 3, 16, 0, &d);
            check(a.note[0] == 60 && b.note[0] == 64 + 12 && c.note[0] == 67 + 24 && d.note[0] == 60 + 12,
                  "arp: TRANSPOSE CYCLE climbs a pass at a time (+0 +12 +24 +12)");
            int16_t sc = trk[VOC_TRK].p[P_SCALE], rt = trk[VOC_TRK].p[P_ROOT];
            trk[VOC_TRK].p[P_SCALE] = 1, trk[VOC_TRK].p[P_ROOT] = 0;   /* (C major) */
            trk[VOC_TRK].p[P_QUANT] = 1;                 /* (QUANT on: DISTANCE in degrees: 7 of a 7-note scale = an octave) */
            L.v[MA_DIST] = 7;
            ma_eval(&trk[VOC_TRK], &L, 16, CEG, 3, 1, 16, 0, &b);
            check(b.note[0] == 76, "arp: TRANSPOSE in scale degrees with QUANT on (7 degrees = an octave)");
            trk[VOC_TRK].p[P_QUANT] = q, trk[VOC_TRK].p[P_SCALE] = sc, trk[VOC_TRK].p[P_ROOT] = rt;
        }
        L.v[MA_TGEN] = MG_OFF;
        /* NOTES on EUCLID 3 of 8: the pattern changes, never a note outside the held */
        L.v[MA_NGEN] = 1, L.v[MA_NA] = 3, L.v[MA_NB] = 8, L.v[MA_DEPTH] = 7;
        {
            uint8_t base[16];
            uint32_t diff = 0, out = 0;
            L.v[MA_NGEN] = 0;
            arp_eval16(&L, CEG, 3, base);
            L.v[MA_NGEN] = 1;
            arp_eval16(&L, CEG, 3, got);
            for (i = 0; i < 16u; i++)
                diff += got[i] != base[i], out += got[i] != 60u && got[i] != 64u && got[i] != 67u;
            check(diff > 0u && diff <= 6u && out == 0u, "arp: NOTES (EUCLID 3 of 8) moves the hits within the chord only");
        }
        L.v[MA_NGEN] = 0;
    }
    /* the rates: steps over 2 s at 120 BPM (4 beats), stopped */
    {
        static const struct { uint8_t r; uint8_t want; const char *n; } RT[] = {
            {4, 16, "1/16"}, {6, 64, "1/64"}, {8, 12, "1/8T"}, {11, 96, "1/64T"}, {14, 10, "1/16D"}, {13, 5, "1/8D"}};
        song.g[G_BPM] = 120;
        mal[0] = L;
        mal[0].v[MA_SRC] = MAS_ARP;
        track_select(VOC_TRK);
        for (i = 0; i < sizeof RT / sizeof RT[0]; i++) {
            uint32_t got2 = arp_steps(RT[i].r, 2000), w = RT[i].want;
            char m[80];
            snprintf(m, sizeof m, "arp: RATE %s: %u steps in 4 beats (want %u)", RT[i].n, got2, w);
            check(got2 + 1u >= w && got2 <= w + 1u, m);
        }
        mal[0].v[MA_RATE] = MA_FREE_R, mal[0].v[MA_FREE] = 100;
        k = arp_steps(MA_FREE_R, 2000);
        check(k >= 19u && k <= 21u, "arp: FREE 100 ms: 20 steps in 2 s");
        mal[0].v[MA_RATE] = 4;
    }
    /* PLAYED: the grid's choice (QUANTISE 1/16: 12 straight, 8 triplet), a capture's places in the chord */
    check(ma_q(13, 2) == 12u && ma_q(17, 2) == 16u && ma_q(9, 2) == 8u && ma_q(13, 0) == 13u,
          "arp: PLAYED quantise: per note the nearer of straight and triplet; OFF keeps it");
    {
        track_t *t = &trk[VOC_TRK];
        mal[0].v[MA_PQUANT] = 2;
        ma_mlen = 1;
        mar[0].cap = 1;
        ma_key(t, 64, 90, 1);
        mar[0].ct = 11u * MA_TICK, ma_key(t, 64, 0, 0);
        mar[0].ct = 25u * MA_TICK, ma_key(t, 60, 100, 1);
        mar[0].ct = 31u * MA_TICK, ma_key(t, 60, 0, 0);
        mar[0].ct = 49u * MA_TICK, ma_key(t, 67, 100, 1);
        mar[0].ct = 65u * MA_TICK, ma_key(t, 67, 0, 0);
        ma_cap_end(0);
        check(mal[0].pn == 3u && mal[0].ev[0].rank == 1u && mal[0].ev[1].rank == 0u && mal[0].ev[2].rank == 2u,
              "arp: PLAYED keeps each note's place in the chord (E 2nd, C 1st, G 3rd)");
        check(mal[0].ev[0].at == 0u && mal[0].ev[1].at == 24u && mal[0].ev[2].at == 48u && mal[0].plen == 192u,
              "arp: PLAYED's notes on the 1/16 grid, the motion's length (a bar)");
        printf("arp: PLAYED at %u %u %u len %u %u %u\n", mal[0].ev[0].at, mal[0].ev[1].at, mal[0].ev[2].at,
               mal[0].ev[0].len, mal[0].ev[1].len, mal[0].ev[2].len);
    }
    {   /* PLAYED plays it back on another chord (D F A: its places, E's 2nd = F first), a bar at 120 BPM */
        track_t *t = &trk[VOC_TRK];
        uint32_t seen[3] = {0, 0, 0}, first = 0, f;
        mal[0].v[MA_SRC] = MAS_PLAYED;
        host_ms(20);                                     /* (a block: the arp's keys back on after the capture) */
        t->held[0] = 62, t->held[1] = 65, t->held[2] = 69, t->nheld = 3;
        mar[0].started = 0;
        for (f = 0; f < 200u; f++) {
            host_ms(10);
            for (i = 0; i < 4u; i++) {
                uint32_t nt = mar[0].note[i];
                if (nt && !first)
                    first = nt;
                seen[0] |= nt == 62u, seen[1] |= nt == 65u, seen[2] |= nt == 69u;
            }
        }
        check(first == 65u && seen[0] && seen[1] && seen[2], "arp: PLAYED replays the phrase on a new chord (F, then D, then A)");
    }
    {   /* the page's picture is what plays (the owner, 2026-12-06): every step the arp fires, playing, is the step the
         * picture lights, evaluated with the bar and the dice the picture uses (mar ls / lb / salt); RANDOM with SEED 0
         * (new dice every pass), three rates, every RETRIGGER */
        static const uint8_t RATE[3] = {4, 8, 2};       /* 1/16, 1/8T, 1/4 */
        track_t *t = &trk[VOC_TRK];
        static track_t keep;
        static ma_lane_t keepl;
        uint32_t r, rt, fires = 0, bad = 0, old = 0, ms;
        keep = *t, keepl = mal[0];
        t->held[0] = 57, t->held[1] = 60, t->held[2] = 64, t->held[3] = 67, t->nheld = 4;
        held_key[VOC_TRK][0] = held_key[VOC_TRK][1] = held_key[VOC_TRK][2] = held_key[VOC_TRK][3] = 0;
        for (r = 0; r < 3u; r++)
            for (rt = 0; rt < 3u; rt++) {
                uint32_t last;
                ma_defaults(0);
                mal[0].v[MA_SRC] = MAS_ARP, mal[0].v[MA_STYLE] = MST_RND, mal[0].v[MA_SEED] = 0;
                mal[0].v[MA_GATE] = 5, mal[0].v[MA_RATE] = RATE[r], mal[0].v[MA_RETRIG] = (int16_t)rt;
                mal[0].v[MA_OFFSET] = (int16_t)(rt * 3u);
                mar[0].started = 0;
                seq_reset_tracks(0);
                last = mar[0].step;
                for (ms = 0; ms < 2500u; ms++) {
                    host_ms(1);
                    if (mar[0].step != last) {
                        uint8_t lst[16];
                        ma_out_t o;
                        uint32_t nn = ma_notes(t, &mal[0], lst), j, hit = 0;
                        last = mar[0].step;
                        ma_eval(t, &mal[0], mar[0].ls + (uint32_t)mal[0].v[MA_OFFSET], lst, nn, mar[0].lb, ma_spb(&mal[0]),
                                mar[0].salt, &o);
                        if (!o.on)
                            continue;
                        fires++;
                        for (j = 0; j < 4u; j++)
                            hit |= mar[0].note[j] == o.note[0];
                        bad += !hit;
                        {                                /* (the picture before: column (step - 1) % 16, its bar, dice 0) */
                            ma_out_t q;
                            uint32_t c = (mar[0].step - 1u) % 16u;
                            ma_eval(t, &mal[0], c + (uint32_t)mal[0].v[MA_OFFSET], lst, nn, c / ma_spb(&mal[0]), ma_spb(&mal[0]), 0u, &q);
                            old += !q.on || q.note[0] != o.note[0];
                        }
                    }
                }
                song.playing = 0;
                ma_end_all(t, 0);
            }
        printf("arp: the picture's steps: %u fired, %u not as drawn\n", fires, bad);
        printf("arp: (the picture as built in a5a117d: %u of them drawn otherwise)\n", old);
        check(fires > 100u && bad == 0u, "arp: the page's lit step is the notes played (every rate, RETRIGGER, SEED 0's dice)");
        *t = keep, mal[0] = keepl;
        host_ms(20);
    }
    {   /* PLAYED with HOLD on, through the keys (seq.c input_on / input_off): HOLD latched the capture's keys (KBD HOLD),
         * so no release reached it and every note ran to the pattern's end (the owner, 2026-12-06) */
        track_t *t = &trk[VOC_TRK];
        uint32_t l0, l1;
        int16_t mlen0 = mesh_v[MID_MLEN];
        static track_t keep;                             /* (the state the tests after this one run on: kept whole) */
        static ma_lane_t keepl;
        static uint8_t keepr[sizeof mar[0]];
        keep = *t, keepl = mal[0], memcpy(keepr, &mar[0], sizeof keepr);
        mal[0].v[MA_SRC] = MAS_PLAYED, mal[0].v[MA_HOLD] = 1, mal[0].v[MA_PQUANT] = 0;
        mesh_v[MID_MLEN] = 1;                            /* (ms_pins copies it to ma_mlen every block) */
        t->nheld = 0, t->arp_phys = 0;
        host_ms(20);
        mar[0].cap = 1;
        input_on(t, 64, 90);
        host_ms(100);
        input_off(t, 64);
        host_ms(100);
        input_on(t, 67, 90);
        host_ms(50);
        input_off(t, 67);
        l0 = mal[0].ev[0].len, l1 = mal[0].ev[1].len;
        printf("arp: PLAYED with HOLD: %u notes, lengths %u %u (ticks; a bar 192)\n", mal[0].pn, l0, l1);
        check(mar[0].cap == 2u && mal[0].pn == 2u && l0 >= 6u && l0 <= 14u && l1 >= 3u && l1 <= 8u,
              "arp: PLAYED with HOLD on: each note's release captured (no note runs to the end)");
        host_ms(2100);                                   /* (the bar runs out: the capture ends) */
        check(mar[0].cap == 0u && mal[0].plen == 192u && mal[0].ev[0].len == l0,
              "arp: PLAYED with HOLD on: the capture ends at the motion's length, the lengths kept");
        mesh_v[MID_MLEN] = mlen0;
        *t = keep, mal[0] = keepl, memcpy(&mar[0], keepr, sizeof keepr);
    }
    {   /* GATE VOICE: shut with no voice in, open while one comes */
        uint32_t a0, a1, s0;
        mal[0].v[MA_SRC] = MAS_ARP, mal[0].v[MA_GSRC] = MGS_VOICE;
        host_feed = 0;
        host_ms(300);
        s0 = mar[0].step, host_ms(1000), a0 = mar[0].step - s0;
        host_feed = 1;
        host_ms(300);
        s0 = mar[0].step, host_ms(1000), a1 = mar[0].step - s0;
        host_feed = 0;
        printf("arp: VOICE gate: %u steps silent, %u singing\n", a0, a1);
        check(a0 == 0u && a1 >= 6u, "arp: GATE VOICE: the arp plays only while the singer sings");
        mal[0].v[MA_GSRC] = MGS_KEYS;
    }
}
#endif
static void sane(const char *what)
{
    if (host_lcd_bad || host_fl_bad) {
        printf("mesh: %s: lcd %u flash %u\n", what, host_lcd_bad, host_fl_bad);
        fails++;
        host_lcd_bad = host_fl_bad = 0;
    }
}

int main(int argc, char **argv)
{
    uint32_t i, j;
    char n[64];
    outdir = argc > 1 ? argv[1] : "build/host";
#ifdef HOST_DBGHELP
    host_win_init();
#endif
    signal(SIGILL, host_fault);
    signal(SIGSEGV, host_fault);
    signal(SIGFPE, host_fault);
    boot();
    shot("boot");
    check(host_lcd_bad == 0u && host_fl_bad == 0u, "boot: the screen drawn in bounds, no flash write outside the store");
    /* every button tapped from HOME, its screen; again to leave */
    for (i = 0; i < 18u; i++) {
        if (i == BT_PLAY || i == BT_REC)
            continue;
        tap(i);
        snprintf(n, sizeof n, "tap-%s", BTN_N[i]);
        shot(n);
        tap(i);
        sane(n);
    }
    /* the pads on HOME (top row: the lanes and modes; bottom: the FX) */
    for (i = 0; i < 16u; i++) {
        pad(i, 100);
        snprintf(n, sizeof n, "pad%02u-held", i);
        shot(n);
        pad(i, 0);
        sane(n);
    }
    /* PARA and PATCH held, the knobs turned */
#if SMK_MESH_BUILD
    /* the MS pages: the MS lane (pad 3), PARA opens its pages, < > through all seven, PARA to the LINE's */
    pad_tap(2); tap(BT_PARA);
    for (i = 0; i < 2u * MID_PAGES_N; i++) {
        if (i == MID_PAGES_N) tap(BT_PARA);
        if (i % 3u == 1u) turn(5, 2);
        snprintf(n, sizeof n, "ms-%s-%u", i < MID_PAGES_N ? "carrier" : "line", i % MID_PAGES_N + 1u);
        shot(n);
        sane(n);
        tap(BT_RIGHT);
    }
    tap(BT_PATCH);
#endif
    press(BT_PARA); shot("para-held");
    for (j = 0; j < 8u; j++) turn(j, 5);
    shot("para-held-turned"); release(BT_PARA);
    press(BT_PATCH); shot("patch-held"); release(BT_PATCH);
    /* the fader banks, every one (open once, > through them: a tap of FADER BANK each time closed it every other) */
    tap(BT_FB);
    for (i = 0; i < 8u; i++) {
        for (j = 0; j < 4u; j++) fader(j, 30u * j + 10u);
        snprintf(n, sizeof n, "faderbank-%u", i);
        shot(n);
        tap(BT_RIGHT);
        sane(n);
    }
    tap(BT_FB);
#if SMK_MESH_BUILD
    /* bank A follows HOME's lanes (the owner, 2026-12-06): faders 1 and 2 the units in ORDER; after ORDER flips, fader 1
     * picks up its new unit's level (no jump) */
    {
        int16_t v0, h0;
        uint32_t fr0 = fm1_in.frames, fb0 = smk_fbank;
        fm1_in.frames = 1000u;                           /* (the host counts no input frames: past the settling) */
        smk_fbank = 0;
        mesh_v[MID_ORDER] = 0;
        mesh_set(MID_LVOC, 110), mesh_set(MID_LHARM, 20);
        idle(2);
        fader(0, 108), fader(0, 110);                    /* (fader 1 live on VOC) */
        check(mesh_fb_id(0, 0) == MID_LVOC && mesh_fb_id(0, 1) == MID_LHARM, "bank A, VOC > HARM: fader 1 VOC, 2 HARM");
        mesh_v[MID_ORDER] = 1;
        idle(2);
        check(mesh_fb_id(0, 0) == MID_LHARM && mesh_fb_id(0, 1) == MID_LVOC, "bank A, HARM > VOC: fader 1 HARM, 2 VOC");
        h0 = (int16_t)mesh_get(MID_LHARM), v0 = (int16_t)mesh_get(MID_LVOC);
        fader(0, 100);                                   /* (far from HARM's 20: waits to pick up) */
        check(mesh_get(MID_LHARM) == h0 && mesh_get(MID_LVOC) == v0, "bank A after ORDER: fader 1 away from HARM's level moves nothing");
        fader(0, 21), fader(0, 40);
        check(mesh_get(MID_LHARM) > 30 && mesh_get(MID_LVOC) == v0, "bank A after ORDER: fader 1 picks HARM up, VOC untouched");
        mesh_v[MID_ORDER] = 0;
        if (fb_shown())                                  /* (the moves put the FADER BANK screen up; no time-out, by
                                                         * design: FADER BANK again closes it) */
            tap(BT_FB);
        idle(2);
        check(!fb_shown(), "bank A test: FADER BANK closes the screen the faders opened");
        fm1_in.frames = fr0, smk_fbank = fb0, smk_flive = 0;   /* (the tests after this one as they ran before) */
        mesh_set(MID_LHARM, 100), mesh_set(MID_LVOC, 100);
        idle(2);
    }
    /* PERFORM follows the open patch (the owner, 2026-12-06): with the LINE open (PARA on the MS pages), K1 on HOME is
     * the LINE's LPF CUTOFF, the CARRIER's untouched; fader bank B the same */
    {
        int16_t c0 = (int16_t)mesh_get(MID_LPCUT), l0;
        tap(BT_PATCH);
        pad_tap(2), pad_tap(2);                          /* (the MS lane: its pages) */
        if (!mz.line)
            tap(BT_PARA);                                /* (the LINE side) */
        check(mz.scr == MZ_MS && mz.line, "MS pages, PARA: the LINE open");
        tap(BT_PATCH);
        idle(2);
        l0 = (int16_t)mesh_get(MID_LINE + MID_LPCUT);
        turn(0, -10);
        check(mesh_get(MID_LINE + MID_LPCUT) < l0 && mesh_get(MID_LPCUT) == c0, "HOME, the LINE open: K1 PERFORM sets the LINE's CUTOFF, not the CARRIER's");
        check(mz_knob_id(0) == MID_LINE + MID_LPCUT && mesh_fb_id(1, 0) == MID_LINE + MID_LPCUT, "the LINE open: K1 and bank B's fader 1 the LINE's");
        idle(200);
        shot("home-line-open");
        fb_set(1);
        idle(2);
        shot("faderbank-B-line");
        tap(BT_FB);
        pad_tap(2), pad_tap(2);
        tap(BT_PARA);                                    /* (back to the CARRIER) */
        check(!mz.line, "PARA again: the CARRIER open");
        tap(BT_PATCH);
        mesh_set(MID_LINE + MID_LPCUT, l0);
        idle(2);
    }
    /* the kept pages (mesh-ui-spec.md 1a: restyled): ARP's two, a knob turned; GLOBAL's every page; PERFORM (lane 4,
     * a second tap); the layers held: GLOBE, NOTE REPEAT, SCALE */
    /* the ARP's pages (§12.3): every one with a chord held, K5-K8 turned; the styles' previews; GATE's pads; PLAYED */
    {
        track_t *t = &trk[VOC_TRK];
        pad_tap(2);                                      /* (the MS lane: track 3) */
        t->held[0] = 57, t->held[1] = 60, t->held[2] = 64, t->held[3] = 67, t->nheld = 4;
        held_key[VOC_TRK][0] = held_key[VOC_TRK][1] = held_key[VOC_TRK][2] = held_key[VOC_TRK][3] = 0;
        tap(BT_ARP);
        check(mz.scr == MZ_ARP, "ARP tapped opens the ARP pages");
        shot("arp-off");
        turn(4, 1);                                      /* SOURCE: ARP */
        for (i = 0; i < 12u; i++) {
            snprintf(n, sizeof n, "arp-%02u", i + 1u);
            shot(n);
            if (i == MZ_AP_GATE) {
                pad_tap(3); pad_tap(7); pad_tap(11);
            }
            for (j = 5; j < 8u; j++)
                turn(j, i == 0u ? 0 : 2);
            if (i == 0u)
                turn(5, 3), turn(6, 1);
            snprintf(n, sizeof n, "arp-%02u-turned", i + 1u);
            shot(n);
            sane(n);
            tap(BT_RIGHT);
        }
        ma_defaults(0);
        mal[0].v[MA_SRC] = MAS_ARP;
        for (i = 0; i < MST_N; i++) {                    /* the preview as STYLE turns */
            mal[0].v[MA_STYLE] = (int16_t)i;
            if (i == MST_CHORD || i == MST_WALK || i == MST_PINKY || i == MST_CONDIV || i == MST_RNDOTHER) {
                ui.force = 1;
                idle(1);
                snprintf(n, sizeof n, "arp-style-%s", NM_ASTY[i]);
                shot(n);
            }
        }
        mal[0].v[MA_STYLE] = MST_UP;
        mal[0].v[MA_SRC] = MAS_EUCLID, mal[0].v[MA_TGEN] = MG_EUCLID, mal[0].v[MA_TSTEPS] = 2, mal[0].v[MA_DIST] = 7;
        mal[0].v[MA_DGEN] = 1, mal[0].v[MA_DEVIATE] = 100, mal[0].v[MA_NGEN] = 2, mal[0].v[MA_NC] = 5;
        idle(1);
        shot("arp-generators");
        ma_defaults(0);
        mal[0].v[MA_SRC] = MAS_PLAYED;
        tap(BT_REC);
        check(mar[0].cap == 1u && !rec_wait && !song.rec && !song.playing, "ARP page, PLAYED: REC arms the capture (not recording)");
        shot("arp-played-armed");
        input_on(t, 64, 90);                             /* (the first key: CAPTURING, the bar counting) */
        host_ms(300);
        input_on(t, 67, 90);
        host_ms(200);
        input_off(t, 64);
        idle(2);
        idle(200);
        check(mar[0].cap == 2u, "ARP page, PLAYED: the first key starts the capture");
        shot("arp-played-capturing");
        input_off(t, 67);
        mar[0].cap = 0;
        ma_defaults(0);
        /* ARP held for HOLD (the owner, 2026-12-06: sometimes it went to HOME): decided by the time held, a pass
         * skipped or not; a short press still closes the page */
        {
            int16_t h0 = mal[0].v[MA_HOLD];
            press(BT_ARP);
            host_ms(600);                                /* (no pass while it is held: only the release seen) */
            release(BT_ARP);
            check(mz.scr == MZ_ARP && mal[0].v[MA_HOLD] != h0, "ARP held 600 ms, only its release seen: HOLD toggled, the page kept");
            idle(200);                                   /* (the message gone: the header's HOLD badge in sight) */
            shot("arp-hold-badge-on");
            press(BT_ARP);
            idle(40);                                    /* (held ~640 ms, every pass seen) */
            release(BT_ARP);
            check(mz.scr == MZ_ARP && mal[0].v[MA_HOLD] == h0, "ARP held 640 ms, every pass seen: HOLD toggled back once, the page kept");
            press(BT_ARP);
            host_ms(450);                                /* (~466 ms: under the hold) */
            release(BT_ARP);
            check(mz.scr == MZ_HOME && mal[0].v[MA_HOLD] == h0, "ARP pressed ~470 ms: a tap, the page closed, HOLD unchanged");
            tap(BT_ARP);
        }
        t->nheld = 0;
        tap(BT_ARP);
        check(mz.scr == MZ_HOME, "ARP tapped again closes its pages");
        sane("arp pages");
    }
    tap(BT_SCALE); tap(BT_RIGHT); shot("scale-2"); tap(BT_SCALE);
    tap(BT_GLOBE);
    for (i = 0; i < 7u; i++) {
        snprintf(n, sizeof n, "global-%u", i + 1u);
        shot(n);
        sane(n);
        tap(BT_RIGHT);
    }
    tap(BT_GLOBE);
    pad_tap(3); pad_tap(3); shot("perform");
    check(padled_rgb[0] == ((uint32_t)(110u * 25u / 100u) << 16 | (uint32_t)(255u * 25u / 100u) << 8 | 0u) &&
          padled_rgb[4] == ((uint32_t)(190u * 25u / 100u) << 16 | 0u << 8 | (uint32_t)(255u * 25u / 100u)),
          "item 1: the punch pads in their kinds' colours (LOOP 4 orange, STUTTER cyan), 25% at rest");
    turn(4, 2); shot("perform-turned");
    pad(5, 100); idle(4); shot("perform-pad-held"); pad(5, 0);          /* (REVERSE held) */
    tap(BT_RIGHT); shot("punch2"); turn(2, 2); pad_tap(4); shot("punch2-turned"); pad_tap(4);
    pad_tap(3); pad_tap(7); sane("punch2 no drums"); tap(BT_RIGHT); tap(BT_PATCH);
    press(BT_GLOBE); idle(40); shot("globe-held"); release(BT_GLOBE);
    press(BT_NREP); idle(40); shot("noterep-held"); release(BT_NREP);
    press(BT_SCALE); idle(40); shot("scale-held"); release(BT_SCALE);
    sane("kept pages");
    /* the FX pages (§11.3): each, K5-K8 turned; the STAGE in every mode, and a synced TIME past 1 s */
    tap(BT_FX);
    for (i = 0; i < 4u; i++) {
        snprintf(n, sizeof n, "fx-%u", i + 1u);
        shot(n);
        for (j = 4; j < 8u; j++) turn(j, 2);
        snprintf(n, sizeof n, "fx-%u-turned", i + 1u);
        shot(n);
        sane(n);
        tap(BT_RIGHT);
    }
    for (i = 0; i < STG_NMODE; i++) {
        mesh_set(MID_SMODE, (int32_t)i);
        mesh_set(MID_STIME, i == 0u ? 10 : 8);          /* (DELAY: 1/2) */
        song.g[G_BPM] = 120;                            /* (1/2 at 120 BPM: 1 s; 1/4 at 50 BPM past it, below) */
        idle(2);
        snprintf(n, sizeof n, "fx-stage-%s", NM_SMODE[i]);
        shot(n);
    }
    mesh_set(MID_SMODE, 0), song.g[G_BPM] = 50;
    idle(2);
    shot("fx-stage-past1s");
    song.g[G_BPM] = 120, mesh_set(MID_STIME, 8);
    tap(BT_FX);
    stage_test();
    {   /* (the pages' turns and the test's settings back to the defaults: the units' levels below as before) */
        static const uint8_t R[] = {MID_SMODE, MID_STIME, MID_SLOW, MID_SHIGH, MID_SLIM, MID_SRATE, MID_RRET, MID_HREV,
                                    MID_DFDBK, MID_DMIX, MID_RSIZE, MID_RDAMP, MID_FXSEND, MID_REVSEND,
                                    MID_LINE + MID_FXSEND, MID_LINE + MID_REVSEND};
        for (i = 0; i < sizeof R; i++)
            mesh_set(R[i], mesh_id(R[i])->d.def);
        idle(2);
    }
#endif
    /* the knob bank (the browser) */
    tap(BT_KB); turn(3, 2); shot("knobbank-turned"); tap(BT_OCTDN); shot("knobbank-left");
    /* the menu: PATCH held (HOME held), every section, then its rows turned (not SYSTEM's: CPU 1, PANEL, CLEAR) */
    press(BT_PATCH); idle(50); release(BT_PATCH);
    check(ui.menu == 1, "PATCH held opens the menu");
#if SMK_MESH_BUILD
    for (i = 0; i < MS_COUNT; i++) {
        ui.menu_sel = MS_FIRST[i];
        ui.force = 1;
        snprintf(n, sizeof n, "menu-%s", MS_NAME[i]);
        shot(n);
        if (i > 0u && i + 1u < MS_COUNT) {         /* (not SCREEN: its COLOR and KNOB LAYOUT would change the rest) */
            for (j = 4; j < 8u; j++) turn(j, 1);       /* (K5-K8: the rows; K2 would change the section) */
            snprintf(n, sizeof n, "menu-%s-turned", MS_NAME[i]);
            shot(n);
        }
        sane(n);
    }
#endif
    press(BT_PATCH); idle(50); release(BT_PATCH);
    check(ui.menu == 0, "PATCH held again closes it");
#if SMK_MESH_BUILD
    /* the units: a voice into AUDIO IN (both inputs VOICE > BOTH), track 3 holding A3 as the carrier; each mode's output
     * and, chained, the head unit's output reaching the other's input */
    {
        static const struct { int v, h, par, hv; const char *name; } M[] = {
            {0, 0, 0, 0, "neither (the MS voice dry, MS LEVEL up)"}, {1, 0, 0, 0, "VOC"}, {0, 1, 0, 0, "HARM"},
            {1, 1, 1, 0, "PARALLEL"}, {1, 1, 0, 0, "CHAIN VOC > HARM"}, {1, 1, 0, 1, "CHAIN HARM > VOC"}};
        uint32_t m;
        uin_mode = 1u;
        uin.alt = 1u;
        mesh_v[MID_INPAIR] = 1;
        voc_inl = voc_inr = VR_VOX;
        host_feed = 1;
        trk_note_on(&trk[VOC_TRK], 57u, 100u);
        for (m = 0; m < sizeof M / sizeof M[0]; m++) {
            int32_t pk = 0;
            mesh_v[MID_VOCON] = (int16_t)M[m].v, mesh_v[MID_HARMON] = (int16_t)M[m].h;
            mesh_v[MID_CHAIN] = (int16_t)M[m].par, mesh_v[MID_ORDER] = (int16_t)M[m].hv;
            mesh_v[MID_LMS] = (int16_t)(M[m].v || M[m].h ? 0 : 100);   /* (item 14: neither unit, the MS voice is MS
                                                         * LEVEL's; its default 0) */
            mz_units_apply();
            idle(40);
            host_e_clear();
            for (j = 0; j < 30u; j++) {
                frame();
                for (i = 0; i < VOC_MAXN; i++) {
                    int32_t a = mesh_cb[0][i] < 0 ? -mesh_cb[0][i] : mesh_cb[0][i], b = mesh_cb[1][i] < 0 ? -mesh_cb[1][i] : mesh_cb[1][i];
                    pk = a > pk ? a : pk, pk = b > pk ? b : pk;
                }
            }
            printf("mesh: units %-38s out rms %9.1f  chain %u  head's peak into the other %6d\n", M[m].name, host_rms(),
                   mesh_ch, pk);
            snprintf(n, sizeof n, "units-%u", m);
            shot(n);
            check(host_rms() > 1.0, M[m].name);
            if (M[m].v && M[m].h && !M[m].par)
                check(mesh_ch == (M[m].hv ? MCH_HV : MCH_VH) && pk > 100, "  .. chained: the head unit feeds the other");
            else
                check(mesh_ch == MCH_OFF, "  .. not chained");
        }
        mesh_v[MID_LMS] = 0;
        /* item 14 (the owner, 2026-12-06: "we can't just use MS to hear the MS voice"): bank A's MS is the dry MS voice
         * beside the vocoder, VOC the vocoded voice alone, each with its own meter; both down, track 3 is silent */
        {
            static const struct { int16_t voc, ms; const char *n; } L[] = {{100, 0, "VOC 100, MS 0"},
                {0, 100, "VOC 0, MS 100"}, {100, 100, "VOC 100, MS 100"}, {0, 0, "VOC 0, MS 0"}};
            double r[4];
            int32_t vp[4], mp[4];
            int16_t lv0 = trk[VOC_TRK].p[P_LEVEL];
            uint32_t q;
            mesh_v[MID_VOCON] = 1, mesh_v[MID_HARMON] = 0, mesh_v[MID_CHAIN] = mesh_v[MID_ORDER] = 0;
            mz_units_apply();
            idle(10);
            trk_note_on(&trk[VOC_TRK], 57u, 100u);       /* (the carrier again: a mode change lets track 3's voices go) */
            for (q = 0; q < 4u; q++) {
                trk[VOC_TRK].p[P_LEVEL] = L[q].voc, mesh_v[MID_LMS] = L[q].ms;
                idle(20);
                host_e_clear();
                vp[q] = mp[q] = 0;
                for (j = 0; j < 30u; j++) {
                    frame();
                    vp[q] = msd.vpk > vp[q] ? msd.vpk : vp[q], mp[q] = msd.pk > mp[q] ? msd.pk : mp[q];
                }
                r[q] = host_rms();
                printf("mesh: levels %-18s out rms %9.1f  VOC meter %7d  MS meter %7d\n", L[q].n, r[q], vp[q], mp[q]);
            }
            check(r[0] > 1.0 && vp[0] > 0 && mp[0] == 0, "item 14: VOC up, MS down: the vocoder alone, VOC's meter only");
            check(r[1] > 1.0 && mp[1] > 0 && vp[1] == 0, "item 14: VOC down, MS up: the MS voice heard alone, MS's meter only");
            check(r[2] > r[0] && r[2] > r[1], "item 14: both up: the vocoder and the dry MS voice together");
            check(r[3] < 1.0 && vp[3] == 0 && mp[3] == 0, "item 14: both down: track 3 silent");
            trk[VOC_TRK].p[P_LEVEL] = lv0, mesh_v[MID_LMS] = 0;
        }
        /* item 14: a project saved before it (MS LEVEL did nothing, kept at 100) loads as it sounded */
        {
            int ok1, ok2, ok3;
            int16_t a, b, c;
            mprj_capture();
            check(mprj.rsv == MPRJ_REV, "item 14: a project saved now carries its revision");
            mprj.rsv = 0, mprj.mv[MID_LMS] = 100, mprj.mv[MID_VOCON] = 1, mprj.sum = mst_sum(&mprj, sizeof mprj);
            ok1 = mprj_ok(), a = mprj.mv[MID_LMS];
            mprj.rsv = 0, mprj.mv[MID_LMS] = 100, mprj.mv[MID_VOCON] = 0, mprj.mv[MID_LVOC] = 90;
            mprj.sum = mst_sum(&mprj, sizeof mprj);
            ok2 = mprj_ok(), b = mprj.mv[MID_LMS];
            mprj.mv[MID_LMS] = 77, mprj.sum = mst_sum(&mprj, sizeof mprj);
            ok3 = mprj_ok(), c = mprj.mv[MID_LMS];
            check(ok1 && ok2 && ok3 && a == 0 && b == 90 && c == 77 && mprj.rsv == MPRJ_REV,
                  "item 14: an older project: VOC on, MS 0 (no dry voice added); VOC off, MS at VOC's level; a new one kept");
        }
        /* item 15: bank F, each input's level under its TRIM as the voice comes in */
        fb_set(5);
        idle(10);
        printf("mesh: bank F meters: IN 1 %u (peak %u)  IN 2 %u (peak %u)\n", mtr_lv[0], mtr_pk[0], mtr_lv[1], mtr_pk[1]);
        check(fb_open && mtr_lv[0] > 0 && mtr_lv[1] > 0, "item 15: bank F: both inputs metered under their TRIMs");
        shot("faderbank-F-trims");
        tap(BT_FB);
        idle(2);
        /* item 16 (the owner's "split" inputs were both VOICE > BOTH UNITS): HOME shows which inputs each unit hears,
         * the INPUT menu's guide says when two inputs share one */
        {
            int16_t pair = mesh_v[MID_INPAIR];
            uint16_t gc;
            int ok1, ok2, ok3;
            mesh_v[MID_INPAIR] = 0;
            mesh_v[MID_VOCON] = mesh_v[MID_HARMON] = 1, mesh_v[MID_CHAIN] = 1, mesh_v[MID_ORDER] = 0;
            mz_units_apply();
            voc_inl = VR_T3, voc_inr = VR_HARM;
            idle(5);
            ok1 = mesh_unit_in(0) == 1u && mesh_unit_in(1) == 2u && !strcmp(mi_guide(MI_VINL, 1), "VOCODER") &&
                  !strcmp(mi_guide(MI_VINR, 1), "HARMONISER");
            shot("home-inputs-split");
            voc_inl = voc_inr = VR_VOX;
            idle(5);
            ok2 = mesh_unit_in(0) == 3u && mesh_unit_in(1) == 3u && !strcmp(mi_guide(MI_VINL, 0), "BOTH HEAR") &&
                  !strcmp(mi_guide(MI_VINR, 1), "IN 1 + IN 2");
            shot("home-inputs-both");
            voc_inl = VR_VOX, voc_inr = VR_T3;
            idle(5);
            ok3 = mesh_unit_in(0) == 3u && mesh_unit_in(1) == 1u && !strcmp(mi_guide(MI_VINR, 0), "VOC HEARS");
            (void)gc;
            printf("mesh: inputs: split %d, both %d, shared VOC %d (guide '%s' '%s')\n", ok1, ok2, ok3, mi_guide(MI_VINR, 0),
                   mi_guide(MI_VINR, 1));
            check(ok1 && ok2 && ok3, "item 16: HOME and the INPUT guide show which inputs each unit hears");
            voc_inl = voc_inr = VR_VOX, mesh_v[MID_INPAIR] = pair;
            mesh_v[MID_VOCON] = 1, mesh_v[MID_HARMON] = 0, mesh_v[MID_CHAIN] = 0;
            mz_units_apply();
            idle(5);
        }
        /* item 22 (the owner, 2026-12-06: clicks routing IN 1): a route change fades the channel out of the old
         * destination, then into the new one, not a step */
        {                                                /* (a block at a time: the host's half buffer is 8 of them) */
            uint32_t k, cu[5];
            int32_t g[5], st = 0, prev, mx = 0;
            int16_t pair = mesh_v[MID_INPAIR];
            mesh_v[MID_INPAIR] = 0;                      /* (STEREO PAIR off: IN 2 its own route) */
            voc_inl = voc_inr = VR_T3;
            host_ms(20);
            prev = voc_in[CTL - 1u];
            voc_inl = VR_HARM;
            for (k = 0; k < 5u; k++) {
                uint32_t s;
                felucca_dbg.in_audio = 1;
                audio_block(abuf, CTL);
#if MIX_PIPE
                mix_tail_wait();
#endif
                felucca_dbg.in_audio = 0;
                cu[k] = uin_cur[0], g[k] = uin_rg[0];
                for (s = 0; s < CTL; s++) {             /* (the vocoder's voice, sample to sample: the largest step) */
                    int32_t v = voc_in[s], d = v - prev;
                    d = d < 0 ? -d : d, st = d > st ? d : st, prev = v;
                    mx = (v < 0 ? -v : v) > mx ? (v < 0 ? -v : v) : mx;
                }
            }
            printf("mesh: route fade, a block each: on %u %u %u %u %u  gain %d %d %d %d %d  (voice: peak %d, largest step %d)\n",
                   cu[0], cu[1], cu[2], cu[3], cu[4], g[0], g[1], g[2], g[3], g[4], mx, st);
            check(cu[0] == UD_T3 && g[0] == 16384 && cu[1] == UD_T3 && g[1] == 0 && cu[2] == UD_HARM && g[2] == 16384 &&
                  g[3] > g[2] && g[4] == 32768 && uin_cur[1] == UD_T3 && uin_rg[1] == 32768,   /* (block 4: the host's ring runs dry) */
                  "item 22: IN 1's route change: out of the vocoder (1.45 ms), switched silent, into the harmoniser");
            voc_inl = voc_inr = VR_VOX, mesh_v[MID_INPAIR] = pair;
            host_ms(10);
        }
        /* items 1-5 (the owner, 2026-12-05 / 06): HOME's pads 9-12 the lanes' meters and MUTEs (LOOP, STUTTER, REVERSE,
         * STOP gone to the punch page), 13-16 in the knob colours, a legend while the pads are used */
        {
            uint32_t ln0, k, pk_ = 0;
            int m1, m2, m3, m4, pr = 0;
            int32_t vp, mp;
            uint8_t c[3];
            mesh_go(MZ_HOME);
            idle(2);
            mesh_v[MID_VOCON] = 1, mesh_v[MID_HARMON] = 0, mesh_v[MID_CHAIN] = mesh_v[MID_ORDER] = 0;
            mz_units_apply();
            idle(10);
            trk_note_on(&trk[VOC_TRK], 57u, 100u);
            ln0 = mz_at(0);
            pad_tap(8), m1 = mz_muted(ln0);
            pad_tap(8), m2 = mz_muted(ln0);
            pad(8, 100);
            for (k = 0; k < 40u; k++)
                frame(), pr |= punch.req >= 0;
            m3 = mz_muted(ln0);
            pad(8, 0);
            idle(2);
            m4 = mz_muted(ln0);
            check(ln0 == LN_VOC && m1 && !m2 && m3 && !m4 && !pr,
                  "items 4-5: pad 9 taps lane 1's MUTE on and off; held, a momentary mute; no LOOP punch-in any more");
            trk[VOC_TRK].p[P_LEVEL] = 100, mesh_v[MID_LMS] = 100;
            mz_mute_set(LN_VOC, 1);
            idle(20);
            for (k = 0, vp = mp = 0; k < 30u; k++)
                frame(), vp = msd.vpk > vp ? msd.vpk : vp, mp = msd.pk > mp ? msd.pk : mp;
            m1 = vp == 0 && mp > 0;
            shot("home-voc-muted");
            mz_mute_set(LN_VOC, 0), mz_mute_set(LN_MS, 1);
            idle(20);
            for (k = 0, vp = mp = 0; k < 30u; k++)
                frame(), vp = msd.vpk > vp ? msd.vpk : vp, mp = msd.pk > mp ? msd.pk : mp;
            m2 = vp > 0 && mp == 0 && trk[1].p[P_MUTE];
            printf("mesh: lane mutes: VOC muted -> MS heard %d; MS muted -> VOC heard, MS and LINE silent %d\n", m1, m2);
            check(m1 && m2, "item 4: VOC's MUTE silences the vocoder only, MS's the dry MS voice and the LINE");
            pad_tap(10);                                 /* (lane 3, MS: its MUTE off again, the legend up) */
            mz_mute_set(LN_HARM, 1);
            idle(3);
            shot("home-legend");
            mz_pad_rgb(12, c);
            check(c[0] == 137u * 25u / 100u && c[1] == 180u * 25u / 100u && padled_rgb[12] == ((uint32_t)c[1] << 16 | (uint32_t)c[0] << 8 | c[2]) &&
                  !mz_muted(LN_MS) && mz_legend_on(), "item 2: pad 13 (HALF) under K5 in its Blue, 25% at rest; the legend up");
            idle(150);
            check(!mz_legend_on(), "item 3: the legend gives the strip back 2 s after the last pad");
            mz_mute_set(LN_HARM, 0), mesh_v[MID_LMS] = 0;
            (void)pk_;
        }
        host_feed = 0;
        /* the LINE filters an input (the owner, 2026-12-06: "cutoff does nothing, sweep is mainly volume"): IN 1 + 2
         * to the LINE (track 2), PATH FILTER; the output with the LPF shut and open, the HPF open and shut */
        {
            static const struct { int16_t lp, hp; const char *n; } F[] = {{127, 0, "LPF open, HPF open"},
                {0, 0, "LPF shut"}, {40, 0, "LPF 40"}, {127, 127, "HPF shut"}};
            double r[4];
            uint32_t f;
            mesh_v[MID_VOCON] = mesh_v[MID_HARMON] = 0;
            mz_units_apply();
            voc_inl = voc_inr = VR_T2;
            host_feed = 1;
            mesh_set(MID_LINE + MID_PATH, 1), mesh_set(MID_LINE + MID_TYPE, 0);
            mesh_set(MID_LINE + MID_LPPEAK, 0), mesh_set(MID_LINE + MID_HPPEAK, 0);
            mesh_set(MID_LINE + MID_SWEEP, 0), mesh_set(MID_LINE + MID_LPMG, 0), mesh_set(MID_LINE + MID_HPMG, 0);
            for (f = 0; f < 4u; f++) {
                mesh_set(MID_LINE + MID_LPCUT, F[f].lp), mesh_set(MID_LINE + MID_HPCUT, F[f].hp);
                idle(20);
                host_e_clear();
                idle(30);
                r[f] = host_rms();
                printf("mesh: LINE %-20s out rms %9.1f\n", F[f].n, r[f]);
            }
            check(r[1] < r[0] * 0.1 && r[2] < r[0] * 0.7, "LINE: the LPF closing takes the input down (shut: under -20 dB)");
            check(r[3] < r[0] * 0.3, "LINE: the HPF closing takes the input down");
            mesh_set(MID_LINE + MID_LPCUT, 127), mesh_set(MID_LINE + MID_HPCUT, 0);
            mesh_set(MID_LLINE, 0);                      /* item 14: bank A's LINE is track 2's LEVEL */
            idle(20);
            host_e_clear();
            idle(30);
            printf("mesh: LINE fader 0                out rms %9.1f\n", host_rms());
            check(trk[1].p[P_LEVEL] == 0 && host_rms() < r[0] * 0.01, "item 14: bank A's LINE at 0 silences the LINE");
            mesh_set(MID_LLINE, 100);
            voc_inl = VR_VOX, voc_inr = VR_VOX;
            host_feed = 0;
        }
        /* the ARP on the HARM lane plays as keys (the owner, 2026-12-06): three pads' intervals hold the three voices;
         * every ARP note still gets a voice (a pad's gives way), and the pad has it back when the note ends */
        {
            uint32_t v, got = 0, back = 0, k;
            mesh_v[MID_VOCON] = 0, mesh_v[MID_HARMON] = 1;
            mz_units_apply();
            idle(20);
            trk[0].held[0] = 60, trk[0].nheld = 1, mal[1].v[MA_SRC] = MAS_OFF;   /* (the lane's own arp idle, a key
                                                         * held so it lets the notes played here sound) */
            hm_src = HM_SP;
            hm_note_on(55, HM_SP), hm_note_on(59, HM_SP), hm_note_on(62, HM_SP);
            hm_src = 0;
            host_ms(10);
            for (k = 0; k < 4u; k++) {
                uint32_t nt = 67u + 2u * k;
                hm_src = HM_SQ;                          /* (as arp_tick runs: seq.c) */
                ma_play(&trk[0], 1, nt, 100, 16u * BEAT_U);
                hm_src = 0;
                host_ms(10);                             /* (a taken voice fades out first: HM_SWB blocks) */
                for (v = 0; v < 3u; v++)
                    got += hm.note[v] == nt;
                hm_src = HM_SQ;
                ma_end_all(&trk[0], 1);
                hm_src = 0;
                host_ms(10);
            }
            idle(10);
            for (v = 0; v < 3u; v++)
                back += hm.note[v] == 55u || hm.note[v] == 59u || hm.note[v] == 62u;
            printf("mesh: arp on HARM: %u of 4 notes got a voice over three pads; %u pads' voices back\n", got, back);
            check(got == 4u, "arp on the HARM lane: its notes take voices as keys (the pads' intervals give way)");
            check(back == 3u, "arp on the HARM lane: the pads' intervals come back when its notes end");
            hm_src = HM_SP;
            hm_note_off(55, HM_SP), hm_note_off(59, HM_SP), hm_note_off(62, HM_SP);
            hm_src = 0;
            trk[0].nheld = 0;
        }
        mesh_v[MID_VOCON] = mesh_v[MID_HARMON] = 0;
        mz_units_apply();
        idle(20);
    }
    arp_test();                                          /* (after the units: their levels as the build before) */
    ma_defaults(0), ma_defaults(1);
    for (i = 0; i < NTRK; i++)
        trk[i].nheld = 0;
    idle(20);
#endif
    /* random use */
    for (i = 0; i < 20000u; i++) {
        uint32_t r = rnd(10);
        if (r < 3u) { uint32_t b = rnd(18); if (b != BT_REC) tap(b); }
        else if (r < 5u) turn(rnd(8), (int32_t)rnd(9) - 4);
        else if (r < 7u) pad_tap(rnd(16));
        else if (r < 8u) fader(rnd(4), rnd(128));
        else if (r < 9u) { uint32_t b = rnd(18); if (b != BT_REC) { press(b); turn(rnd(8), (int32_t)rnd(5) - 2); pad_tap(rnd(16)); release(b); } }
        else idle(1);
        if (host_lcd_bad || host_fl_bad) { snprintf(n, sizeof n, "fuzz-%u", i); shot(n); sane(n); }
    }
    shot("after-fuzz");
    check(fails == 0, "every screen in bounds, no flash write outside the store, through 20000 random steps");
    return fails != 0;
}
