/* SPDX-License-Identifier: GPL-3.0-only
 * SMK-37 Pro: Copyright (C) 2026 M. Geisler (genkigenki/makkuro) */
/* The FADER BANK screen: the four banks, the active one lit, what faders 1..4 set (track colours).
 * FADER BANK opens it and then steps the bank, as < > and SELECT (K2, or K6) do; PATCH closes it, or it closes by itself. */
#if SMK_MESH_BUILD
#include "mesh_id.h"
/* Mewcoder Mesh (mesh-ui-spec.md §6): seven banks of Mesh IDs; B, C and the first of G the open patch's (CARRIER or
 * LINE, as PARA last flipped); a fader picks up its ID's value (main.c smk_faders: the position compared, no jump) */
static const char *const FB_NAME[7] = {"LEVELS", "MS FILTER", "MS ENV", "HARM", "SENDS", "INPUT", "SWEEPS"};
static const uint8_t MESH_FB[7][4] = {{MID_LVOC, MID_LHARM, MID_LMS, MID_LLINE},
                                      {MID_LPCUT, MID_LPPEAK, MID_LPEG, MID_HPCUT},
                                      {MID_E2ATK, MID_E2DEC, MID_E2SUS, MID_E2REL},
                                      {MID_HMIC1, MID_HMIC2, MID_HMIC3, MID_HFB},
                                      {MID_SVOC, MID_LINE + MID_FXSEND, MID_SMS, MID_FXRET},   /* (§11.3: VOC>STG LINE>STG VOC>REV STG RET) */
                                      {MID_TRIML, MID_TRIMR, MID_HVIN, MID_VBYP},   /* (DRY: the vocoder's BYPASS, the voice dry; item 14) */
                                      {MID_SWEEP, MID_LINE + MID_SWEEP, MID_SLOTA, MID_SLOTB}};
static uint32_t mesh_fb_id(uint32_t b, uint32_t i)
{
    uint32_t id = MESH_FB[b % 7u][i & 3u];
    if (b % 7u == 0u && (i & 3u) < 2u && mesh_v[MID_ORDER])   /* (A: faders 1 and 2 the units as HOME's lanes 1 and 2,
                                                         * ORDER swapping them: mesh_ui.c mz_at; the owner, 2026-12-06) */
        id = (i & 3u) ? MID_LVOC : MID_LHARM;
    return (b % 7u == 1u || b % 7u == 2u) ? id + mesh_patch_base() : id;
}
static uint32_t mesh_pos(uint32_t id)              /* the ID's value as a fader position, 0 .. 127 */
{
    const mesh_id_t *m = mesh_id(id);
    int32_t r = m ? m->d.max - m->d.min : 0;
    return r > 0 ? (uint32_t)((mesh_get(id) - m->d.min) * 127 + r / 2) / (uint32_t)r : 0u;
}
#else
static const char *const FB_NAME[8] = {"LEVEL", "FILTER", "REVERB", "DELAY", "HARM", "LANE", "IN", "RING"};   /* (SEND: SENDS was wider than
                                                    * a sixth of the screen) */
#endif
static const param_desc_t FB_NONE = {"--", F_PCT, 0, 0, 0, 0, 0};   /* (a fader with nothing to set: min == max) */
/* (FB_N, the banks, and the pin and PICKUP state: ui_input.c; a test that includes this file alone: four banks, and
 * the state here) */
#ifndef SMK_FB_STATE
static uint8_t fb_pin, smk_fpos[4], smk_flive;
#endif
#ifndef FB_N
#define FB_N 4u
#endif
#ifndef FB_KIND
#define FB_KIND(b) ((b) % FB_N)
#endif
static uint8_t fb_open;
static uint8_t fb_page, fb_home;                   /* the page it came up over (another page closes it) */
/* (fb_pin: ui_input.c, beside smk_fbank) */
static uint32_t fb_t, fb_frame;                    /* last action (ms); the frame drawn last */

