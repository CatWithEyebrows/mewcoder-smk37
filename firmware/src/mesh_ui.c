/* SPDX-License-Identifier: GPL-3.0-only */
/* Mewcoder Mesh: the shell (mesh-ui-spec.md, signed off 2026-12-02). HOME's four lanes, the MS pages (PARA), the CHORD
 * and FX pages, MS PERFORM (PARA held). Kept and called as they are: the VOCODER / HARMONY pages (ui_vpage.c,
 * ui_hpage.c), the punch-ins (FX held), the steps (SEQ), the ARP / SCALE / GLOBAL pages, the menu.
 * ui_input.c / ui_draw.c / ui_input.c ui_leds hand over here under SMK_MESH_BUILD (mesh_*). Every value through the
 * Mesh ID table (mesh_id.h). */
#if !SMK_MESH_BUILD
#error "mesh_ui.c: the Mesh build only"
#endif
#include "mesh_id.h"

enum { LN_VOC, LN_HARM, LN_MS, LN_PERF };
static struct {
    uint8_t scr;                 /* the Mesh screen up (MZ_NONE: a kept page, or none) */
    uint8_t lane;                /* HOME: the selected lane (LN_*) */
    uint8_t msp, line;           /* the MS page (0 .. 6), CARRIER 0 / LINE 1 */
    uint8_t perf;                /* PARA held (or locked): MS PERFORM over the page */
    uint8_t para_dn, para_used, para_lock;
    uint32_t para_t0;
    uint8_t hot, hot_t;          /* the knob turned last (0 .. 7), frames it stays lit */
    uint8_t msg_t, shown;
    uint8_t prev;                /* the Mesh screen a kept page was opened from */
    uint8_t pdn;                 /* HOME's bottom pad held (1 + its index), its punch / BEAT REPEAT acting */
    uint8_t pused, poct;         /* .. BEAT REPEAT: 2 off at the press, 3 on; OCT used while it was held (a hold) */
    uint32_t pt0;
    uint8_t sv_row, sv_prj, sv_pat, sv_pos;         /* the SAVE page: the row last turned (0 project, 1 patch, 2 name),
                                                     * the slots, the name's cursor */
    uint8_t arm;                                    /* an overwrite / a load armed: OCT+ again (1 + what) */
    uint32_t arm_ms;
    uint8_t br_sel, br_scr, br_on;                  /* the browser: the entry, the screen under it, open */
    uint8_t bt_dn;
    uint32_t bt_t0;
    int16_t br_keep[MID_MS_N];                      /* the open patch as it was (OCT- puts it back) */
    char br_kname[10];
    uint8_t fam;                 /* .. and that page's family */
    uint32_t sig;
    char msg[24];
} mz __attribute__((section(".pool")));   /* (the pool: not cleared at boot, mesh_init clears it) */
static void mz_br_turn(int32_t s);
static void mz_save_knob(uint32_t k, int32_t s);
static uint8_t mz_perf_ms[8] = {MID_LPCUT, MID_LPPEAK, MID_HPCUT, MID_HPPEAK, MID_LPEG, MID_LPMG, MID_DETUNE, MID_PORTA};

static const char *const LANE_N[4] = {"VOC", "HARM", "MS", "PERFORM"};
static const uint8_t LANE_Q[4][4] = {                   /* the lane's quick controls (K5-K8, §4.1) */
    {MID_VBYP, MID_VBRG, MID_VADD, MID_VFX},
    {MID_HMIX, MID_HFB, MID_HVIN, MID_HFX},
    {MID_HPCUT, MID_LPEG, MID_LINE + MID_EXTLVL, MID_FXSEND},
    {MID_PFADE, MID_PXFADE, MID_MLEN, MID_UNDO}};
static const char *const MSP_N[MID_PAGES_N] = {"VOICE", "OSC", "FILTERS", "ENVELOPES", "MG / PLAY", "GATE / OUT",
                                               "PATH / ESP"};
static const char *const MSP_G[MID_PAGES_N][2] = {{"VOICE", "LEVELS"}, {"VCO 1", "VCO 2"}, {"HPF", "LPF"},
                                                  {"EG 1", "EG 2"}, {"MG  S/H", "PLAY"}, {"GATE", "OUT"},
                                                  {"PATH", "ESP"}};

static void mz_say(const char *a, const char *b)
{
    str_cpy(mz.msg, a, sizeof mz.msg);
    if (b && str_len(mz.msg) + 1u < sizeof mz.msg) {
        str_cpy(mz.msg + str_len(mz.msg), " ", 2);
        str_cpy(mz.msg + str_len(mz.msg), b, sizeof mz.msg - str_len(mz.msg));
    }
    mz.msg_t = 60;
}
static int mz_both(void) { return mesh_v[MID_VOCON] && mesh_v[MID_HARMON]; }
/* the lanes in signal order: position 0, 1 the units (ORDER), 2 MS, 3 PERFORM */
static uint32_t mz_at(uint32_t pos) { return pos < 2u ? (mesh_v[MID_ORDER] ? 1u - pos : pos) : pos; }
static int mz_unit_on(uint32_t ln) { return ln == LN_VOC ? mesh_v[MID_VOCON] != 0 : ln == LN_HARM ? mesh_v[MID_HARMON] != 0 : 1; }

/* the units on / off (pads 5, 6): today one at a time (the vocoder is set aside while HARMONY runs: both together is
 * build 2), so both on plays HARMONY and says so */
