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
    /* the kept pages (mesh-ui-spec.md 1a: restyled): ARP's two, a knob turned; GLOBAL's every page; PERFORM (lane 4,
     * a second tap); the layers held: GLOBE, NOTE REPEAT, SCALE */
    tap(BT_ARP); turn(5, 1); shot("arp-1-turned"); tap(BT_RIGHT); shot("arp-2"); tap(BT_ARP);
    tap(BT_SCALE); tap(BT_RIGHT); shot("scale-2"); tap(BT_SCALE);
    tap(BT_GLOBE);
    for (i = 0; i < 7u; i++) {
        snprintf(n, sizeof n, "global-%u", i + 1u);
        shot(n);
        sane(n);
        tap(BT_RIGHT);
    }
    tap(BT_GLOBE);
    pad_tap(3); pad_tap(3); shot("perform"); turn(4, 2); shot("perform-turned");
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
            {0, 0, 0, 0, "neither (the voice on track 3, dry)"}, {1, 0, 0, 0, "VOC"}, {0, 1, 0, 0, "HARM"},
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
        host_feed = 0;
        mesh_v[MID_VOCON] = mesh_v[MID_HARMON] = 0;
        mz_units_apply();
        idle(20);
    }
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