static int fb_shown(void)
{
    return fb_open && !ui.menu && ui.layer == LY_PLAY && !ui.hold_kind;
}
static void fb_set(uint32_t b)                     /* bank b, the screen up */
{
    smk_fbank = (uint8_t)(b % FB_N);
    smk_fbank_new = 1;
    if (!fb_open)
        fb_page = ui.page, fb_home = ui.home;
    fb_open = 1;
    fb_t = fm1_ms;
    ui.force = 1;
}
static void fb_close(void) { fb_open = 0, fb_pin = 0; }
/* a fader moved (main.c smk_faders): the screen up (it stays until closed), so what the fader set is seen */
static void fb_touch(void)
{
    if (!fb_open)
        fb_open = 1, fb_page = ui.page, fb_home = ui.home, ui.force = 1;
    fb_t = fm1_ms;
}
/* no time-out (the owner, 2026-11-13: "out of keeping with other UI screen behaviours"): it stays until FADER BANK is
 * tapped again, or another screen comes: the menu, a layer, a hold to confirm, another page */
static void fb_expire(void)
{
    if (fb_open && (ui.menu || ui.layer != LY_PLAY || ui.hold_kind || ui.page != fb_page || ui.home != fb_home))
        fb_open = 0, fb_pin = 0, ui.force = 1;
}
static int fb_left(void)                           /* drawn last frame, not now: the page needs a redraw */
{
    int l = fb_frame && fb_frame + 1u == ui.frame;
    if (l)
        fb_frame = 0;
    return l;
}

#if SMK_UAC_IN_PROBE && SMK_HARM_BUILD
/* LANE RATE (bank E column 4, harmoniser-spec.md §13x): the fader shows the four lanes' settings (HOME > LANE RATE):
 * all 22K, all 44.1K, or MIXED (dim: it sets nothing until the lanes agree). A change made in the menu leaves the fader
 * waiting to pick up its new value (the place kept in its half, else the half's middle) */
static uint8_t fb_lr_seen = 0xFFu;
static int fb_lrate(void)                              /* 1 all 22K, 0 all 44.1K, -1 mixed */
{
    uint32_t r = hm_lrate & 15u;
    int u = r == 15u ? 1 : r == 0u ? 0 : -1;
    if (r != fb_lr_seen) {
        if (fb_lr_seen != 0xFFu)
            smk_flive &= (uint8_t)~8u;
        fb_lr_seen = (uint8_t)r;
    }
    if (u >= 0 && (hm_r22v >= 64) != (u == 1))
        hm_r22v = u ? 96 : 32;
    return u;
}
static void fb_lrate_set(uint32_t v)                   /* the fader moved (main.c): every lane */
{
    hm_r22v = (int16_t)(v > 127u ? 127u : v);
    hm_lrate = hm_r22v >= 64 ? 15u : 0u;
    fb_lr_seen = hm_lrate;
}
#endif
#if SMK_CEM
/* RING (the last bank, cem-filter-spec.md §5d): a track whose sound takes it, ANALOG (osc 1 x osc 2) or one playing an
 * input (x a sine at its last note); the drums, the vocoder, the harmoniser and the other engines: none (its value kept) */