static void mz_units_apply(void)
{
    int want_h = mesh_v[MID_HARMON] != 0, want_v = mesh_v[MID_VOCON] != 0;
    if (want_h != (hm_on || hm_want))
        hm_set(want_h ? 1u : 0u);                       /* (as the menu's HARMONY row, without its FADER BANK) */
    if (!want_h)
        voc_mode = (uint8_t)(want_v ? VM_SAW : VM_OFF);
    if (want_h && want_v)
        mz_say("CHAIN:", "BUILD 2");
}
static void mz_units_sync(void)                         /* (changed elsewhere: the menu, a load) */
{
    if (!mz_both()) {
        mesh_v[MID_HARMON] = (int16_t)(hm_on || hm_want);
        if (!mesh_v[MID_HARMON])
            mesh_v[MID_VOCON] = (int16_t)(voc_mode % VM_N == VM_SAW);
    }
}

/* the lane's track (the keys, REC): VOC and MS the carrier's (track 3), HARM track 1; PERFORM the last unit lane's */
static void mz_lane_track(uint32_t ln)
{
    if (ln == LN_PERF)
        return;
    track_select(ln == LN_HARM ? 0u : VOC_TRK);
}

static uint8_t mesh_perf_up(void) { return mz.perf; }
static uint32_t mesh_patch_base(void) { return mz.line ? MID_LINE : 0u; }
static int mesh_shown(void)
{
    return (mz.scr != MZ_NONE || mz.perf) && !ui.menu && !rec_wait && !ft_on   /* (the REC screen, armed: its own) */ && ui.layer == LY_PLAY && ly_lock == LY_PLAY && !fb_shown() && !pick_shown();
}
static void mesh_go(uint32_t scr)
{
    mz.scr = (uint8_t)scr;
    vis_on = 0;
    ui.home = 0;
    ui.page = (uint8_t)page_first(FAM_TRK);
    ui.force = 1;
    mz.shown = 0;
}
static void mesh_leave(void)
{
    if (mz.scr != MZ_NONE)
        mz.prev = mz.scr;
    mz.scr = MZ_NONE;
    mz.fam = (uint8_t)FAM_COUNT;
}
static int mesh_back(uint32_t fam)
{
    if (mz.scr != MZ_NONE || ui.home || cur_page()->fam != fam)
        return 0;
    mesh_go(mz.prev ? mz.prev : MZ_HOME);
    return 1;
}
static void mesh_fix(void)
{
    if (mz.scr == MZ_NONE && !ui.menu && ui.layer == LY_PLAY && ly_lock == LY_PLAY && !vis_on && !ui.home &&
        cur_page()->scope == SC_TRK)
        mz.scr = MZ_HOME, mz.shown = 0;
}
/* a lane's pages (a second tap, or PATCH on HOME) */
static void mz_open_lane(uint32_t ln)
{
    mz_lane_track(ln);
    switch (ln) {
    case LN_VOC:
    case LN_HARM:
        if (!mz_unit_on(ln)) {
            mz_say(LANE_N[ln], "IS OFF");
            return;
        }
        mz.scr = MZ_NONE;
        ui.home = 0;
        ui.page = (uint8_t)page_first(FAM_TRK);
        vis_on = 1;
        vis_pg = (uint8_t)(ln == LN_HARM);
        ui.force = 1;
        return;
    case LN_MS:
        mesh_go(MZ_MS);
        return;
    default:                                            /* PERFORM: the punch page, locked open (< > its pages) */
        mz.scr = MZ_NONE;
        ly_lock = LY_FX;
        ui.layer = LY_FX;
        ui.force = 1;
        return;
    }
}

/* the knob IDs of the screen up: K1-K8 (0xFF none) */
static uint32_t mz_knob_id(uint32_t k)
{
    if (mz.perf)
        return mz_perf_ms[k & 7u] + (mz.line ? MID_LINE : 0u);
    if (k < 4u && mz.scr != MZ_MS)
        return mesh_perf[k];
    switch (mz.scr) {
    case MZ_HOME: return LANE_Q[mz.lane & 3u][k - 4u];
    case MZ_MS: return (mz.line ? MID_LINE : 0u) + (mz.msp % MID_PAGES_N) * 8u + k;
    case MZ_CHORD: return k < 7u ? MID_CHORD + (k - 4u) : 0xFFu;
    case MZ_FX: return MID_RSIZE + (k - 4u);
    case MZ_SAVE:
    case MZ_BROWSE: return 0xFFu;
    default: return 0xFFu;
    }
}
/* K1-K4 on the kept pages (ARP, SCALE, GLOBAL ...): PERFORM (§2); their K5-K8 stay the page's */
static void mesh_perf_knobs(void)
{
    uint32_t k;
    smk_master_hold = 1;                                /* (MASTER: GLOBE held, fader bank A) */
    for (k = 0; k < 4u; k++) {
        int32_t s = vp_knob(k);
        if (s) {
            mesh_turn(mesh_perf[k], EN_K1 + k, s);
            mz.hot = (uint8_t)k, mz.hot_t = 40;
            {
                char v[16];
                mesh_text(mesh_perf[k], v, sizeof v);
                ui_say(mesh_id(mesh_perf[k])->d.label, v);
            }
        }
    }
}
static void mesh_knobs(void)
{
    uint32_t k;
    smk_master_hold = 1;
    if (!mz.perf && (mz.scr == MZ_SAVE || mz.scr == MZ_BROWSE)) {
        for (k = 0; k < 8u; k++) {
            int32_t s = vp_knob(k);
            if (!s)
                continue;
            if (mz.scr == MZ_BROWSE && k == 3u)
                mz_br_turn(s);
            else if (mz.scr == MZ_SAVE && k >= 4u)
                mz_save_knob(k, s);
            else if (mz.scr == MZ_SAVE)
                mesh_turn(mesh_perf[k], EN_K1 + k, s);        /* (K1-K4: PERFORM, as every page) */
            mz.hot = (uint8_t)k, mz.hot_t = 40;
        }
        enc_hold |= (1u << NE) - 1u;
        return;
    }
    for (k = 0; k < 8u; k++) {
        int32_t s = vp_knob(k);
        uint32_t id = mz_knob_id(k);
        if (!s || id == 0xFFu)
            continue;
        if (id == MID_UNDO) {
            ui_message(undo_swap(s < 0 ? 0 : 1) ? (s < 0 ? "UNDO" : "REDO") : "NOTHING TO UNDO");
            continue;
        }
        mesh_turn(id, EN_K1 + (k & 3u), s);
        if (id == MID_VOCON || id == MID_HARMON)
            mz_units_apply();
        if (mz.perf)
            mz.para_used = 1;
        mz.hot = (uint8_t)k, mz.hot_t = 40;
    }
    enc_hold |= (1u << NE) - 1u;
}

