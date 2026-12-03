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
static void host_audio_half(void)                 /* one half buffer, as fm1_alnk0_irq renders it (one core) */
{
    uint32_t b;
    felucca_dbg.in_audio = 1;
    for (b = 0; b < HALF_FRAMES; b += CTL)
        audio_block(abuf + 2u * b, CTL);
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
    press(BT_PARA); shot("para-held");
    for (j = 0; j < 8u; j++) turn(j, 5);
    shot("para-held-turned"); release(BT_PARA);
    press(BT_PATCH); shot("patch-held"); release(BT_PATCH);
    /* the fader banks, every one */
    for (i = 0; i < 8u; i++) {
        tap(BT_FB);
        for (j = 0; j < 4u; j++) fader(j, 30u * j + 10u);
        snprintf(n, sizeof n, "faderbank-%u", i);
        shot(n);
        tap(BT_RIGHT);
        sane(n);
    }
    tap(BT_FB);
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