static int fb_ring_ok(uint32_t i)
{
    const track_t *t = &trk[i % NTRK];
    if (i >= 3u)
        return 0;
#ifdef SMK_HARM
    if (HM_T(t))
        return 0;
#endif
    if (i < VOC_TRK && VOC_TRK_IN(i))
        return 1;
    if (VOC_TRK_AUDIO(t))
        return voc_mode % VM_N != VM_SAW;
    return ENGINES[t->engine % NENGINES] == &ENG_ANALOG;
}
#endif
/* what fader i sets in bank b (main.c smk_faders) */
#if SMK_MESH_BUILD
static const param_desc_t *fb_param(uint32_t b, uint32_t i, int16_t **vp)
{
    static int16_t pos[4] __attribute__((section(".pool")));   /* (.data + .bss is full: the pool) */
    static param_desc_t d[4] __attribute__((section(".pool")));
    uint32_t id = mesh_fb_id(b, i);
    const mesh_id_t *m = mesh_id(id);
    pos[i & 3u] = (int16_t)mesh_pos(id);
    *vp = &pos[i & 3u];
    if (!m)
        return &FB_NONE;
    d[i & 3u] = (param_desc_t){m->d.label, F_PCT, 0, 127, 0, 0, 0};
    return &d[i & 3u];
}
#else
static const param_desc_t *fb_param(uint32_t b, uint32_t i, int16_t **vp)
{
    static const uint8_t TID[4] = {P_LEVEL, P_TFLT, P_REV, P_DLY}, GID[4] = {G_DRLVL, 0, G_DRREV, G_DRDLY};
    b = FB_KIND(b);
#if SMK_CEM
    if (b == FB_RING) {
        static const param_desc_t RING = {"RING", F_PCT, 0, 127, 0, 0, 0};
        static int16_t rz;
        if (!fb_ring_ok(i)) {
            *vp = &rz;
            return &FB_NONE;
        }
        *vp = &smk_ring[i & 3u];
        return &RING;
    }
#endif
#if SMK_UAC_IN_PROBE && SMK_HARM_BUILD
    static int16_t zero, hv[4];
    if (b == 4u) {                                 /* E, HARM: PITCH (semitones, fb_draw), FEEDBACK, VOICE IN, LANE RATE */
        static const param_desc_t PIT = {"PITCH", F_BIPCT, -64, 63, 0, 0, 0}, PCT = {"HARM", F_PCT, 0, 127, 0, 0, 0};
        if (i == 0u) {
            *vp = &hm_pitch;
            return &PIT;
        }
        if (i == 2u) {
            hv[0] = (int16_t)hm_send[0];
            *vp = &hv[0];
        } else if (i == 3u) {                      /* LANE RATE: every lane 44.1 / 22K (§13x; WET / DRY moved to F's T1
                                                     * column, §13p); the lanes set apart in the menu: dim, MIXED */
            if (fb_lrate() < 0) {
                *vp = &zero;
                return &FB_NONE;
            }
            *vp = &hm_r22v;
        } else {
            *vp = &hm_fb;
        }
        return &PCT;
    }
    if (b == 6u) {                                 /* G, LANE IN (§14): each lane's input level (T1's: VOICE IN) */
        static const param_desc_t LIN = {"IN", F_DB, 0, 127, HM_LIN_0, 0, 0}, VIN = {"VOICE", F_PCT, 0, 127, 0, 0, 0};
        if (i == 0u) {
            hv[0] = (int16_t)hm_send[0];
            *vp = &hv[0];
            return &VIN;
        }
        *vp = &hm_lin[i & 3u];
        return &LIN;
    }
    if (b == 5u) {                                 /* F, SENDS: T2, T3, the drums into the harmoniser (T1: it) */
        static const param_desc_t SND = {"MIX", F_PCT, 0, 127, 0, 0, 0};   /* (each track's dry / harmony balance:
                                                     * 0 dry, 100 the harmony alone, §13o / §13p) */
        if (i == 0u) {                             /* T1: its balance (hm_wd, was bank E's WET / DRY) */
            *vp = &hm_wd;
            return &SND;
        }
        hv[i & 3u] = (int16_t)hm_send[i & 3u];
        *vp = &hv[i & 3u];
        return &SND;
    }
    if ((b == 1u || b == 3u) && i == 0u && (hm_on || hm_want)) {   /* HARMONY: T1 has no FILTER, no DELAY SEND (E) */
        *vp = &zero;
        return &FB_NONE;
    }
#endif
#if SMK_UAC_IN_PROBE && !SMK_CEM                       /* (the filter build: T3's FILTER on the vocoder's output, CARRIER
                                                        * CUTOFF in the menu only) */
    if (b == 1u && VOC_TRK_AUDIO(&trk[i]) && voc_mode % VM_N == VM_SAW) {   /* track 3 vocoding: CARRIER CUTOFF */
        static int16_t cut;
        static const param_desc_t CUT = {"CUTOFF", F_PCT, 0, 127, 127, 0, 0};
        cut = (int16_t)voc_cut;
        *vp = &cut;
        return &CUT;
    }