/* HOME's bottom row (§4.1): LOOP STUTTER REVERSE STOP HALF GATE BEAT REPEAT FREEZE. The punch-ins while held (as the
 * punch page's pads: punch.req); LOOP at its length (held + OCT- / OCT+ steps it); BEAT REPEAT on the units' tracks:
 * tapped latches, held springs back (held + OCT- / OCT+: its GRID); FREEZE the punch-in's (the vocoder's held vowel
 * comes with its build) */
static const uint8_t MZ_LOOPFX[4] = {PX_LOOP32, PX_LOOP16, PX_LOOP8, PX_LOOP4};
static const uint8_t MZ_BOTFX[8] = {0, PX_STUT, PX_REV, PX_STOP, PX_HALF, PX_GATE, 0, PX_FREEZE};
#define MZ_BR (1u << 0 | 1u << VOC_TRK)            /* (BEAT REPEAT: track 1, the harmoniser's; track 3, the carrier's) */
static int32_t mz_botfx(uint32_t b) { return b == 0u ? MZ_LOOPFX[mesh_v[MID_LOOPLEN] & 3] : b == 6u ? -1 : MZ_BOTFX[b & 7u]; }
static void mz_br(int on)
{
    uint32_t k;
    for (k = 0; k < NTRK; k++)
        if ((MZ_BR >> k) & 1u)
            br_toggle(k, on);
}
static void mz_bottom_down(uint32_t b)
{
    int32_t fx = mz_botfx(b);
    mz.pdn = (uint8_t)(b + 1u), mz.pused = 0, mz.poct = 0, mz.pt0 = fm1_ms;
    if (fx >= 0) {
        punch.req = (int8_t)fx;
        punch.keybit = 0;
    } else if (!(br_on & MZ_BR)) {
        mz_br(1);                                       /* (on at once; a tap leaves it latched) */
        mz.pused = 2;                                   /* (2: it was off: a hold lets it go) */
    } else {
        mz.pused = 3;                                   /* (3: it was on: a tap turns it off) */
    }
}
static void mz_bottom_up(void)
{
    uint32_t b = mz.pdn - 1u;
    int32_t fx = mz_botfx(b);
    if (fx >= 0) {
        if (punch.req == (int8_t)fx && !punch.keybit)
            punch.req = -1;
    } else {
        int held = fm1_ms - mz.pt0 >= 400u || mz.poct;
        if ((mz.pused == 2u && held) || (mz.pused == 3u && !held))
            mz_br(0);
    }
    mz.pdn = 0;
}
static void mz_bottom_oct(int32_t d)               /* a bottom pad held + OCT- / OCT+ */
{
    uint32_t b = mz.pdn - 1u, k;
    char v[16];
    if (b == 0u) {
        mesh_set(MID_LOOPLEN, mesh_v[MID_LOOPLEN] + d);
        punch.req = (int8_t)mz_botfx(0);
        mesh_text(MID_LOOPLEN, v, sizeof v);
        mz_say(v, 0);
    } else if (b == 6u) {
        mesh_set(MID_BRGRID, mesh_v[MID_BRGRID] + d);
        for (k = 0; k < NTRK; k++)
            if ((MZ_BR >> k) & 1u)
                br_s[k][BR_GRID] = (uint8_t)mesh_v[MID_BRGRID];
        mesh_text(MID_BRGRID, v, sizeof v);
        mz_say("GRID", v);
    }
    mz.poct = 1;                                    /* (OCT used: a hold, whatever it began as) */
}
/* HOME's pads (reading order: 0..7 the top row, 8..15 the bottom) */
static void mz_pad(uint32_t p)
{
    if (p < 4u) {                                       /* the lanes: a tap selects, a second opens */
        uint32_t ln = mz_at(p);
        if (ln == mz.lane)
            mz_open_lane(ln);
        else {
            mz.lane = (uint8_t)ln;
            mz_lane_track(ln);
        }
        return;
    }
    switch (p) {
    case 4u:
        mesh_v[MID_VOCON] = (int16_t)!mesh_v[MID_VOCON];
        mz_units_apply();
        return;
    case 5u:
        mesh_v[MID_HARMON] = (int16_t)!mesh_v[MID_HARMON];
        mz_units_apply();
        return;
    case 6u:
        if (!mz_both()) {
            mz_say("CHAIN / PARALLEL:", "BOTH ON");
            return;
        }
        mesh_v[MID_CHAIN] = (int16_t)!mesh_v[MID_CHAIN];
        mz_say(mesh_v[MID_CHAIN] ? "PARALLEL" : "CHAIN", "(BUILD 2)");
        return;
    case 7u:
        mesh_v[MID_ORDER] = (int16_t)!mesh_v[MID_ORDER];
        mz_say(mesh_v[MID_ORDER] ? "HARM > VOC" : "VOC > HARM", mz_both() ? "(BUILD 2)" : 0);
        return;
    default:
        mz_bottom_down(p - 8u);
        return;
    }
}