#endif
    if (i == TRK_DRUM && b != 1u) {
        *vp = &song.g[GID[b & 3u]];
        return &GP[GID[b & 3u]];
    }
    *vp = &trk[i].p[TID[b & 3u]];
    return &TP[TID[b & 3u]];
}

#endif
/* v (>= 0) with dec decimals and its leading zero: "0.5", "0.930" (libc.c fmt_fix writes ".5": its callers on the
 * FM-1 never pass less than 1, and it stays as it is there) */
static void fmt_fixz(char *b, uint32_t v, int dec)
{
    uint32_t p = 1;
    int k;
    for (k = 0; k < dec; k++)
        p *= 10u;
    if (v >= p) {
        fmt_fix(b, (int32_t)v, dec);
        return;
    }
    fmt_fix(b, (int32_t)(v + p), dec);                 /* ("1.5" for 0.5) */
    b[0] = '0';
}
/* fader i of bank b: its label (10) and its value with the unit (20), as this screen shows them (the HARMONY page's
 * header too: ui_hpage.c hp_fader); its descriptor, *vp its value */
#if SMK_MESH_BUILD
static const param_desc_t *fb_text(uint32_t b, uint32_t i, char *lab, char *v2, int16_t **vp)
{
    const param_desc_t *d = fb_param(b, i, vp);
    uint32_t id = mesh_fb_id(b, i);
    str_cpy(lab, d->label, 10);
    {
        char t[20];
        mesh_text(id, t, sizeof t);
        mi_units(t, v2, 20);                           /* (dB, Hz, ms in their case) */
    }
    if (!mesh_live(id) && str_len(v2) + 2u < 20u)
        str_cpy(v2 + str_len(v2), " *", 20 - str_len(v2));   /* (* : kept, not sounding until its build) */
    return d;
}
#else
static const param_desc_t *fb_text(uint32_t b, uint32_t i, char *lab, char *v2, int16_t **vp)
{
    char val[12];
    const char *unit = "";
    const param_desc_t *d = fb_param(b, i, vp);
    b = FB_KIND(b);
    str_cpy(lab, i == TRK_DRUM ? "DRUMS" : "TRACK 1", 10);
    if (i != TRK_DRUM)
        lab[6] = (char)('1' + i);
#if SMK_UAC_IN_PROBE
#if !SMK_CEM
    if (b == 1u && VOC_TRK_AUDIO(&trk[i]) && voc_mode % VM_N == VM_SAW)
        str_cpy(lab, "T3 CUTOFF", 10);
#endif
    if (b == 4u) {
        static const char *const HL[4] = {"PITCH", "FEEDBACK", "VOICE IN", "LANE RATE"};
        str_cpy(lab, HL[i & 3u], 10);
    }
    if (b == 5u) {
        static const char *const SL[4] = {"T1: HARM", "T2 LANE", "T3 LANE", "DRUM LANE"};   /* (Stage 1c: each a lane's
                                                         * input, 0 off) */
        str_cpy(lab, SL[i & 3u], 10);
    }
    if (d == &FB_NONE && b != 5u && b != 4u
#if SMK_CEM
        && b != FB_RING                                /* (RING: the track's name; "--" where its sound takes none) */
#endif
        )
        str_cpy(lab, "T1: HARM", 10);
#endif
    param_format(d, **vp, val, &unit);
    if (d == &FB_NONE)
        str_cpy(val, b == 4u ? "MIXED" : "--", sizeof val), unit = "";
#if SMK_UAC_IN_PROBE
    if (b == 4u && i == 0u) {                          /* PITCH in semitones (smk_harm.h hm_ratios: -24 .. +12) */
        int32_t f = **vp, t10 = f < 0 ? f * 240 / 64 : f * 120 / 63;
        val[0] = t10 > 0 ? '+' : t10 < 0 ? '-' : ' ';
        fmt_fixz(val + 1, (uint32_t)(t10 < 0 ? -t10 : t10), 1);   /* ("0.0", not ".0") */
        unit = " ST";
    }
    if (b == 4u && i == 3u)                            /* LANE RATE: the voices' rate (64 and up: 22K) */
        str_cpy(val, **vp >= 64 ? "22K" : "44.1K", sizeof val), unit = "";
#endif
    str_cpy(v2, val, 20);
    str_cpy(v2 + str_len(v2), unit, 20 - str_len(v2));
    return d;
}
#endif
#if SMK_UAC_IN_PROBE && SMK_HARM_BUILD
/* FADER BANK G's meters (harmoniser-spec.md §14): under each fader, its lane's input level as it plays, on the source's
 * scale, 2 dB a step from -42 to +6 dB: green, amber from -6 dB, red from +4 (the lane's limiter acts at +5); a red tick
 * at the end while that lane's limiter acts. Drawn alone, a row when its step changes, falling a step a frame */
static const int32_t FBM_TH[24] = {65379, 51932, 41251, 32767, 26028, 20675, 16422, 13045, 10362, 8231, 6538, 5193,
                                   4125, 3277, 2603, 2067, 1642, 1304, 1036, 823, 654, 519, 413, 328};   /* +6 .. -40 dB */
static uint8_t fbm_st[4] = {0xFFu, 0xFFu, 0xFFu, 0xFFu}, fbm_hold[4];   /* (the limiter's tick held ~0.3 s) */
static void fb_meters(uint32_t full)
{
    uint32_t i, lim = hm.llim;
    hm.llim = 0;
    for (i = 0; i < 4u; i++) {
        int32_t pk = hm.lmi[i], s = 0, k, w, y = 120 + 4 + (int32_t)i * 24 + 21;
        uint32_t st;
        hm.lmi[i] = 0;
        while (s < 24 && pk < FBM_TH[s])
            s++;
        st = (uint32_t)(24 - s);                       /* (0 none .. 24 at +6 dB) */
        if (fbm_st[i] != 0xFFu && !full && st < fbm_st[i])
            st = fbm_st[i] - 1u;                       /* (falling a step a frame) */
        if ((lim >> i) & 1u)
            fbm_hold[i] = 20u;
        else if (fbm_hold[i])
            fbm_hold[i]--;
        st |= (fbm_hold[i] ? 1u : 0u) << 7;
        if (!full && st == fbm_st[i])
            continue;
        fbm_st[i] = (uint8_t)st;
        cv_begin(204, 3, TE_G1);
        w = (int32_t)(st & 31u) * 204 / 24;
        for (k = 0; k < w; k += 4) {                   /* (in 4-px cells, each its zone's colour) */
            int32_t lev = k * 24 / 204;                /* (the step it stands for) */
            cv_rect(k, 0, w - k < 3 ? w - k : 3, 3, lev >= 23 ? TE_RED : lev >= 18 ? C_AMB : RGB(40, 200, 90));
        }
        if (st & 128u)
            cv_rect(198, 0, 6, 3, TE_RED);             /* (the limiter acting) */
        cv_blit(32, (uint32_t)y);
    }
}
#endif
#if SMK_MESH_BUILD && SMK_UAC_IN_PROBE
/* bank F's TRIMs (ROADMAP item 15; the owner, 2026-12-06: "we need to see the input signal when setting the trim"):
 * under faders 1 and 2, each side's input after its TRIM, as INPUT's meter (ui_menu.c mtr_*): green to -12 dBFS, amber
 * to -3, red above; the peak held; a white tick at -10, the level to aim for. Drawn alone, a row when it changes */