/* ------------------------------------------------------------------ SAVE (BT) and the browser (KNOB BANK) --- */
/* SAVE (§8): K5 the project slot (1 .. 4, NEW), K6 the user patch slot (1 .. 8) for the open patch, K7 / K8 its name
 * (the cursor, the letter); OCT+ does the row last turned (a used slot: OCT+ again within 3 s) */
static const char MZ_CHARS[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-+/";
static void mz_save_knob(uint32_t k, int32_t s)
{
    int32_t d = s > 0 ? 1 : -1;
    char *nm = mz_pname[mz.line ? 1 : 0];
    mz.arm = 0;
    if (k == 4u)
        mz.sv_row = 0, mz.sv_prj = (uint8_t)clamp((int32_t)mz.sv_prj + d, 0, (int32_t)MESH_NPRJ);
    else if (k == 5u)
        mz.sv_row = 1, mz.sv_pat = (uint8_t)clamp((int32_t)mz.sv_pat + d, 0, (int32_t)MESH_NPAT - 1);
    else if (k == 6u)
        mz.sv_row = 2, mz.sv_pos = (uint8_t)clamp((int32_t)mz.sv_pos + d, 0, 8);
    else if (k == 7u) {
        uint32_t n = sizeof MZ_CHARS - 1u, c = 0, i;
        mz.sv_row = 2;
        for (i = 0; i < str_len(nm); i++)
            ;
        while (i <= mz.sv_pos && i < 9u)
            nm[i++] = ' ', nm[i] = 0;                       /* (the name long enough to reach the cursor) */
        for (c = 0; c < n && MZ_CHARS[c] != nm[mz.sv_pos]; c++)
            ;
        nm[mz.sv_pos] = MZ_CHARS[(c + n + (uint32_t)d) % n];
        for (i = str_len(nm); i > 0u && nm[i - 1u] == ' '; i--)
            nm[i - 1u] = 0;                                 /* (no trailing spaces) */
    }
}
static void mz_save_oct(int ok)
{
    if (!ok) {
        mesh_go(MZ_HOME);                                   /* (OCT-: the page closes) */
        return;
    }
    if (mz.sv_row == 0u && mz.sv_prj >= MESH_NPRJ) {
        if (mz.arm != 3u) {
            mz.arm = 3, mz.arm_ms = fm1_ms;
            mz_say("NEW PROJECT?", "OCT+");
            return;
        }
        mz.arm = 0;
        mesh_proj_new();
    } else if (mz.sv_row == 0u) {
        if (mesh_proj_used(mz.sv_prj) && mz.arm != 1u) {
            mz.arm = 1, mz.arm_ms = fm1_ms;
            mz_say("OVERWRITE?", "OCT+");
            return;
        }
        mz.arm = 0;
        mesh_proj_save(mz.sv_prj);
    } else if (mz.sv_row == 1u) {
        if (mesh_pat_used(MESH_NTPL_N + mz.sv_pat) && mz.arm != 2u) {
            mz.arm = 2, mz.arm_ms = fm1_ms;
            mz_say("OVERWRITE?", "OCT+");
            return;
        }
        mz.arm = 0;
        mesh_pat_save(mz.sv_pat, mz.line ? MID_LINE : 0u);
    }
}
/* the browser (§8): K4 turns the list (the templates, the user patches, the projects); a patch plays at once on the
 * open patch (CARRIER / LINE) from a kept copy; OCT+ or a pad keeps it, OCT- puts the patch back; a project loads on OCT+
 * (again, to confirm). The list: patches 0 .. MESH_NTPL_N + MESH_NPAT - 1, then the projects */
#define MZ_BR_N (MESH_NTPL_N + MESH_NPAT + MESH_NPRJ)
static uint32_t mz_base(void) { return mz.line ? MID_LINE : 0u; }
static void mz_br_restore(void)
{
    uint32_t i;
    for (i = 0; i < MID_MS_N; i++)
        mesh_set(mz_base() + i, mz.br_keep[i]);
    str_cpy(mz_pname[mz.line ? 1 : 0], mz.br_kname, 10);
}
static void mz_br_open(void)
{
    uint32_t i;
    for (i = 0; i < MID_MS_N; i++)
        mz.br_keep[i] = (int16_t)mesh_get(mz_base() + i);
    str_cpy(mz.br_kname, mz_pname[mz.line ? 1 : 0], 10);
    mz.br_scr = mz.scr != MZ_NONE && mz.scr != MZ_BROWSE ? mz.scr : MZ_HOME;
    mz.br_on = 1, mz.arm = 0;
    mesh_go(MZ_BROWSE);
}
static void mz_br_close(int keep)
{
    if (!keep)
        mz_br_restore();
    mz.br_on = 0, mz.arm = 0;
    mesh_go(mz.br_scr ? mz.br_scr : MZ_HOME);
    if (keep)
        mz_say("KEPT", mz_pname[mz.line ? 1 : 0]);
}
static void mz_br_turn(int32_t s)
{
    int32_t n = (int32_t)MZ_BR_N, i = ((int32_t)mz.br_sel + (s > 0 ? 1 : -1) + n) % n;
    mz.br_sel = (uint8_t)i, mz.arm = 0;
    if ((uint32_t)i < MESH_NTPL_N + MESH_NPAT && mesh_pat_used((uint32_t)i))
        mesh_pat_load((uint32_t)i, mz_base());             /* (it plays now: the kept copy waits) */
    else
        mz_br_restore();
}
static void mz_br_oct(int ok)
{
    uint32_t i = mz.br_sel;
    if (!ok) {
        mz_br_close(0);
        return;
    }
    if (i < MESH_NTPL_N + MESH_NPAT) {
        if (mesh_pat_used(i))
            mz_br_close(1);
        return;
    }
    i -= MESH_NTPL_N + MESH_NPAT;
    if (!mesh_proj_used(i)) {
        mz_say("EMPTY", 0);
        return;
    }
    if (mz.arm != 4u) {
        mz.arm = 4, mz.arm_ms = fm1_ms;
        mz_say("LOAD PROJECT?", "OCT+");
        return;
    }
    mz_br_restore();                                        /* (the open patch as it was: the project brings its own) */
    mz.br_on = 0, mz.arm = 0;
    mesh_proj_load(i);
    mesh_go(MZ_HOME);
}

/* the buttons the shell owns (ui_input.c, under SMK_MESH_BUILD, before the kept code sees them) */
static void mesh_buttons(uint32_t *pressed, uint32_t *home)
{
    uint32_t pb = 1u << panel.btn[B_EDIT], down = (fm1_in.buttons & pb) != 0u;
    uint32_t lr = 1u << SMK_BTN_LEFT | 1u << SMK_BTN_RIGHT;
    mz_units_sync();
    smk_master_hold = ui.layer != LY_MIX;              /* K1: PERFORM on the pages; GLOBE held (the mix layer): MASTER
                                                        * (mesh-ui-spec.md §2; main.c reads it, shows MASTER n%) */
    /* PARA: tapped the MS pages (on them: CARRIER <-> LINE); held MS PERFORM; held + PATCH locks it */
    if ((*pressed & pb) && !ui.menu) {
        mz.para_dn = 1, mz.para_used = 0, mz.para_t0 = fm1_ms;
        *pressed &= ~pb;
    }
    if (mz.para_dn && down && !mz.perf && fm1_ms - mz.para_t0 >= 350u) {
        mz.perf = 1, mz.shown = 0;
        ui.force = 1;
    }
    if (mz.para_dn && down && *home == BT_TAP) {
        mz.para_lock = 1, mz.para_used = 1, *home = BT_NONE;
        mz_say("PERFORM", "LOCKED");
    }
    if (mz.para_dn && !down) {
        mz.para_dn = 0;
        if (fm1_ms - mz.para_t0 < 350u && !mz.para_used && !mz.para_lock) {
            if (mz.scr == MZ_MS)
                mz.line = (uint8_t)!mz.line;
            else
                mesh_go(MZ_MS);
            mz.shown = 0;
        }
        if (!mz.para_lock && mz.perf) {
            mz.perf = 0, mz.shown = 0;
            ui.force = 1;
        }
    }
    if (mz.para_lock && (*pressed & ~(1u << panel.btn[B_PLAY] | 1u << panel.btn[B_REC] | pb))) {
        mz.para_lock = 0, mz.perf = 0, mz.shown = 0;     /* (any other button lets it go, as the layers) */
        ui.force = 1;
    }
    /* HOME's bottom pad held: let go, or OCT- / OCT+ steps its length / grid */
    if (mz.pdn) {
        uint32_t ob = 1u << panel.btn[B_OCTDN], ub = 1u << panel.btn[B_OCTUP];
        if (*pressed & (ob | ub)) {
            mz_bottom_oct((*pressed & ub) ? 1 : -1);
            *pressed &= ~(ob | ub);
        }
        if (!((smk_pick_down >> (8u + mz.pdn - 1u)) & 1u) || !mesh_pads_taken())
            mz_bottom_up();
    }
    /* PATCH tapped: HOME; on HOME, the selected lane's pages (held: the menu, kept) */
    if (*home == BT_TAP && !ui.menu) {
        *home = BT_NONE;
        if (mz.perf && !mz.para_dn)
            mz.perf = 0, mz.para_lock = 0;
        if (ly_lock != LY_PLAY)
            layer_unlock();
        if (mz.scr == MZ_HOME)
            mz_open_lane(mz.lane);
        else
            mesh_go(MZ_HOME);
    }
    /* CHORD (B_ENV) tapped: its page; again closes (§5c) */
    if ((*pressed >> panel.btn[B_ENV]) & 1u) {
        *pressed &= ~(1u << panel.btn[B_ENV]);
        mesh_go(mz.scr == MZ_CHORD ? MZ_HOME : MZ_CHORD);
    }
    /* BT: tapped the SAVE page (again: closed); held on, the project saved (§3) */
    {
        uint32_t bb = 1u << panel.btn[B_SAVE], bd = (fm1_in.buttons & bb) != 0u;
        if (*pressed & bb) {
            *pressed &= ~bb;
            mz.bt_dn = 1, mz.bt_t0 = fm1_ms;
        }
        if (mz.bt_dn == 1u && bd && fm1_ms - mz.bt_t0 >= 700u) {
            mz.bt_dn = 2;
            mesh_store_save_now();
        }
        if (mz.bt_dn && !bd) {
            if (mz.bt_dn == 1u && !ui.menu) {
                if (mz.br_on)
                    mz_br_close(0);
                mesh_go(mz.scr == MZ_SAVE ? MZ_HOME : MZ_SAVE);
            }
            mz.bt_dn = 0;
        }
    }
    /* KNOB BANK: the browser, latched; again closes it (the patch as it was) */
    if (*pressed & 1u << SMK_BTN_KNOB_BANK) {
        *pressed &= ~(1u << SMK_BTN_KNOB_BANK);
        if (mz.br_on)
            mz_br_close(0);
        else if (!ui.menu)
            mz_br_open();
    }
    /* OCT- / OCT+ on the SAVE page and in the browser: theirs */
    if (mesh_shown() && (mz.scr == MZ_SAVE || mz.scr == MZ_BROWSE)) {
        uint32_t ob = 1u << panel.btn[B_OCTDN], ub = 1u << panel.btn[B_OCTUP];
        if (*pressed & (ob | ub)) {
            if (mz.scr == MZ_SAVE)
                mz_save_oct((*pressed & ub) != 0u);
            else
                mz_br_oct((*pressed & ub) != 0u);
            *pressed &= ~(ob | ub);
        }
    }
    if (mz.arm && fm1_ms - mz.arm_ms > 3000u)
        mz.arm = 0;
    if (mesh_shown() && (*pressed & lr)) {              /* < >: the MS pages; on HOME the lanes */
        int32_t d = (*pressed >> SMK_BTN_RIGHT) & 1u ? 1 : -1;
        *pressed &= ~lr;
        if (mz.scr == MZ_MS) {
            uint32_t n = mz.line ? MID_PAGES_N : MID_PAGES_N - 1u;
            mz.msp = (uint8_t)((mz.msp + n + (uint32_t)d) % n);
        } else if (mz.scr == MZ_HOME) {
            uint32_t pos = mz_at(mz.lane);              /* (mz_at is its own inverse) */
            mz.lane = (uint8_t)mz_at((pos + 4u + (uint32_t)d) % 4u);
            mz_lane_track(mz.lane);
        }
        mz.shown = 0;
    }
    if (mz.scr == MZ_MS && !mz.line && mz.msp >= MID_PAGES_N - 1u)
        mz.msp = 0;                                     /* (PATH / ESP: the LINE's) */
}
/* the pads while a Mesh screen is up (hits from ui_input.c's picker read) */
static void mesh_pads(uint32_t h)
{
    uint32_t p;
    if (h && mesh_shown() && mz.scr == MZ_BROWSE && !mz.perf) {
        mz_br_oct(1);                                       /* (a pad confirms, as OCT+) */
        return;
    }
    if (!mesh_shown() || mz.scr != MZ_HOME || mz.perf)
        return;
    for (p = 0; p < 16u; p++)
        if ((h >> p) & 1u)
            mz_pad(p);
}
static int mesh_pads_taken(void) { return mesh_shown() && (mz.scr == MZ_HOME || mz.scr == MZ_BROWSE) && !mz.perf; }

/* ------------------------------------------------------------------ lights --- */
static const uint8_t LANE_RGB[4][3] = {{255, 150, 30}, {30, 204, 112}, {40, 124, 255}, {255, 60, 140}};
static void mesh_leds(void)
{
    uint32_t p;
    for (p = 0; p < 4u; p++) {
        uint32_t ln = mz_at(p), sh = ln == mz.lane ? 0u : mz_unit_on(ln) ? 2u : 5u;
        padled_set(p, (uint8_t)(LANE_RGB[ln][0] >> sh), (uint8_t)(LANE_RGB[ln][1] >> sh), (uint8_t)(LANE_RGB[ln][2] >> sh));
    }
    padled_set(4, mesh_v[MID_VOCON] ? 255 : 30, mesh_v[MID_VOCON] ? 150 : 18, mesh_v[MID_VOCON] ? 30 : 4);
    padled_set(5, mesh_v[MID_HARMON] ? 30 : 4, mesh_v[MID_HARMON] ? 204 : 26, mesh_v[MID_HARMON] ? 112 : 14);
    padled_set(6, mz_both() ? 200 : 10, mz_both() ? 200 : 10, mz_both() ? 200 : 10);
    {
        const uint8_t *c = LANE_RGB[mz_at(0)];
        padled_set(7, c[0] >> 1, c[1] >> 1, c[2] >> 1);
    }
    {   /* the bottom row: the loops orange, tape cyan, rhythm green, BEAT REPEAT yellow, FREEZE violet; held / on full */
        static const uint8_t BC[8][3] = {{255, 110, 0}, {0, 190, 255}, {0, 190, 255}, {0, 190, 255}, {0, 190, 255},
                                         {40, 220, 60}, {255, 220, 40}, {190, 60, 255}};
        for (p = 8; p < 16u; p++) {
            uint32_t b = p - 8u, on = mz.pdn == b + 1u || (b == 6u && (br_on & MZ_BR)), sh = on ? 0u : 3u;
            padled_set(p, (uint8_t)(BC[b][0] >> sh), (uint8_t)(BC[b][1] >> sh), (uint8_t)(BC[b][2] >> sh));
        }
    }
}

/* ------------------------------------------------------------------ screen --- */
static uint16_t mz_kcol(uint32_t k) { return TE_COL[k & 3u]; }
static void mz_ctext(int32_t x, int32_t w, int32_t y, const felucca_font_t *f, const char *t, uint16_t c)
{
    cv_text(x + (w - text_w(f, t)) / 2, y, f, t, c);
}
/* the eight knobs' strip (§1.7): two rows of four in the K colours, the turned one lit */
static void mz_strip(int32_t y)
{
    uint32_t k;
    for (k = 0; k < 8u; k++) {
        uint32_t id = mz_knob_id(k);
        const mesh_id_t *m = id == 0xFFu ? 0 : mesh_id(id);
        int32_t x = (int32_t)(k & 3u) * 60, yy = y + (int32_t)(k >> 2) * 40;
        int hot = mz.hot_t && mz.hot == k, live = m && mesh_live(id);
        uint16_t c = mz_kcol(k);
        char v[16];
        cv_rect(x + 1, yy, 58, 38, hot ? c : TE_G1);
        cv_rect(x + 1, yy, 58, 3, c);
        if (!m) {
            mz_ctext(x, 60, yy + 12, &FONT_S, "--", TE_G3);
            continue;
        }
        if (id == MID_UNDO)
            str_cpy(v, "< >", sizeof v);
        else
            mesh_text(id, v, sizeof v);
        mz_ctext(x, 60, yy + 4, &FONT_S, m->d.label, hot ? C_BLACK : live ? TE_G4 : TE_G2);
        mz_ctext(x, 60, yy + 20, &FONT_S, v, hot ? C_BLACK : live ? C_WHITE : TE_G3);
    }
}
static void mz_head(const char *t, const char *r)
{
    const char *m = mz.msg_t ? mz.msg : ui.msg_t ? ui.msg : t;
    cv_text(4, 4, &FONT_S, m, mz.msg_t || ui.msg_t ? C_WHITE : TE_G4);
    if (r && !mz.msg_t && !ui.msg_t)
        cv_text(236 - text_w(&FONT_S, r), 4, &FONT_S, r, TE_G3);
}
static void mz_home_paint(void)
{
    uint32_t pos;
    char hd[24];
    str_cpy(hd, mz_both() ? (mesh_v[MID_CHAIN] ? "PARALLEL" : "CHAIN") : mesh_v[MID_HARMON] ? "HARM" :
                mesh_v[MID_VOCON] ? "VOC" : "MS", sizeof hd);
    str_cpy(hd + str_len(hd), song.playing ? "  PLAY" : "  STOP", sizeof hd - str_len(hd));
    {
        char b[8];
        fmt_int(b, song.g[G_BPM]);
        mz_head(hd, b);
    }
    for (pos = 0; pos < 4u; pos++) {
        uint32_t ln = mz_at(pos), sel = ln == mz.lane, on = mz_unit_on(ln);
        int32_t y = 24 + (int32_t)pos * 32 + (pos == 3u ? 14 : 0), h = pos == 2u ? 42 : 28;
        uint16_t c = RGB(LANE_RGB[ln][0], LANE_RGB[ln][1], LANE_RGB[ln][2]);
        cv_rect(0, y, 240, h, sel ? TE_G2 : TE_G1);
        cv_rect(0, y, 4, h, on ? c : TE_G2);
        cv_text(10, y + 6, &FONT_S, LANE_N[ln], on ? (sel ? C_WHITE : TE_G4) : TE_G2);
        if (ln == LN_VOC || ln == LN_HARM) {
            const char *st = !on ? "OFF" : ln == LN_VOC ? (voc_mode % VM_N == VM_SAW ? "VOCODING" : "WAITING") :
                             (hm_on ? "RUNNING" : "WAITING");
            cv_text(96, y + 6, &FONT_S, st, on ? TE_G4 : TE_G2);
            if (pos == 0u && mz_both() && !mesh_v[MID_CHAIN])
                mz_ctext(200, 40, y + 18, &FONT_S, "v", C_WHITE);   /* (the chain's flow) */
        } else if (ln == LN_MS) {
            uint32_t lv;
            mtr_update();
            lv = mtr_lv[mesh_v[MID_LINE + MID_INPUT] == 0 ? 0u : 1u];
            cv_text(96, y + 6, &FONT_S, "CARRIER | LINE", TE_G4);
            cv_rect(10, y + 30, 220, 6, TE_G1);
            cv_rect(10, y + 30, (int32_t)(lv * 220u / MTR_W), 6, RGB(40, 124, 255));
        } else {
            cv_text(96, y + 6, &FONT_S, punch.hold ? "PUNCH" : "PUNCH  MOTION", TE_G4);
        }
    }
    mz_strip(160);
}
static void mz_ms_paint(void)
{
    char hd[24];
    uint32_t pg = mz.msp % MID_PAGES_N;
    str_cpy(hd, mz.line ? "LINE  " : "CARRIER  ", sizeof hd);
    str_cpy(hd + str_len(hd), MSP_N[pg], sizeof hd - str_len(hd));
    mz_head(hd, mesh_get((mz.line ? MID_LINE : 0u) + MID_TYPE) ? "MS-10" : "MS-20");
    cv_text(4, 40, &FONT_L, MSP_G[pg][0], TE_COL[0]);
    cv_text(124, 40, &FONT_L, MSP_G[pg][1], TE_COL[2]);
    cv_text(4, 96, &FONT_S, "GREY: THE MS VOICE, BUILD 4", TE_G3);
    mz_strip(160);
}
static void mz_perf_paint(void)
{
    mz_head(mz.line ? "MS PERFORM  LINE" : "MS PERFORM  CARRIER", mz.para_lock ? "LOCKED" : "");
    cv_text(4, 40, &FONT_L, "PERFORM", TE_COL[1]);
    cv_text(4, 96, &FONT_S, "PADS: THE BAY (BUILD 4)", TE_G3);
    mz_strip(160);
}
static void mz_page_paint(const char *t)
{
    mz_head(t, 0);
    cv_text(4, 40, &FONT_L, t, TE_COL[3]);
    mz_strip(160);
}
static void mz_row(int32_t y, uint16_t c, const char *l, const char *v, int on)
{
    cv_rect(0, y, 240, 30, on ? TE_G2 : TE_G1);
    cv_rect(0, y, 4, 30, c);
    cv_text(10, y + 7, &FONT_S, l, on ? C_WHITE : TE_G4);
    cv_text(236 - text_w(&FONT_S, v), y + 7, &FONT_S, v, on ? C_WHITE : TE_G4);
}
static void mz_save_paint(void)
{
    char v[24], nm[12];
    mz_head("SAVE", mz.line ? "LINE" : "CARRIER");
    if (mz.sv_prj >= MESH_NPRJ)
        str_cpy(v, "NEW", sizeof v);
    else {
        str_cpy(v, "PROJECT 1", sizeof v);
        v[8] = (char)('1' + mz.sv_prj);
        if (mesh_proj_used(mz.sv_prj))
            str_cpy(v + str_len(v), " (USED)", sizeof v - str_len(v));
    }
    mz_row(28, TE_COL[0], "K5 PROJECT", v, mz.sv_row == 0u);
    mesh_pat_name(MESH_NTPL_N + mz.sv_pat, nm);
    str_cpy(v, "USER 1  ", sizeof v);
    v[5] = (char)('1' + mz.sv_pat);
    str_cpy(v + str_len(v), mesh_pat_used(MESH_NTPL_N + mz.sv_pat) ? nm : "-", sizeof v - str_len(v));
    mz_row(62, TE_COL[1], "K6 PATCH", v, mz.sv_row == 1u);
    str_cpy(nm, mz_pname[mz.line ? 1 : 0], sizeof nm);
    mz_row(96, TE_COL[2], "K7 K8 NAME", nm[0] ? nm : "-", mz.sv_row == 2u);
    if (mz.sv_row == 2u) {
        int32_t x = 236 - text_w(&FONT_S, nm[0] ? nm : "-"), i;
        for (i = 0; i < (int32_t)mz.sv_pos && nm[i]; i++) {
            char c1[2] = {nm[i], 0};
            x += text_w(&FONT_S, c1);
        }
        cv_rect(x, 122, 8, 2, C_WHITE);
    }
    cv_text(4, 134, &FONT_S, "OCT+ SAVE   OCT- CLOSE", TE_G3);
    mz_strip(160);
}
static void mz_br_paint(void)
{
    uint32_t r;
    mz_head("BROWSER", mz.line ? "TO LINE" : "TO CARRIER");
    for (r = 0; r < 5u; r++) {
        int32_t i = (int32_t)mz.br_sel - 2 + (int32_t)r, n = (int32_t)MZ_BR_N;
        uint32_t e = (uint32_t)((i % n + n) % n);
        char b[16];
        uint16_t c;
        if (e < MESH_NTPL_N + MESH_NPAT) {
            mesh_pat_name(e, b);
            c = e < MESH_NTPL_N ? TE_COL[2] : TE_COL[1];
        } else {
            str_cpy(b, "PROJECT 1", sizeof b);
            b[8] = (char)('1' + e - MESH_NTPL_N - MESH_NPAT);
            if (!mesh_proj_used(e - MESH_NTPL_N - MESH_NPAT))
                str_cpy(b + str_len(b), " -", sizeof b - str_len(b));
            c = TE_COL[3];
        }
        mz_row(24 + (int32_t)r * 32, c, b, e < MESH_NTPL_N ? "TEMPLATE" : e < MESH_NTPL_N + MESH_NPAT ? "PATCH" : "PROJECT",
               r == 2u);
    }
    cv_text(4, 190, &FONT_S, "K4 TURNS   OCT+ / PAD KEEP", TE_G3);
    cv_text(4, 210, &FONT_S, "OCT- BACK  KNOB BANK CLOSE", TE_G3);
}
static uint32_t mz_sig(void)
{
    uint32_t k, s = mz.scr * 7u + mz.lane * 131u + mz.msp * 1009u + mz.line * 7919u + mz.perf * 104729u +
                    mz.para_lock * 15485863u + (uint32_t)mz.msg_t * 2654435u + (uint32_t)ui.msg_t * 3u +
                    (uint32_t)(mz.hot_t ? mz.hot + 1u : 0u) * 32452843u + song.playing * 49979687u +
                    (uint32_t)song.g[G_BPM] * 86028121u + hm_on * 15486719u + voc_mode * 32452867u + punch.hold * 7u +
                    mz.sv_row * 11u + mz.sv_prj * 13u + mz.sv_pat * 17u + mz.sv_pos * 19u + mz.br_sel * 23u +
                    mz.arm * 29u + str_hash(0, mz_pname[0]) + str_hash(0, mz_pname[1]) * 3u;
    for (k = 0; k < 8u; k++) {
        uint32_t id = mz_knob_id(k);
        s = s * 31u + (uint32_t)(id == 0xFFu ? 0 : mesh_get(id)) + id;
    }
    for (k = MID_VOCON; k <= MID_ORDER; k++)
        s = s * 31u + (uint32_t)mesh_v[k];
    if (mz.scr == MZ_HOME) {
        mtr_update();
        s += (uint32_t)(mtr_lv[0] >> 2) * 1000373u + (uint32_t)(mtr_lv[1] >> 2) * 1000379u;
    }
    return s;
}
static uint8_t mz_was_shown;
static void mesh_draw(void)
{
    uint32_t pass, sig;
    if (mz.msg_t)
        mz.msg_t--;
    if (mz.hot_t)
        mz.hot_t--;
    sig = mz_sig();
    if (!mz.shown || ui.force) {
        lcd_fill(0, 0, 240, 240, C_BLACK);
        mz.shown = 1;
        mz.sig = sig + 1u;
    }
    mz_was_shown = 1;
    if (sig == mz.sig)
        return;
    mz.sig = sig;
    for (pass = 0; pass < 2u; pass++) {
        cv_begin(240, 120, C_BLACK);
        cv_oy = -(int32_t)(pass * 120u);
        if (mz.perf)
            mz_perf_paint();
        else if (mz.scr == MZ_HOME)
            mz_home_paint();
        else if (mz.scr == MZ_MS)
            mz_ms_paint();
        else if (mz.scr == MZ_SAVE)
            mz_save_paint();
        else if (mz.scr == MZ_BROWSE)
            mz_br_paint();
        else if (mz.scr == MZ_CHORD)
            mz_page_paint("CHORD");
        else
            mz_page_paint("FX");
        cv_oy = 0;
        cv_blit(0, pass * 120u);
    }
}
/* the screen went to a kept page: a full redraw there */
static int mesh_left(void)
{
    if (!mz_was_shown)
        return 0;
    mz_was_shown = 0;
    mz.shown = 0;
    return 1;
}
static void mesh_init(void)
{
    memset(&mz, 0, sizeof mz);
    memset(mesh_v, 0, sizeof mesh_v);
    mesh_defaults();
    mz.scr = MZ_HOME;
    mz.prev = MZ_HOME;
    mz.lane = LN_VOC;
    mz_units_sync();
}