#define FBT_W 228
static uint8_t fbt_st[2][2] = {{0xFFu, 0xFFu}, {0xFFu, 0xFFu}};
static void fb_trims(uint32_t full)
{
    uint32_t c;
    mtr_update();
    for (c = 0; c < 2u; c++) {
        int32_t lv = mtr_lv[c] * FBT_W / MTR_W, pk = mtr_pk[c] * FBT_W / MTR_W, g = (MTR_W - 24) * FBT_W / MTR_W,
                a = (MTR_W - 6) * FBT_W / MTR_W, aim = (MTR_W - 20) * FBT_W / MTR_W;
        if (!full && fbt_st[c][0] == mtr_lv[c] && fbt_st[c][1] == mtr_pk[c])
            continue;
        fbt_st[c][0] = mtr_lv[c], fbt_st[c][1] = mtr_pk[c];
        cv_begin(FBT_W, 4, TE_G1);
        cv_rect(0, 0, lv < g ? lv : g, 4, RGB(70, 210, 100));
        if (lv > g)
            cv_rect(g, 0, (lv < a ? lv : a) - g, 4, RGB(255, 190, 0));
        if (lv > a)
            cv_rect(a, 0, lv - a, 4, RGB(255, 60, 60));
        cv_rect(aim, 0, 1, 4, C_WHITE);               /* (-10 dBFS: aim here) */
        if (pk > 1)
            cv_rect(pk - 2, 0, 2, 4, pk > a ? RGB(255, 60, 60) : pk > g ? RGB(255, 190, 0) : RGB(70, 210, 100));
        cv_blit(6, 86u + c * 38u + 18u);               /* (the row's: between its name and its bar) */
    }
}
#endif
static void fb_draw(void)
{
    static uint32_t shown;
    uint32_t b = smk_fbank % FB_N, i, half, sig = b * 7919u, nb = FB_N;
    int16_t *vp;
    if (fb_frame + 1u != ui.frame) {               /* another screen was up: all of it */
        lcd_fill(0, 0, 240, 240, C_BLACK);
        ui.force = 1;
    }
    fb_frame = ui.frame;
    for (i = 0; i < 4u; i++) {
        fb_param(b, i, &vp);
        sig = sig * 31u + (uint32_t)(*vp + 200);
        sig = sig * 31u + smk_fpos[i];             /* (the faders' places: the ticks, the arrows) */
    }
    sig = sig * 31u + smk_flive;
#if SMK_MESH_BUILD
    sig = sig * 31u + mesh_patch_base() + mesh_v[MID_ORDER];   /* (B, C: the open patch's name; A: the units' order) */
#endif
    sig = sig * 31u + nb;                          /* (the bank count and the labels, which change with HARMONY: E,
                                                    * T1 PITCH / FEEDBK; not only the values) */
#if SMK_UAC_IN_PROBE
    sig = sig * 31u + hm_on + (uint32_t)(voc_mode % VM_N) * 2u + (uint32_t)VOC_AUDIO_ON * 4u;
#endif
#if SMK_CEM
    sig = sig * 31u + (uint32_t)fb_ring_ok(0) + (uint32_t)fb_ring_ok(1) * 2u + (uint32_t)fb_ring_ok(2) * 4u;   /* (RING: which
                                                    * tracks take it, as engines and routes change) */
#endif
    if (!ui.force && sig == shown) {
#if SMK_MESH_BUILD && SMK_UAC_IN_PROBE
        if (b == 5u)
            fb_trims(0);                               /* (bank F: the inputs' meters, as they come in) */
#endif
#if SMK_UAC_IN_PROBE && SMK_HARM_BUILD
        if (b == 6u && !SMK_MESH_BUILD)
            fb_meters(0);                              /* (bank G: the lanes' meters, as they play) */
#endif
        return;
    }
    shown = sig;
#if SMK_MESH_BUILD
    for (half = 0; half < 2u; half++) {             /* (mesh-ui-spec.md 1a: the title a tag, the banks filled tabs, the
                                                     * faders tiles in their knob colours, the bar their position) */
        cv_begin(240, 120, C_BLACK);
        cv_oy = -(int32_t)(half * 120u);
        cv_rect(0, 0, text_w(&FONT_M, "FADER BANK") + 10, 20, TE_G4);
        cv_text(5, 1, &FONT_M, "FADER BANK", C_BLACK);
        cv_text(236 - text_w(&FONT_S, "< >  BANK"), 1, &FONT_S, "< >  BANK", TE_G3);
        for (i = 0; i < nb; i++) {                 /* the banks: A-G, the open one lit, its name under */
            int32_t bw = (int32_t)(240u / nb), x = (int32_t)i * bw + 2 + (int32_t)(240u % nb) / 2, on = i == b;
            char l[2] = {(char)('A' + i), 0};
            cv_rect(x, 24, bw - 4, 36, on ? C_WHITE : TE_G1);
            cv_text(x + (bw - 4) / 2 - text_w(&FONT_L, l) / 2, 25, &FONT_L, l, on ? C_BLACK : TE_G3);
        }
        {
            int32_t x = cv_text(4, 63, &FONT_M, FB_NAME[FB_KIND(b)], C_WHITE);
#if SMK_MESH_BUILD
            if (b == 1u || b == 2u)                    /* (B, C: the open patch they set, CARRIER or LINE as PARA last
                                                         * flipped; the owner, 2026-12-06) */
                cv_text(x + 8, 63, &FONT_M, mesh_patch_base() ? "LINE" : "CARRIER",
                        mesh_patch_base() ? RGB(170, 110, 240) : TE_G3);
#else
            (void)x;
#endif
        }
        for (i = 0; i < 4u; i++) {
            int32_t y = 86 + (int32_t)i * 38, w;
            char lab[10], v2[20];
            const param_desc_t *d = fb_text(b, i, lab, v2, &vp);
            char f[2] = {(char)('1' + i), 0};
            int32_t none = d == &FB_NONE, live = (smk_flive >> i) & 1u, t = clamp(*vp - d->min, 0, 127),
                    up = smk_fpos[i] < t, k;
            cv_rect(0, y, 240, 35, none ? TE_G1 : TE_DIM[i]);
            if (none) {                            /* (the chip: live, its colour; waiting, amber and an arrow the
                                                    * way to move the fader to the value the bank holds) */
                cv_rect(4, y + 3, 13, 18, TE_G2);
                cv_text(4 + (13 - text_w(&FONT_M, f)) / 2, y + 3, &FONT_M, f, TE_G1);
            } else if (live) {
                cv_rect(4, y + 3, 13, 18, TE_COL[i]);
                cv_text(4 + (13 - text_w(&FONT_M, f)) / 2, y + 3, &FONT_M, f, C_BLACK);
            } else {
                cv_rect(4, y + 3, 13, 18, C_AMB);
                for (k = 0; k < 5; k++)
                    cv_rect(10 - k, up ? y + 8 + k : y + 16 - k, 2 * k + 1, 1, C_BLACK);
            }
            cv_text(22, y + 3, &FONT_S, lab, none ? TE_G2 : C_WHITE);
            cv_text(236 - text_w(&FONT_M, v2), y + 3, &FONT_M, v2, none ? TE_G2 : C_WHITE);
            if (!none) {
                w = RATIO(d, *vp) * 228 / 1000;
                cv_rect(6, y + 26, 228, 4, TE_G1);
                cv_rect(6, y + 26, w < 1 ? 1 : w, 4, live ? TE_COL[i] : TE_G3);
                cv_rect(6 + (int32_t)smk_fpos[i] * 226 / 127, y + 23, 2, 10, C_WHITE);   /* (the fader) */
            }
        }
        cv_oy = 0;
        cv_blit(0, half * 120u);
    }
    if (0)
#endif
    for (half = 0; half < 2u; half++) {
        cv_begin(240, 120, C_BLACK);
        if (!half) {
            cv_text(4, 2, &FONT_L, "FADER BANK", C_WHITE);
            for (i = 0; i < nb; i++) {             /* the banks (six with HARMONY: 40 px each) */
                int32_t bw = (int32_t)(240u / nb), x = (int32_t)i * bw + 2, on = i == b, nw = text_w(&FONT_S, FB_NAME[FB_KIND(i)]);
                char l[2] = {(char)('A' + i), 0};
                cv_rect(x, 42, bw - 4, 74, on ? C_WHITE : TE_G2);
                if (!on)
                    cv_rect(x + 1, 43, bw - 6, 72, TE_G1);
                cv_text(x + (bw - 4) / 2 - text_w(&FONT_L, l) / 2, 48, &FONT_L, l, on ? C_BLACK : TE_G3);
                if (nw <= bw - 6 || on)                /* (a long name in a narrow box: the open bank's only) */
                    cv_text(x + (bw - 4) / 2 - nw / 2, 90, &FONT_S, FB_NAME[FB_KIND(i)], on ? C_BLACK : TE_G3);
            }
        } else {
            for (i = 0; i < 4u; i++) {             /* the faders: F1 TRACK 1 ... value, a bar */
                int32_t y = 4 + (int32_t)i * 24, w;
                char lab[10], v2[20];
                const param_desc_t *d = fb_text(b, i, lab, v2, &vp);
                char f[3] = {'F', (char)('1' + i), 0};
                {   /* PICKUP's box: live, filled in the track's colour; waiting, an amber outline and an arrow the way
                     * to move the fader (to the value the bank holds); nothing to set, dim */
                    int32_t none = d == &FB_NONE, live = (smk_flive >> i) & 1u, t = clamp(*vp - d->min, 0, 127),
                            up = smk_fpos[i] < t, k;
                    if (none) {
                        cv_rect(2, y - 1, 24, 18, TE_G1);
                        cv_text(4, y, &FONT_S, f, TE_G2);
                    } else if (live) {
                        cv_rect(2, y - 1, 24, 18, TE_COL[i]);
                        cv_text(4, y, &FONT_S, f, C_BLACK);
                    } else {
                        cv_rect(2, y - 1, 24, 1, C_AMB), cv_rect(2, y + 16, 24, 1, C_AMB);
                        cv_rect(2, y - 1, 1, 18, C_AMB), cv_rect(25, y - 1, 1, 18, C_AMB);
                        for (k = 0; k < 5; k++)        /* (a triangle, its point the way to go) */
                            cv_rect(14 - k, up ? y + 4 + k : y + 12 - k, 2 * k + 1, 1, C_AMB);
                    }
                    cv_text(32, y, &FONT_S, lab, none ? TE_G2 : TE_COL[i]);
                    cv_text(236 - text_w(&FONT_S, v2), y, &FONT_S, v2, none ? TE_G2 : C_WHITE);
                    w = none ? 0 : RATIO(d, *vp) * 204 / 1000;
                    cv_rect(32, y + 17, 204, 3, TE_G1);
                    if (!none) {
                        cv_rect(32, y + 17, w < 1 ? 1 : w, 3, live ? TE_COL[i] : TE_G3);
                        cv_rect(32 + (int32_t)smk_fpos[i] * 202 / 127, y + 14, 2, 9, C_WHITE);   /* (the fader) */
                    }
                }
            }
            {
                char h[24] = "< >  K2  FADER BANK";
                h[6] = knob_digit(EN_SELECT);          /* (SELECT: K2, or K6, HOME menu > SCREEN > KNOB LAYOUT) */
                if (SMK_MESH_BUILD)
                    str_cpy(h, "< >  FADER BANK", sizeof h);
                cv_text((240 - text_w(&FONT_S, h)) / 2, 100, &FONT_S, h, TE_G3);
            }
        }
        cv_blit(0, half * 120u);
    }
#if SMK_UAC_IN_PROBE && SMK_HARM_BUILD
    if (b == 6u && !SMK_MESH_BUILD)
        fb_meters(1);                                  /* (over the rows just drawn) */
#endif
#if SMK_MESH_BUILD && SMK_UAC_IN_PROBE
    if (b == 5u)
        fb_trims(1);
#endif
}
