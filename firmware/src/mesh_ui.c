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
    uint8_t fxp;                 /* the FX page (0 .. 3: STAGE, STAGE 2, REVERB, SENDS; mesh-ui-spec.md §11.3) */
    uint8_t arpp, arp_dn;        /* the ARP page (0 .. 11, §12.3); ARP held (1: down, 2: the hold acted) */
    uint32_t arp_t0;
    uint8_t perf;                /* PARA held (or locked): MS PERFORM over the page */
    uint8_t para_dn, para_used, para_lock;
    uint32_t para_t0;
    uint8_t hot, hot_t;          /* the knob turned last (0 .. 7), frames it stays lit */
    uint8_t msg_t, shown;
    uint8_t prev;                /* the Mesh screen a kept page was opened from */
    uint8_t pdn;                 /* HOME's bottom pad held (1 + its index), its punch / BEAT REPEAT acting */
    uint8_t pused, poct;         /* .. BEAT REPEAT: 2 off at the press, 3 on; OCT used while it was held (a hold) */
    uint32_t pt0;
    uint8_t mdn;                 /* HOME's pad 9-12 held (1 + its lane position): its lane's MUTE, toggled at the press */
    uint32_t mt0, legend_t;      /* .. pressed at; HOME's pad legend shown until (fm1_ms; the strip's place) */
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
static uint32_t mesh_isqrt(uint32_t x);          /* (ms_voice.c) */
static uint8_t mz_perf_ms[8] = {MID_LPCUT, MID_LPPEAK, MID_HPCUT, MID_HPPEAK, MID_LPEG, MID_LPMG, MID_DETUNE, MID_PORTA};

static const char *const LANE_N[4] = {"VOC", "HARM", "MS", "PERFORM"};
static const uint8_t LANE_Q[4][4] = {                   /* the lane's quick controls (K5-K8, §4.1) */
    {MID_VBYP, MID_VBRG, MID_VADD, MID_VFX},
    {MID_HMIX, MID_HFB, MID_HVIN, MID_HREV},          /* (K8: HARM > REV, §11.3: no stage send) */
    {MID_HPCUT, MID_LPEG, MID_LINE + MID_EXTLVL, MID_FXSEND},
    {MID_PFADE, MID_PXFADE, MID_MLEN, MID_UNDO}};
/* the FX pages' K5-K8 (§11.3): the STAGE (mesh_stage.h), the reverb, the sends (VOC / MS: track 3's; the LINE's: T2's) */
/* (item 9: SENDS 2, the dry MS voice's own; item 8: SLOTS and three pages a slot, mesh_slots.h; item 11: OUTPUTS) */
#define MZ_FXP_N 13u
#define MZ_FXP_SL 5u                                   /* SLOTS; then SLOT A, A 2, A 3, SLOT B, B 2, B 3 */
#define MZ_FXP_OUT 12u                                 /* OUTPUTS: HEADPHONES, STEM PUNCH, the pairs and their rings */
static const char *const MZ_FXP_T[MZ_FXP_N] = {"STAGE", "STAGE 2", "REVERB", "SENDS", "SENDS 2", "SLOTS", "SLOT A",
                                               "SLOT A 2", "SLOT A 3", "SLOT B", "SLOT B 2", "SLOT B 3", "OUTPUTS"};
#define MZ_SLK(k) {MSL_ID(k, MSL_PREPOST), (k) ? MID_SLOTB : MID_SLOTA, MSL_ID(k, MSL_FOLLOW), MSL_ID(k, MSL_FTIME)}, \
    {MSL_ID(k, MSL_HPCUT), MSL_ID(k, MSL_HPPEAK), MSL_ID(k, MSL_LPCUT), MSL_ID(k, MSL_LPPEAK)}, \
    {MSL_ID(k, MSL_LRATE), MSL_ID(k, MSL_LSHAPE), MSL_ID(k, MSL_LAMT), MSL_ID(k, MSL_ASSIGN)}
static const uint8_t MZ_FXK[MZ_FXP_N][4] = {
    {MID_SMODE, MID_STIME, MID_DFDBK, MID_DMIX},
    {MID_SLOW, MID_SHIGH, MID_SLIM, MID_SRATE},
    {MID_RSIZE, MID_RDAMP, MID_RRET, MID_HREV},
    {MID_SVOC, MID_LINE + MID_FXSEND, MID_SMS, MID_LINE + MID_REVSEND},
    {MID_FXSEND, MID_REVSEND, MID_FXRET, MID_MSHARM},   /* (K8 MS > HARM, §11: HARM > REV is REVERB's K8 too) */
    {MSL_ID(0, MSL_ASSIGN), MSL_ID(1, MSL_ASSIGN), MID_SWFOL, MID_GSWEEP},
    MZ_SLK(0), MZ_SLK(1),
    {MID_MAIN, MID_SPUNCH, 0xFFu, 0xFFu}};
#define MZ_SLL {"PRE/PST", "SWEEP", "FOLLOW", "F TIME"}, {"HP CUT", "HP PEAK", "LP CUT", "LP PEAK"}, \
    {"LFO RT", "LFO SHP", "LFO AMT", "ASSIGN"}
#define MZ_SLS {"P/P", "SWEEP", "FOLW", "FTIME"}, {"HPC", "HPPK", "LPC", "LPPK"}, {"RATE", "SHAPE", "AMT", "ASGN"}
static const char *const MZ_FXL[2][MZ_FXP_N][4] = {   /* the labels: the knobs' (7), the strip's (5) */
    {{"MODE", "TIME", "FEEDBK", "RETURN"}, {"LOW EQ", "HIGH EQ", "FB LIMIT", "RATE"}, {"SIZE", "DAMP", "RETURN", "HRM>REV"},
     {"VOC>STG", "LIN>STG", "VOC>REV", "LIN>REV"}, {"MS>STG", "MS>REV", "STG RET", "MS>HARM"},
     {"A PLACE", "B PLACE", "SWP FOL", "SWEEP"}, MZ_SLL, MZ_SLL, {"PHONES", "PUNCH", "", ""}},
    {{"MODE", "TIME", "FDBK", "RET"}, {"LOW", "HIGH", "LIMIT", "RATE"}, {"SIZE", "DAMP", "RET", "H>REV"},
     {"V>STG", "L>STG", "V>REV", "L>REV"}, {"M>STG", "M>REV", "RET", "M>HRM"}, {"A ON", "B ON", "SW FL", "SWEEP"},
     MZ_SLS, MZ_SLS, {"PHNS", "PNCH", "", ""}}};
/* the MS engine for the pads' LEDs (mesh-ui-spec.md 5.3a, 12.3a): 0 the CARRIER, 1 the LINE. ms_voice.c
 * gathers a block into ms_led_acc (the voices, ms_line), ms_block publishes it to ms_led and starts the next */
typedef struct {
    uint32_t age, mgph;                 /* the newest voice's note; the MG's phase */
    int16_t e1, e2, hp, lp, mg;         /* the EGs Q15 (the loudest voice's), the cutoffs 0 .. 32767, the MG -32767 .. */
    int16_t ve[NVOICE];                 /* each voice's EG 2 (the ARP pages' top row) */
    uint8_t gate, on;                   /* a key held; something ran this block */
} ms_led_t;
static ms_led_t ms_led_acc[2], ms_led[2];
static void msl_cuts(uint32_t k, int32_t *hc, int32_t *lc);   /* (mesh_slots.h: the cutoffs last block, cut points) */
/* the ARP pages' K5-K8 (§12.3): the lane's MA_* (mesh_arp.h); ARP 2's K8 is FREE's ms while RATE is FREE */
#define MZ_ARP_N 12u
#define MZ_AP_GATE 8u                                  /* GATE, GATE 2: the pads draw the BAR's 16 steps */
static const char *const MZ_ARPT[MZ_ARP_N] = {"ARP", "ARP 2", "ARP 3", "VARY", "MOVES", "MOVES 2", "NOTES", "INPUT",
                                              "GATE", "GATE 2", "EUCLID", "VEL"};
static const uint8_t MZ_ARPK[MZ_ARP_N][4] = {
    {MA_SRC, MA_STYLE, MA_RATE, MA_GATE}, {MA_OCT, MA_OMODE, MA_REPS, MA_SWING}, {MA_TSTEPS, MA_DIST, MA_RETRIG, MA_OFFSET},
    {MA_MUTATE, MA_DEVIATE, MA_VAR, MA_SEED}, {MA_TGEN, MA_TA, MA_TB, MA_TC}, {MA_DGEN, MA_DA, MA_DB, MA_DC},
    {MA_NGEN, MA_NA, MA_NB, MA_DEPTH}, {MA_NFROM, MA_GSRC, MA_PQUANT, MA_NC}, {MA_CYCLE, MA_BAR, MA_MOVE, MA_MAMT},
    {MA_BVAR, MA_BHITS, MA_BROT, MA_GAND}, {MA_RSTEPS, MA_RHITS, MA_RROT, MA_ACCENT}, {MA_VEL, MA_DECAY, MA_HOLD, MA_ORDER}};
/* the page pads (mesh-ui-spec.md 5.3a, 12.3a): the bottom row jumps; the colours (Mocha: Pink Blue Green Yellow Peach
 * Teal Mauve Sky), the MS pages' and the ARP's groups alike */
static const uint8_t MZ_PGRGB[8][3] = {{245, 194, 231}, {137, 180, 250}, {166, 227, 161}, {249, 226, 175},
                                       {250, 179, 135}, {148, 226, 213}, {203, 166, 247}, {137, 220, 235}};
static const uint8_t MZ_MSLED_PG[8] = {5, 1, 1, 2, 2, 3, 3, 4};   /* the MS top row's LEDs: GATE VCO1 VCO2 HPF LPF EG1
                                                         * EG2 MG, the page each opens */
static const uint8_t MZ_ARPG[MZ_ARP_N] = {0, 0, 0, 1, 2, 2, 3, 4, 5, 5, 6, 7};   /* an ARP page's group .. */
static const uint8_t MZ_ARPG0[8] = {0, 3, 4, 6, 7, 8, 10, 11};                 /* .. a group's first page */
static int mz_arp_gate(void);
static int mesh_shown(void);
static int mz_ms_pads(void) { return mesh_shown() && mz.scr == MZ_MS && !mz.perf; }
static int mz_arp_pads(void) { return mesh_shown() && mz.scr == MZ_ARP && !mz.perf && !mz_arp_gate(); }
static uint32_t mz_ms_npg(void) { return mz.line ? MID_PAGES_N : MID_PAGES_N - 1u; }
static uint32_t mz_arp_ma(uint32_t k)
{
    uint32_t i = MZ_ARPK[mz.arpp % MZ_ARP_N][k & 3u];
    return i == MA_SWING && mal[mesh_arp_lane()].v[MA_RATE] == MA_FREE_R ? MA_FREE : i;
}
static int mz_arp_gate(void) { return mz.scr == MZ_ARP && !mz.perf && mz.arpp % MZ_ARP_N >= MZ_AP_GATE && mz.arpp % MZ_ARP_N <= MZ_AP_GATE + 1u; }
/* a generator's A / B / C as it reads now: EUCLID's HITS / STEPS / ROTATE, SEED's DENSITY / LENGTH / SEED */
static const char *mz_arp_label(uint32_t i, const char *own)
{
    static const char *const E[2][3] = {{"HITS", "STEPS", "ROTATE"}, {"DENSITY", "LENGTH", "SEED"}};
    const int16_t *v = mal[mesh_arp_lane()].v;
    uint32_t g, r;
    if (i >= MA_TA && i <= MA_TC)
        g = (uint32_t)v[MA_TGEN], r = i - MA_TA;
    else if (i >= MA_DA && i <= MA_DC)
        g = v[MA_DGEN] ? (uint32_t)v[MA_DGEN] + 1u : 0u, r = i - MA_DA;
    else if (i == MA_NA || i == MA_NB || i == MA_NC)
        g = v[MA_NGEN] ? (uint32_t)v[MA_NGEN] + 1u : 0u, r = i == MA_NA ? 0u : i == MA_NB ? 1u : 2u;
    else if (i == MA_RHITS || i == MA_RSTEPS || i == MA_RROT)
        g = v[MA_SRC] == MAS_SEED ? MG_SEED : MG_EUCLID, r = i == MA_RHITS ? 0u : i == MA_RSTEPS ? 1u : 2u;
    else
        return own;
    return g == MG_SEED ? E[1][r] : g == MG_EUCLID ? E[0][r] : own;
}
static const char *mz_klabel(uint32_t k, const char *own, uint32_t strip)   /* K5-K8's label on an FX / ARP page */
{
    if (!strip && k < 4u && mz.scr != MZ_MS && !mz.perf && mz.line && mesh_perf[k] < MID_MS_N) {   /* (PERFORM on the LINE:
                                                         * the message says so; the strip a LINE bar, mz_strip_k) */
        static char b[16];
        str_cpy(b, "LN ", sizeof b);
        str_cpy(b + 3, own, sizeof b - 3u);
        return b;
    }
    if (mz.scr == MZ_ARP && k >= 4u && !mz.perf)
        return mz_arp_label(mz_arp_ma(k), own);
    return mz.scr == MZ_FX && k >= 4u && !mz.perf ? MZ_FXL[strip & 1u][mz.fxp % MZ_FXP_N][k & 3u] : own;
}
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

/* the units on / off (pads 5, 6), each on its own: both on run together, CHAIN or PARALLEL (pad 7), in ORDER (pad 8;
 * fx.c mesh_chain) */
static void mz_units_apply(void)
{
    int want_h = mesh_v[MID_HARMON] != 0, want_v = mesh_v[MID_VOCON] != 0;
    if (want_h != (hm_on || hm_want))
        hm_set(want_h ? 1u : 0u);                       /* (as the menu's HARMONY row, without its FADER BANK) */
    voc_mode = (uint8_t)(want_v ? VM_SAW : VM_OFF);
}
static void mz_units_sync(void)                         /* (changed elsewhere: the console, a load) */
{
    mesh_v[MID_HARMON] = (int16_t)(hm_on || hm_want);
    mesh_v[MID_VOCON] = (int16_t)(voc_mode % VM_N == VM_SAW);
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

/* PERFORM's knob k: an MS parameter of its assignment acts on the open patch, CARRIER or LINE as PARA last flipped (the
 * owner, 2026-12-06: K1 CUTOFF on IN 1 routed to the LINE "did nothing": it was the CARRIER's), as MS PERFORM does */
static uint32_t mesh_perf_id(uint32_t k)
{
    uint32_t id = mesh_perf[k & 3u];
    return id < MID_MS_N ? id + mesh_patch_base() : id;
}
/* the knob IDs of the screen up: K1-K8 (0xFF none) */
static uint32_t mz_knob_id(uint32_t k)
{
    if (mz.perf)
        return mz_perf_ms[k & 7u] + (mz.line ? MID_LINE : 0u);
    if (k < 4u && mz.scr != MZ_MS)
        return mesh_perf_id(k);
    switch (mz.scr) {
    case MZ_HOME: return LANE_Q[mz.lane & 3u][k - 4u];
    case MZ_MS: return (mz.line ? MID_LINE : 0u) + (mz.msp % MID_PAGES_N) * 8u + k;
    case MZ_CHORD: return k < 7u ? MID_CHORD + (k - 4u) : 0xFFu;
    case MZ_FX: return MZ_FXK[mz.fxp % MZ_FXP_N][(k - 4u) & 3u];
    case MZ_ARP: return MID_ARP + mz_arp_ma(k);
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
            mesh_turn(mesh_perf_id(k), EN_K1 + k, s);
            mz.hot = (uint8_t)k, mz.hot_t = 40, mz.legend_t = fm1_ms;   /* (a knob: the strip back) */
            {
                char v[16];
                mesh_text(mesh_perf_id(k), v, sizeof v);
                ui_say(mesh_id(mesh_perf_id(k))->d.label, v);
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
                mesh_turn(mesh_perf_id(k), EN_K1 + k, s);        /* (K1-K4: PERFORM, as every page) */
            mz.hot = (uint8_t)k, mz.hot_t = 40, mz.legend_t = fm1_ms;   /* (a knob: the strip back) */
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
        mz.hot = (uint8_t)k, mz.hot_t = 40, mz.legend_t = fm1_ms;   /* (a knob: the strip back) */
    }
    enc_hold |= (1u << NE) - 1u;
}

/* HOME's bottom row (§4.1; the owner, 2026-12-06: LOOP, STUTTER, REVERSE, STOP left HOME for the punch page): pads 9-12
 * the lanes' meters and MUTEs (mz_mute_*), 13-16 HALF GATE BEAT REPEAT FREEZE under K5-K8, in their colours. The
 * punch-ins while held (as the punch page's pads: punch.req); BEAT REPEAT on the units' tracks: tapped latches, held
 * springs back (held + OCT- / OCT+: its GRID); FREEZE the punch-in's. b: the pad less 8 (4 .. 7) */
static const uint8_t MZ_BOTFX[8] = {0, 0, 0, 0, PX_HALF, PX_GATE, 0, PX_FREEZE};
#define MZ_BR (1u << 0 | 1u << VOC_TRK)            /* (BEAT REPEAT: track 1, the harmoniser's; track 3, the carrier's) */
static int32_t mz_botfx(uint32_t b) { return b == 6u ? -1 : MZ_BOTFX[b & 7u]; }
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
    if (b == 6u) {
        mesh_set(MID_BRGRID, mesh_v[MID_BRGRID] + d);
        for (k = 0; k < NTRK; k++)
            if ((MZ_BR >> k) & 1u)
                br_s[k][BR_GRID] = (uint8_t)mesh_v[MID_BRGRID];
        mesh_text(MID_BRGRID, v, sizeof v);
        mz_say("GRID", v);
    }
    mz.poct = 1;                                    /* (OCT used: a hold, whatever it began as) */
}
/* the lanes' MUTEs (HOME pads 9-12, under lanes 1-4; the owner, 2026-12-06): VOC the vocoded voice (track 3's MUTE: the
 * dry MS voice is MS's), HARM track 1's, MS the dry MS voice and the LINE (track 2); PERFORM has none (its meter: the
 * lanes it acts on). A tap toggles, held = momentary (released after 400 ms: back as it was). VOC and HARM: mesh_lmute
 * (smk_vocoder.h), the lane's output only, never the track's P_MUTE (that refused the carrier's notes) */
static int mz_muted(uint32_t ln)
{
    return ln == LN_VOC ? (mesh_lmute & 1u) != 0 : ln == LN_HARM ? (mesh_lmute & 2u) != 0 : ln == LN_MS ? msd.mute != 0 : 0;
}
static void mz_mute_set(uint32_t ln, int on)
{
    if (ln == LN_VOC)
        mesh_lmute = (uint8_t)(on ? mesh_lmute | 1u : mesh_lmute & ~1u);
    else if (ln == LN_HARM)
        mesh_lmute = (uint8_t)(on ? mesh_lmute | 2u : mesh_lmute & ~2u);
    else if (ln == LN_MS)
        msd.mute = on, trk[1].p[P_MUTE] = (int16_t)on;
}
static void mz_mute_down(uint32_t pos)
{
    uint32_t ln = mz_at(pos);
    if (ln == LN_PERF) {
        mz_say("PERFORM:", "NO MUTE");
        return;
    }
    mz_mute_set(ln, !mz_muted(ln));
    mz.mdn = (uint8_t)(pos + 1u), mz.mt0 = fm1_ms;
}
static void mz_mute_up(void)
{
    uint32_t ln = mz_at(mz.mdn - 1u);
    if (fm1_ms - mz.mt0 >= 400u)
        mz_mute_set(ln, !mz_muted(ln));             /* (held: momentary, back as it was) */
    mz.mdn = 0;
}
/* HOME's pads (reading order: 0..7 the top row, 8..15 the bottom) */
static void mz_pad(uint32_t p)
{
    mz.legend_t = fm1_ms + 2000u;                       /* (the legend in the strip's place while the pads are used) */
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
        mz_say(mesh_v[MID_CHAIN] ? "PARALLEL" : "CHAIN", mesh_v[MID_CHAIN] ? "BOTH HEARD" : mesh_v[MID_ORDER] ? "HARM > VOC" : "VOC > HARM");
        return;
    case 7u:
        mesh_v[MID_ORDER] = (int16_t)!mesh_v[MID_ORDER];
        mz_say(mesh_v[MID_ORDER] ? "HARM > VOC" : "VOC > HARM", mz_both() && mesh_v[MID_CHAIN] ? "(PARALLEL)" : 0);
        return;
    default:
        if (p < 12u)
            mz_mute_down(p - 8u);
        else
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
    if (mz.mdn && (!((smk_pick_down >> (8u + mz.mdn - 1u)) & 1u) || !mesh_pads_taken()))
        mz_mute_up();                                   /* (a lane's MUTE pad let go) */
    if (smk_pick_down & 0xFFFFu)
        mz.legend_t = fm1_ms + 2000u;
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
    /* ARP: tapped its pages (again: closed); held, the latch (HOLD) on / off (§3) */
    {
        uint32_t ab = 1u << panel.btn[B_ARP], ad = (fm1_in.buttons & ab) != 0u;
        if ((*pressed & ab) && !ui.menu) {
            *pressed &= ~ab;
            mz.arp_dn = 1, mz.arp_t0 = fm1_ms;
        }
        if (mz.arp_dn == 1u && fm1_ms - mz.arp_t0 >= 500u) {   /* (held 500 ms: HOLD, whether the pass sees it still down
                                                         * or only its release: a release seen first read as a tap, and a
                                                         * tap on the ARP page closed it to HOME: the owner, 2026-12-06) */
            ma_lane_t *L = &mal[mesh_arp_lane()];
            mz.arp_dn = 2;
            L->v[MA_HOLD] = (int16_t)!L->v[MA_HOLD];
            mz_say("ARP HOLD", L->v[MA_HOLD] ? "ON" : "OFF");
            if (!L->v[MA_HOLD]) {                       /* (let go: the latched chord too) */
                TSEL->nheld = 0, TSEL->arp_phys = 0;
            }
        }
        if (mz.arp_dn && !ad) {
            if (mz.arp_dn == 1u)
                mesh_go(mz.scr == MZ_ARP ? MZ_HOME : MZ_ARP);
            mz.arp_dn = 0;
        }
    }
    /* REC on the ARP pages with SOURCE PLAYED: the capture armed (the first key starts it; REC again: let go, §12.5) */
    if (mesh_shown() && mz.scr == MZ_ARP && !mz.perf && mal[mesh_arp_lane()].v[MA_SRC] == MAS_PLAYED &&
        (*pressed & 1u << panel.btn[B_REC])) {
        uint32_t l = mesh_arp_lane();
        *pressed &= ~(1u << panel.btn[B_REC]);
        mesh_ly_used |= 1u << panel.btn[B_REC];          /* (and no REC tap on release: recording is not armed) */
        mar[l].cap = mar[l].cap ? 0u : 1u;
        if (!mar[l].cap && mal[l].pn)
            ma_cap_end(l);                              /* (stopped early: what was played is kept, at its length) */
        mz_say("PLAYED", mar[l].cap ? "ARMED: PLAY" : "KEPT");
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
        } else if (mz.scr == MZ_FX) {
            mz.fxp = (uint8_t)((mz.fxp + MZ_FXP_N + (uint32_t)d) % MZ_FXP_N);
        } else if (mz.scr == MZ_ARP) {
            mz.arpp = (uint8_t)((mz.arpp + MZ_ARP_N + (uint32_t)d) % MZ_ARP_N);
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
    if (h && mz_ms_pads()) {                            /* the MS pages (5.3a): 9-15 the pages, 16 CARRIER / LINE, 1-8
                                                         * the LED's page */
        for (p = 0; p < 16u; p++)
            if ((h >> p) & 1u) {
                if (p == 15u) {
                    mz.line = (uint8_t)!mz.line;
                    if (mz.msp >= mz_ms_npg())
                        mz.msp = 0;
                } else {
                    uint32_t pg = p < 8u ? MZ_MSLED_PG[p] : p - 8u;
                    if (pg < mz_ms_npg())
                        mz.msp = (uint8_t)pg;
                }
                mz.shown = 0;
            }
        return;
    }
    if (h && mz_arp_pads()) {                           /* the ARP (12.3a): 9-16 the groups, again: the group's next */
        for (p = 8; p < 16u; p++)
            if ((h >> p) & 1u) {
                uint32_t g = p - 8u, cur = mz.arpp % MZ_ARP_N, last = g < 7u ? MZ_ARPG0[g + 1u] : MZ_ARP_N;
                mz.arpp = (uint8_t)(MZ_ARPG[cur] == g && cur + 1u < last ? cur + 1u : MZ_ARPG0[g]);
                mz.shown = 0;
            }
        return;
    }
    if (h && mesh_shown() && mz_arp_gate()) {           /* GATE / GATE 2: the BAR's 16 steps, a pad each (reading order) */
        ma_lane_t *L = &mal[mesh_arp_lane()];
        L->bar[(uint32_t)L->v[MA_BAR] & 7u].pat ^= (uint16_t)h;
        return;
    }
    if (!mesh_shown() || mz.scr != MZ_HOME || mz.perf)
        return;
    for (p = 0; p < 16u; p++)
        if ((h >> p) & 1u)
            mz_pad(p);
}
static int mesh_pads_taken(void) { return mesh_shown() && (mz.scr == MZ_HOME || mz.scr == MZ_BROWSE || mz_arp_gate()) && !mz.perf; }
/* the pads Mesh takes from the keys: HOME, the browser, the GATE steps, the MS pages all; the ARP's bottom row (its
 * top row plays, lit as the voices) */
static uint16_t mesh_pads_mask(void)
{
    return mesh_pads_taken() || mz_ms_pads() ? 0xFFFFu : mz_arp_pads() ? 0xFF00u : 0u;
}

/* ------------------------------------------------------------------ lights --- */
/* the units' colours (mesh-ui-spec.md 1a: UNIT = which engine, the lane / track identity in every Mewcoder build):
 * VOC magenta, HARM cyan, MS yellow, PERFORM Mocha Text */
static const uint8_t LANE_RGB[4][3] = {{230, 70, 200}, {70, 200, 230}, {250, 205, 40}, {205, 214, 244}};
#define MZ_LINE_RGB 170, 110, 240
#define MZ_LINE_C RGB(170, 110, 240)                           /* LINE violet (the line input, the LINE side) */
static uint16_t mz_mix(uint32_t r, uint32_t g, uint32_t b, uint32_t pct)   /* pct of the way from Mocha Base to it */
{
    return RGB(30 + ((int32_t)r - 30) * (int32_t)pct / 100, 30 + ((int32_t)g - 30) * (int32_t)pct / 100,
               46 + ((int32_t)b - 46) * (int32_t)pct / 100);
}
static uint16_t mz_lc(uint32_t ln, uint32_t pct) { return mz_mix(LANE_RGB[ln][0], LANE_RGB[ln][1], LANE_RGB[ln][2], pct); }
/* HOME's pads 9-12: the lanes' level meters (ROADMAP item 4; as the harmoniser's pad meters, ui_hpage.c hp_padmeter):
 * 8 steps of 6 dB on the track's scale (~48000 full), falling a step every 4 frames; orange from -6 dB, red from -1 held
 * ~1 s; a muted lane dim, its level still moving */
#define MZ_FS 48000
static uint8_t mzm_s[4], mzm_t[4], mzm_red[4];
static int32_t mz_tpk[2];                               /* tracks 1, 2's peaks, taken (mz_pk_take) */
static uint32_t mz_tpk_t;
static void mz_pk_take(void)                            /* the mix keeps a track's peak until it is read and cleared (as
                                                         * SLOOP's screens do, ui_draw.c): Mesh read it and never
                                                         * cleared it, the HARM meter froze at its loudest (2026-12-07) */
{
    if (fm1_ms - mz_tpk_t < 20u)
        return;
    mz_tpk_t = fm1_ms;
    mz_tpk[0] = trk[0].peak, trk[0].peak = 0;
    mz_tpk[1] = trk[1].peak, trk[1].peak = 0;
}
static int32_t mz_lane_pk(uint32_t ln)
{
    int32_t a, b, m;
    mz_pk_take();
    a = msd.vpk, b = mz_tpk[0], m = msd.pk > mz_tpk[1] ? msd.pk : mz_tpk[1];
    return ln == LN_VOC ? a : ln == LN_HARM ? b : ln == LN_MS ? m : (a > b ? (a > m ? a : m) : (b > m ? b : m));
}
static void mz_meters(void)
{
    uint32_t pos, k;
    for (pos = 0; pos < 4u; pos++) {
        int32_t pk = mz_lane_pk(mz_at(pos));
        uint32_t s = 0;
        for (k = 0; k < 8u; k++)
            if (pk >= (MZ_FS >> (7u - k)))
                s = k + 1u;
        if (s >= mzm_s[pos])
            mzm_s[pos] = (uint8_t)s, mzm_t[pos] = 0;
        else if (++mzm_t[pos] >= 4u)
            mzm_s[pos]--, mzm_t[pos] = 0;
        if (pk >= MZ_FS * 89 / 100)                     /* (-1 dB) */
            mzm_red[pos] = 30;
        else if (mzm_red[pos])
            mzm_red[pos]--;
    }
}
static void mz_rgb(uint8_t *o, const uint8_t *c, uint32_t pct)
{
    o[0] = (uint8_t)(c[0] * pct / 100u), o[1] = (uint8_t)(c[1] * pct / 100u), o[2] = (uint8_t)(c[2] * pct / 100u);
}
/* HOME pad p's light (the LEDs and the legend's tiles alike): 1-4 the lanes (selected full, on a glow, off dark), 5 / 6
 * the units on / off, 7 CHAIN / PARALLEL (both on), 8 ORDER (lane 1's colour), 9-12 the meters, 13-16 the knob colours
 * K5-K8 (Blue Green Yellow Peach), 25% at rest, 90% held / on (the owner, 2026-12-05) */
static const uint8_t MZ_KRGB[4][3] = {{137, 180, 250}, {166, 227, 161}, {249, 226, 175}, {250, 179, 135}};
static void mz_pad_rgb(uint32_t p, uint8_t *o)
{
    static const uint8_t ORANGE[3] = {255, 120, 0}, RED[3] = {255, 20, 20}, W[3] = {200, 200, 200};
    if (p < 4u) {
        uint32_t ln = mz_at(p);
        mz_rgb(o, LANE_RGB[ln], ln == mz.lane ? 100u : mz_unit_on(ln) ? 25u : 4u);
    } else if (p == 4u || p == 5u) {
        uint32_t on = p == 4u ? mesh_v[MID_VOCON] != 0 : mesh_v[MID_HARMON] != 0;
        mz_rgb(o, LANE_RGB[p == 4u ? LN_VOC : LN_HARM], on ? 100u : 12u);
    } else if (p == 6u) {
        mz_rgb(o, W, mz_both() ? 100u : 5u);
    } else if (p == 7u) {
        mz_rgb(o, LANE_RGB[mz_at(0)], 50u);
    } else if (p < 12u) {
        uint32_t pos = p - 8u, ln = mz_at(pos), s = mzm_s[pos], pct = 12u + s * 10u;
        if (mz_muted(ln))
            mz_rgb(o, LANE_RGB[ln], 4u + s);            /* (muted: dim, the level still moving) */
        else if (mzm_red[pos])
            mz_rgb(o, RED, 100u);
        else if (s >= 7u)
            mz_rgb(o, ORANGE, 100u);                    /* (-6 dB and over) */
        else
            mz_rgb(o, LANE_RGB[ln], pct);
    } else {
        uint32_t b = p - 8u, on = mz.pdn == b + 1u || (b == 6u && (br_on & MZ_BR));
        mz_rgb(o, MZ_KRGB[p & 3u], on ? 90u : 25u);
    }
}
/* the MS pages' top row (5.3a): LED p's level, 0 .. 100, from the open side's engine */
static uint32_t mz_msled(uint32_t p)
{
    const ms_led_t *L = &ms_led[mz.line ? 1 : 0];
    uint32_t base = mz.line ? MID_LINE : 0u, ms10 = (uint32_t)mesh_get(base + MID_TYPE) & 1u, snd = L->on && L->e2 > 64;
    switch (p) {
    case 0: return L->gate ? 100u : 0u;
    case 1: return snd ? (uint32_t)clamp(mesh_get(base + MID_V1LVL), 0, 127) * 100u / 127u : 0u;
    case 2: return snd && !ms10 ? (uint32_t)clamp(mesh_get(base + MID_V2LVL), 0, 127) * 100u / 127u : 0u;
    case 3: return L->on && !ms10 ? (uint32_t)L->hp * 100u / 32767u : 0u;
    case 4: return L->on ? (uint32_t)L->lp * 100u / 32767u : 0u;
    case 5: return ms10 ? 0u : (uint32_t)L->e1 * 100u / 32767u;
    case 6: return (uint32_t)L->e2 * 100u / 32767u;
    default: return (uint32_t)(L->mg + 32767) * 100u / 65534u;
    }
}
/* the MS / ARP pages' pads (5.3a, 12.3a): the bottom row the pages, the top row LEDs (MS) or the voices (ARP) */
static void mz_nav_rgb(uint32_t p, uint8_t *o)
{
    static const uint8_t LINEC[3] = {MZ_LINE_RGB};
    if (mz.scr == MZ_MS) {
        if (p < 8u)
            mz_rgb(o, MZ_PGRGB[MZ_MSLED_PG[p]], 8u + mz_msled(p) * 92u / 100u);
        else if (p == 15u)
            mz_rgb(o, mz.line ? LANE_RGB[LN_MS] : LINEC, 60u);   /* (the side it flips to) */
        else
            mz_rgb(o, MZ_PGRGB[p - 8u], p - 8u >= mz_ms_npg() ? 0u : p - 8u == mz.msp % MID_PAGES_N ? 90u : 25u);
        return;
    }
    if (p >= 8u) {
        mz_rgb(o, MZ_PGRGB[p - 8u], MZ_ARPG[mz.arpp % MZ_ARP_N] == p - 8u ? 90u : 25u);
        return;
    }
    {                                                   /* the keys, lit as the lane's voices */
        uint32_t l = mesh_arp_lane(), ln = l ? LN_HARM : LN_MS, pct;
#ifdef SMK_HARM
        if (l)
            pct = p < 3u && hm.note[p] ? 90u : 8u;
        else
#endif
            pct = 8u + (uint32_t)ms_led[0].ve[p & (NVOICE - 1u)] * 92u / 32767u;
        mz_rgb(o, LANE_RGB[ln], pct);
    }
}
static void mesh_leds(void)
{
    uint32_t p;
    if (mz_arp_gate()) {                                /* the BAR's steps: on in the lane's colour, the step playing white */
        uint32_t l = mesh_arp_lane(), ln = l ? LN_HARM : LN_MS, pat = mal[l].bar[(uint32_t)mal[l].v[MA_BAR] & 7u].pat;
        uint32_t spb = ma_spb(&mal[l]), cyc = (uint32_t)clamp(mal[l].v[MA_CYCLE], 1, 8);
        uint32_t cur = mar[l].started && mar[l].step && mal[l].v[MA_SRC] &&
                       mar[l].lb % cyc == ((uint32_t)mal[l].v[MA_BAR] & 7u) % cyc ? (mar[l].ls % spb) * 16u / spb : 99u;   /* (the
                                                         * step the arp played, as ma_eval places it, while the BAR edited
                                                         * is the one playing) */
        for (p = 0; p < 16u; p++) {
            uint32_t sh = (pat >> p) & 1u ? 0u : 4u;
            if (p == cur)
                padled_set(p, 255, 255, 255);
            else
                padled_set(p, (uint8_t)(LANE_RGB[ln][0] >> sh), (uint8_t)(LANE_RGB[ln][1] >> sh), (uint8_t)(LANE_RGB[ln][2] >> sh));
        }
        return;
    }
    if (mz_ms_pads() || mz_arp_pads()) {
        for (p = 0; p < 16u; p++) {
            uint8_t c[3];
            mz_nav_rgb(p, c);
            padled_set(p, c[0], c[1], c[2]);
        }
        return;
    }
    mz_meters();
    for (p = 0; p < 16u; p++) {
        uint8_t c[3];
        mz_pad_rgb(p, c);
        padled_set(p, c[0], c[1], c[2]);
    }
}

/* ------------------------------------------------------------------ screen --- */
/* (mesh-ui-spec.md 1a: every control a filled tile - its colour at 28% over Base at rest, full with Crust text when
 * touched; KNOB colours TE_COL / TE_DIM (Mocha), UNIT colours LANE_RGB; FONT_S Regular labels, FONT_M Medium values) */
static uint16_t mz_kcol(uint32_t k) { return TE_COL[k & 3u]; }
static uint16_t mz_kdim(uint32_t k) { return TE_DIM[k & 3u]; }
static void mz_ctext(int32_t x, int32_t w, int32_t y, const felucca_font_t *f, const char *t, uint16_t c)
{
    cv_text(x + (w - text_w(f, t)) / 2, y, f, t, c);
}
static void mz_fit(char *o, const char *l, const felucca_font_t *f, int32_t w)   /* l cut to w pixels */
{
    uint32_t n;
    str_cpy(o, l, 16);
    for (n = str_len(o); n && text_w(f, o) > w; n--)
        o[n - 1u] = 0;
}
static void mz_chip(int32_t x, int32_t y, uint32_t k, int on)   /* a knob's number: a filled tag in its colour */
{
    char n[2] = {(char)('1' + k), 0};
    cv_rect(x, y, 11, 18, on ? C_BLACK : mz_kcol(k));
    mz_ctext(x, 11, y + 1, &FONT_M, n, on ? mz_kcol(k) : C_BLACK);
}
/* the eight knobs' strip (§1.7, mesh-style-2.png): two rows as the hardware's two groups, K1-K4 over K5-K8, each a
 * tile in its knob's colour, its number a chip, its label; the knob turned fills whole, its value in it */
#define MZ_STRIP_Y 186
static void mz_short(char *o, const char *l, uint32_t mx)   /* a label in mx letters (5: the mockups' CUTOF, HPF, FDBK) */
{
    static const char *const SH[][2] = {{"LP CUT", "CUTOF"}, {"LP PEAK", "PEAK"}, {"LP MG", "MG"}, {"LP EG2", "EG 2"},
                                        {"HP CUT", "HPF"}, {"HP PEAK", "HPK"}, {"HP EG2", "HPEG"}, {"HP MG", "HPMG"},
                                        {"BRIDGING", "BRIDG"}, {"ADDITION", "ADD"}, {"FX SEND", "FX"},
                                        {"VOICE IN", "VOICE"}, {"FEEDBACK", "FDBK"}, {"EXT LVL", "EXT"},
                                        {"REV SEND", "REV"}, {"DLY TIME", "TIME"}, {"DLY MIX", "DMIX"},
                                        {"SUSTAIN", "SUS"}, {"VAR A-H", "VAR"}, {"BAR VAR", "B VAR"},
                                        {"BAR HITS", "B HIT"}, {"BAR ROT", "B ROT"}, {"V + PAT", "V+PAT"}, {"OCTAVES", "OCT"},
                                        {"REPEATS", "REPS"}, {"OFFSET", "OFFS"}, {"MUTATE %", "MUT"}, {"DEVIATE %", "DEV"},
                                        {"DEVIATE", "DEV"}, {"TRANSPOSE", "TRANS"}, {"DECAY %", "DECAY"}, {"SWING %", "SWING"}, {"REV SIZE", "SIZE"}, {"REV DAMP", "DAMP"}, {"RELEASE", "REL"}, {"ATTACK", "ATK"}};
    uint32_t i, k = 0;
    if (str_len(l) <= mx) {
        str_cpy(o, l, mx + 1u);
        return;
    }
    for (i = 0; i < sizeof SH / sizeof SH[0]; i++)
        if (str_eq(l, SH[i][0])) {
            str_cpy(o, SH[i][1], 6);
            return;
        }
    for (i = 0; l[i] && k < mx; i++)                  /* (else its letters, the spaces out) */
        if (l[i] != ' ')
            o[k++] = l[i];
    o[k] = 0;
}
/* one cell of the strip: label (0: none, "--"), the value when hot */
static void mz_cell(uint32_t k, const char *label, const char *val, int hot, int live)
{
    int32_t x = 2 + (int32_t)(k & 3u) * 60, yy = MZ_STRIP_Y + (int32_t)(k >> 2) * 26;
    char lb[16];
    hot = hot && label;
    cv_rect(x, yy, 58, 24, hot ? mz_kcol(k) : label ? mz_kdim(k) : TE_G1);
    mz_chip(x + 2, yy + 3, k, hot);
    if (!label) {
        cv_text(x + 17, yy + 4, &FONT_S, "--", TE_G2);
    } else if (hot) {
        mz_fit(lb, val, &FONT_M, 40);
        cv_text(x + 55 - text_w(&FONT_M, lb), yy + 4, &FONT_M, lb, C_BLACK);
    } else {
        str_cpy(lb, label, sizeof lb);                  /* (the whole label where it fits, else its short form) */
        if (text_w(&FONT_S, lb) > 41)
            mz_short(lb, label, 5u);
        mz_fit(lb, lb, &FONT_S, 41);
        cv_text(x + 15, yy + 4, &FONT_S, lb, live ? C_WHITE : TE_G3);
    }
}
static void mz_strip_k(uint32_t k)                      /* a knob of the Mesh's own (mz_knob_id) */
{
    uint32_t id = mz_knob_id(k);
    const mesh_id_t *m = id == 0xFFu ? 0 : mesh_id(id);
    char v[16];
    v[0] = 0;
    if (m && mz.hot_t && mz.hot == k) {
        if (id == MID_UNDO)
            str_cpy(v, "< >", sizeof v);
        else
            mesh_text(id, v, sizeof v);
    }
    mz_cell(k, m ? mz_klabel(k, m->d.label, 1) : 0, v, mz.hot_t && mz.hot == k, m && mesh_live(id));
    if (m && mesh_line(id) && mz.scr != MZ_MS)          /* (a knob on the LINE's patch off its pages: a bar in its colour) */
        cv_rect(2 + (int32_t)(k & 3u) * 60, MZ_STRIP_Y + (int32_t)(k >> 2) * 26 + 21, 58, 3, MZ_LINE_C);
}
static void mz_strip(int32_t y)
{
    uint32_t k;
    (void)y;
    for (k = 0; k < 8u; k++)
        mz_strip_k(k);
}
/* HOME's pad legend (ROADMAP item 3): the sixteen pads as they sit (two rows of eight), each tile lit as its pad
 * (mz_pad_rgb), named; in the knob strip's place while the pads are used (2 s after the last), a knob brings the
 * strip back */
static int mz_legend_on(void) { return (int32_t)(mz.legend_t - fm1_ms) > 0; }
static void mz_legend(void)
{
    static const char *const LS[4] = {"VOC", "HRM", "MS", "PRF"}, *const BOT[4] = {"HLF", "GTE", "BRP", "FRZ"};   /* (three
                                                         * letters: FONT_S's widest that fit a 28 px tile) */
    uint32_t p;
    for (p = 0; p < 16u; p++) {
        int32_t x = (int32_t)(p & 7u) * 30, y = MZ_STRIP_Y + (int32_t)(p >> 3) * 27;
        uint8_t c[3];
        char lb[8];
        const char *t;
        uint32_t r, g, b;
        mz_pad_rgb(p, c);
        r = c[0] < 17u ? 17u : c[0], g = c[1] < 17u ? 17u : c[1], b = c[2] < 27u ? 27u : c[2];   /* (over Crust) */
        if (p < 4u)
            t = LS[mz_at(p)];
        else if (p == 4u || p == 5u)                    /* (the unit on / off, in its colour) */
            t = mesh_v[p == 4u ? MID_VOCON : MID_HARMON] ? "ON" : "OFF";
        else if (p == 6u)
            t = !mz_both() ? "C/P" : mesh_v[MID_CHAIN] ? "PAR" : "CHN";
        else if (p == 7u)
            t = "ORD";
        else if (p < 12u)
            t = mz_muted(mz_at(p - 8u)) ? "MUT" : LS[mz_at(p - 8u)];
        else
            t = BOT[p - 12u];
        cv_rect(x + 1, y, 28, 25, RGB(r, g, b));
        mz_fit(lb, t, &FONT_S, 28);
        mz_ctext(x + 1, 28, y + 4, &FONT_S, lb, r * 3u + g * 6u + b > 1300u ? C_BLACK : C_WHITE);
    }
}
/* the header: the page's title as a filled tag in its unit's colour (grey: no one unit's), the context right; a
 * message takes the line */
static int32_t mz_hd_rsv;                              /* the header: px kept left of the context (the ARP's
                                                         * squares), the HOLD badge clear of it */
static void mz_headc(const char *t, const char *r, uint16_t c)
{
    if (mz.msg_t || ui.msg_t) {
        cv_text(4, 1, &FONT_M, mz.msg_t ? mz.msg : ui.msg, C_WHITE);
        return;
    }
    if (t && t[0]) {
        int32_t w = text_w(&FONT_M, t);
        cv_rect(0, 0, w + 10, 20, c);
        cv_text(5, 1, &FONT_M, t, C_BLACK);
    }
    if (r)
        cv_text(236 - text_w(&FONT_S, r), 1, &FONT_S, r, TE_G3);
    mesh_hold_badge(t && t[0] ? text_w(&FONT_M, t) + 10 : 0, (r ? 236 - text_w(&FONT_S, r) : 240) - mz_hd_rsv);
}
/* the page squares (5.3a, 12.3a): n in the pad colours, square `on` bright and outlined, the rest dim; `dark`: none */
static void mz_pgsq(int32_t x, int32_t y, int32_t sz, int32_t step, uint32_t n, uint32_t on, uint32_t dark)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        int32_t xi = x + (int32_t)i * step;
        if (i == on)
            cv_rect(xi - 1, y - 1, sz + 2, sz + 2, C_WHITE);
        cv_rect(xi, y, sz, sz, (dark >> i) & 1u ? TE_G1 : mz_mix(MZ_PGRGB[i][0], MZ_PGRGB[i][1], MZ_PGRGB[i][2], i == on ? 100u : 40u));
    }
}
/* ARP HOLD for the selected lane (MS / HARM), always in sight: a tile in the lane's colour on, grey off; centred
 * between the title and the context, at the screen's middle when it fits there; left out where it cannot fit */
static void mesh_hold_badge(int32_t l, int32_t r)
{
    uint32_t al = mesh_arp_lane();
    int on = mal[al].v[MA_HOLD] != 0;
    int32_t w = text_w(&FONT_S, "HOLD") + 10, x = 120 - w / 2;
    if (x < l + 6)
        x = l + 6;
    if (x + w > r - 6)
        x = r - 6 - w;
    if (x < l + 6)
        return;
    cv_rect(x, 2, w, 16, on ? mz_lc(al ? LN_HARM : LN_MS, 100) : TE_G1);
    cv_text(x + 5, 1, &FONT_S, "HOLD", on ? C_BLACK : TE_G3);
}
static void mz_head(const char *t, const char *r) { mz_headc(t, r, TE_G4); }
/* a lane's meter (the mockup's bar: the lane's output, 32 .. 176) and its LEVEL (186 .. 236) */
static void mz_meter(int32_t y, int32_t pk, uint32_t lid, uint16_t c)
{
    int32_t w = pk > 0 ? (int32_t)(mesh_isqrt((uint32_t)pk) * 144u / 219u) : 0, lv = mesh_get(lid);   /* (a root scale: 144 at
                                                         * the track's full scale, ~48000 = 219^2) */
    const mesh_id_t *m = mesh_id(lid);
    w = w > 144 ? 144 : w;
    cv_rect(32, y, 144, 6, TE_G1);
    if (w)
        cv_rect(32, y, w, 6, c);
    cv_rect(186, y, 50, 6, TE_G1);
    if (m && m->d.max > m->d.min)
        cv_rect(186, y, (int32_t)((lv - m->d.min) * 50 / (m->d.max - m->d.min)), 6, TE_G4);
}
/* HOME (mesh-ui-spec.md §2, mesh-style-2.png): the tempo, the mode and its rate; four lanes guiding the mode -
 * 1-2 the units in signal order (ORDER swaps them, one greys when off; the arrow: lane 1 feeds lane 2), 3 MS (the carrier
 * and the line, the line's input level under it), 4 PERFORM; the selected lane a tile; the eight knobs' strip, K5-K8
 * the selected lane's */
/* the VOC lane's levels that are heard (ROADMAP next build item 3: a dry voice at 0 dB was invisible on HOME): BYPASS,
 * BRIDGING, ADDITION each while its selector (the VOCODER page) is on and its level not OFF, in the selector's colour,
 * from x up to xr: the names, else two letters, else one. The x after them; x itself if none is heard */
static int32_t mz_voc_levels(int32_t x, int32_t xr, int32_t y)
{
    static const char *const NM[3][3] = {{"BYP ", "BY ", "B "}, {"BRG ", "BR ", "G "}, {"ADD ", "AD ", "A "}};
    static const uint8_t MI[3] = {MI_VDRY, MI_VBR, MI_VHF}, VO[3] = {VO_BYP, VO_BRG, VO_ADD};
    char v[3][12];
    uint32_t k, f, on = 0;
    uint16_t c;
    if (vpg.byp != VB_OFF && voc_dry % VOC_MIX_N)
        on |= 1u;
    if (vpg.brsel != VS_OFF && voc_bridge % VOC_BR_N)
        on |= 2u;
    if (vpg.addsel != VS_OFF && voc_hf % VOC_MIX_N)
        on |= 4u;
    if (!on)
        return x;
    for (k = 0; k < 3u; k++)
        if ((on >> k) & 1u)
            vp_nodb(v[k], mi_value(MI[k], &c), sizeof v[k]);
    for (f = 0; f < 3u; f++) {                          /* (the widest form that fits) */
        int32_t w = 0;
        for (k = 0; k < 3u; k++)
            if ((on >> k) & 1u)
                w += text_w(&FONT_S, NM[k][f]) + text_w(&FONT_S, v[k]) + 6;
        if (x + w - 6 <= xr || f == 2u)
            break;
    }
    for (k = 0; k < 3u; k++)
        if ((on >> k) & 1u) {
            uint16_t oc = vp_optc(VO[k]);
            x = cv_text(x, y, &FONT_S, NM[k][f], oc);
            x = cv_text(x, y, &FONT_S, v[k], oc) + 6;
        }
    return x - 6;
}
static void mz_home_paint(void)
{
    static const int32_t YS[4] = {38, 72, 106, 152}, HS[4] = {32, 32, 44, 32};
    uint32_t pos;
    int both = mz_both();
    const char *md = both ? (mesh_v[MID_CHAIN] ? "PARALLEL" : "CHAIN") : mesh_v[MID_HARMON] ? "HARM" :
                     mesh_v[MID_VOCON] ? "VOC" : "MS";
    char b[16];
    if (mz.msg_t || ui.msg_t) {                         /* (a message: the header's line, as before) */
        mz_head("", 0);
    } else {
        int32_t x;
        fmt_int(b, song.g[G_BPM]);
        x = cv_text(4, 0, &FONT_L, b, C_WHITE);
        cv_text(x + 4, 16, &FONT_S, "BPM", TE_G3);
        if (song.playing) {                             /* (the transport: a triangle playing, a square stopped) */
            int32_t r;
            for (r = 0; r < 7; r++)
                cv_rect(92, 6 + r, 2 + 2 * r, 1, C_WHITE), cv_rect(92, 20 - r, 2 + 2 * r, 1, C_WHITE);
        } else {
            cv_rect(92, 7, 12, 12, TE_G3);
        }
        cv_text(150, 1, &FONT_M, md, both ? C_WHITE : mz_lc(mesh_v[MID_HARMON] ? LN_HARM : mesh_v[MID_VOCON] ? LN_VOC : LN_MS, 100));
        cv_text(150, 17, &FONT_S, "44.1 kHz", TE_G3);
    }
    for (pos = 0; pos < 4u; pos++) {
        uint32_t ln = mz_at(pos), sel = ln == mz.lane, on = mz_unit_on(ln);
        int32_t y = YS[pos], h = HS[pos], x;
        uint16_t c = mz_lc(ln, 100);
        char nb[2] = {(char)('1' + pos), 0};
        if (sel)                                        /* (the selected lane: its whole row a tile) */
            cv_rect(0, y - 2, 240, h + 2, on ? mz_lc(ln, 28) : TE_G1);
        cv_rect(2, y, 25, h - 2, !on ? TE_G2 : sel ? c : mz_lc(ln, 66));
        mz_ctext(2, 25, y + h / 2 - 9, &FONT_M, nb, on ? C_BLACK : TE_G3);
        x = cv_text(32, y, &FONT_M, LANE_N[ln], on ? c : TE_G3) + 8;
        if (ln == LN_VOC || ln == LN_HARM) {
            if (!on) {
                cv_text(x, y, &FONT_S, "OFF", TE_G3);
            } else {
                uint16_t vc;
                uint32_t ui_ = mesh_unit_in(ln == LN_VOC ? 0u : 1u);   /* (the inputs it hears, right: item 16; none,
                                                         * amber) */
                const char *is = ui_ == 3u ? "IN 1+2" : ui_ == 2u ? "IN 2" : ui_ ? "IN 1" : "NO IN";
                int32_t xi = 236 - text_w(&FONT_S, is), xe = x;
                int wait = ln == LN_VOC ? voc_mode % VM_N != VM_SAW : !hm_on;
                const char *st = wait ? "WAITING" : ln == LN_VOC ? (voc_fullhq ? "FULL  HQ" : "FULL") : mi_value(MI_HINT, &vc);
                if (ln == LN_VOC && !wait)
                    xe = mz_voc_levels(x, xi - 6, y);   /* (BYPASS, BRIDGING, ADDITION heard: in the mode's place) */
                if (xe == x)
                    xe = cv_text(x, y, &FONT_S, st, sel ? C_WHITE : TE_G3);
                if (both && !mesh_v[MID_CHAIN] && ((ln == LN_VOC) == (mesh_v[MID_ORDER] == 0)) &&
                    xe + 8 + text_w(&FONT_S, "> 2") <= xi - 6)
                    cv_text(xe + 8, y, &FONT_S, "> 2", TE_G3);   /* (the head: into lane 2) */
                cv_text(xi, y, &FONT_S, is, ui_ ? (sel ? C_WHITE : TE_G3) : C_AMB);
                mz_meter(y + 21, mz_lane_pk(ln), ln == LN_VOC ? MID_LVOC : MID_LHARM,
                         mz_muted(ln) ? TE_G3 : c);     /* (muted: the meter grey, item 4) */
            }
            if (pos == 0u && both && !mesh_v[MID_CHAIN]) {   /* (the chain's flow: lane 1 into lane 2) */
                int32_t r;
                for (r = 0; r < 5; r++)
                    cv_rect(10 + r, y + h - 1 + r, 10 - 2 * r, 1, C_WHITE);
            }
        } else if (ln == LN_MS) {
            uint32_t li = mesh_line_in(), ch = li == 2u ? 1u : 0u, lv, pk;   /* (the input LINE takes: the menu's) */
            const char *cn = mz_pname[0][0] ? mz_pname[0] : "CARRIER";
            x = cv_text(x, y, &FONT_S, cn, !mz.line ? C_WHITE : TE_G3) + 6;   /* (the open patch white, the LINE in
                                                         * its colour: the one K1-K3 PERFORM and banks B, C act on) */
            cv_text(x, y, &FONT_S, "+ LINE", mz.line ? MZ_LINE_C : TE_G3);
            mz_meter(y + 21, msd.pk, MID_LMS, mz_muted(LN_MS) ? TE_G3 : c);   /* (the dry MS voice: fx.c; muted grey) */
            mtr_update();
            lv = li ? mtr_lv[ch] : 0u, pk = li ? mtr_pk[ch] : 0u;   /* (no input to the LINE: an empty bar) */
            cv_text(32, y + 27, &FONT_M, li == 3u ? "IN *" : li ? (ch ? "IN 2" : "IN 1") : "--", MZ_LINE_C);
            cv_rect(70, y + 33, 106, 6, TE_G1);
            cv_rect(70, y + 33, (int32_t)(lv * 106u / MTR_W), 6, MZ_LINE_C);
            if (pk)
                cv_rect(70 + (int32_t)(pk * 106u / MTR_W), y + 32, 2, 8, C_WHITE);   /* (the peak hold) */
        } else {
            cv_text(x, y, &FONT_S, punch.hold ? "PUNCH" : "PUNCH MOTION", sel ? C_WHITE : TE_G3);
            cv_rect(32, y + 21, 144, 6, TE_G1);
        }
    }
    if (mz_legend_on())
        mz_legend();                                    /* (the pads in use: what each does, item 3) */
    else
        mz_strip(MZ_STRIP_Y);
}
/* a knob (mesh-style-2.png): the ring IS the value - a 4 px arc in its knob's colour from 0 to v over the same arc at
 * 28%, a pointer on top; v Q12 of the travel, 300 degrees; dead: the track alone, Surface1 */
static const int8_t MZ_ARC[31][2] = {{-32, 55}, {-41, 49}, {-49, 41}, {-55, 32}, {-60, 22}, {-63, 11}, {-64, 0},
                                     {-63, -11}, {-60, -22}, {-55, -32}, {-49, -41}, {-41, -49}, {-32, -55}, {-22, -60},
                                     {-11, -63}, {0, -64}, {11, -63}, {22, -60}, {32, -55}, {41, -49}, {49, -41},
                                     {55, -32}, {60, -22}, {63, -11}, {64, 0}, {63, 11}, {60, 22}, {55, 32}, {49, 41},
                                     {41, 49}, {32, 55}};   /* (cos, sin) x 64, -240 .. +60 degrees in 10 */
static void mz_knob(int32_t cx, int32_t cy, int32_t r, int32_t v, uint16_t on, uint16_t track, int live)
{
    int32_t t, a = live ? clamp((v * 300 + 2048) >> 12, 0, 300) : -1, k, ex, ey;
    for (t = 0; t <= 300; t += 2) {                     /* (the arc: 2 degrees a step, four radii) */
        int32_t i = t / 10, f = t % 10, ux, uy, rr;
        int32_t j = i < 30 ? i + 1 : 30;
        ux = MZ_ARC[i][0] * 10 + (MZ_ARC[j][0] - MZ_ARC[i][0]) * f;
        uy = MZ_ARC[i][1] * 10 + (MZ_ARC[j][1] - MZ_ARC[i][1]) * f;
        for (rr = r - 3; rr <= r; rr++)
            cv_pset(cx + ux * rr / 640, cy + uy * rr / 640, t <= a ? on : track);
    }
    if (!live)
        return;
    k = a / 10;
    ex = cx + MZ_ARC[k][0] * (r - 3) / 64, ey = cy + MZ_ARC[k][1] * (r - 3) / 64;
    cv_line(cx, cy, ex, ey, C_WHITE);
    cv_line(cx + 1, cy, ex + 1, ey, C_WHITE);
    cv_line(cx, cy + 1, ex, ey + 1, C_WHITE);
}
/* the MS page's tabs: the last group before, this page's two (lit, the unit's colour at 66%), the next */
static void mz_tabs(int32_t y, const char *const t[4], uint16_t c)
{
    int32_t x = 4;
    uint32_t k;
    for (k = 0; k < 4u; k++) {
        int32_t w = text_w(&FONT_S, t[k]);
        int on = k == 1u || k == 2u;
        if (x + w + 8 > 236)
            break;
        cv_rect(x, y, w + 8, 18, on ? c : TE_G1);
        cv_text(x + 4, y + 1, on ? &FONT_M : &FONT_S, t[k], on ? C_BLACK : TE_G3);
        x += w + 12;
    }
}
/* an MS page (mesh-style-2.png, MS > HPF / LPF): the side and the patch; the groups as tabs, this page's two lit; its
 * eight controls as ring knobs, K1-K4 over K5-K8, each labelled, its value in a tile under it, the one turned filled;
 * dim: not built yet (mesh_live). PARA flips CARRIER / LINE, < > the pages */
static void mz_ms_paint(void)
{
    uint32_t pg = mz.msp % MID_PAGES_N, base = mz.line ? MID_LINE : 0u, k;
    const char *pn = mz_pname[mz.line ? 1 : 0];
    uint16_t uc = mz.line ? MZ_LINE_C : mz_lc(LN_MS, 100), um = mz.line ? mz_mix(MZ_LINE_RGB, 66) : mz_lc(LN_MS, 66);
    char r[24];
    str_cpy(r, mesh_get(base + MID_TYPE) ? "MS-10 " : "MS-20 ", sizeof r);
    str_cpy(r + str_len(r), pn[0] ? pn : "", sizeof r - str_len(r));
    mz_headc(mz.line ? "LINE" : "CARRIER", r, uc);
    {
        const char *t[4] = {MSP_G[(pg + MID_PAGES_N - 1u) % MID_PAGES_N][1], MSP_G[pg][0], MSP_G[pg][1],
                            MSP_G[(pg + 1u) % MID_PAGES_N][0]};
        mz_tabs(22, t, um);
    }
    for (k = 0; k < 8u; k++) {                          /* (the knobs: K1-K4 the first group, K5-K8 the second) */
        uint32_t id = base + pg * 8u + k;
        const mesh_id_t *m = mesh_id(id);
        int32_t cx = 30 + (int32_t)(k & 3u) * 60, cy = 64 + (int32_t)(k >> 2) * 76, v = 0;
        int hot = mz.hot_t && mz.hot == k, live = m && mesh_live(id);
        char val[16], lb[16];
        if (!m)
            continue;
        if (m->d.max > m->d.min)
            v = (mesh_get(id) - m->d.min) * 4096 / (m->d.max - m->d.min);
        mz_knob(cx, cy, 15, v, mz_kcol(k), live ? mz_kdim(k) : TE_G2, live);
        mz_short(lb, m->d.label, 7u);
        mz_fit(lb, lb, &FONT_S, 58);
        mz_ctext(cx - 30, 60, cy + 18, &FONT_S, lb, live ? C_WHITE : TE_G2);
        mesh_text(id, val, sizeof val);
        mz_fit(val, val, &FONT_M, 52);
        cv_rect(cx - 28, cy + 36, 56, 18, hot ? mz_kcol(k) : live ? mz_kdim(k) : TE_G1);
        mz_ctext(cx - 28, 56, cy + 37, &FONT_M, val, hot ? C_BLACK : live ? C_WHITE : TE_G2);
    }
    {
        char f[24];
        str_cpy(f, mz.line ? "PARA: CARRIER" : "PARA: LINE", sizeof f);
        cv_text(4, 222, &FONT_S, f, TE_G3);
        mz_pgsq(4 + text_w(&FONT_S, f) + 8, 224, 10, 13, 7u, pg, mz.line ? 0u : 1u << 6);   /* (pads 9-15, 5.3a) */
        fmt_int(f, (int32_t)pg + 1);
        str_cpy(f + str_len(f), "/", 2);
        fmt_int(f + str_len(f), MID_PAGES_N);
        cv_text(236 - text_w(&FONT_S, f), 222, &FONT_S, f, TE_G3);
    }
}
static void mz_perf_paint(void)
{
    mz_headc("MS PERFORM", mz.para_lock ? "LOCKED" : mz.line ? "LINE" : "CARRIER", mz_lc(LN_PERF, 100));
    cv_text(4, 40, &FONT_L, "PERFORM", mz_lc(LN_PERF, 100));
    cv_text(4, 96, &FONT_S, "PADS: THE BAY (BUILD 4)", TE_G3);
    mz_strip(160);
}
/* a row of four knobs K5-K8 (s_fx): the ring filled to the value, the label, the value a tile (the one turned whole) */
static void mz_knobrow(int32_t cy)
{
    uint32_t k;
    for (k = 4; k < 8u; k++) {
        uint32_t id = mz_knob_id(k);
        const mesh_id_t *m = id == 0xFFu ? 0 : mesh_id(id);
        int32_t cx = 30 + (int32_t)(k & 3u) * 60, v = 0;
        int hot = mz.hot_t && mz.hot == k, live = m && mesh_live(id);
        char val[16], lb[16];
        if (!m) {
            mz_knob(cx, cy, 17, 0, TE_G1, TE_G1, 0);
            cv_rect(cx - 28, cy + 40, 56, 18, TE_G1);
            continue;
        }
        if (m->d.max > m->d.min)
            v = (mesh_get(id) - m->d.min) * 4096 / (m->d.max - m->d.min);
        mz_knob(cx, cy, 17, v, mz_kcol(k), live ? mz_kdim(k) : TE_G2, live);
        mz_short(lb, mz_klabel(k, m->d.label, 0), 8u);
        mz_fit(lb, lb, &FONT_S, 58);
        mz_ctext(cx - 30, 60, cy + 21, &FONT_S, lb, live ? C_WHITE : TE_G2);
        mesh_text(id, val, sizeof val);
        const felucca_font_t *vf = text_w(&FONT_M, val) > 52 ? &FONT_S : &FONT_M;   /* (FLANGE, REVERSE: the small type, whole) */
        mz_fit(val, val, vf, vf == &FONT_M ? 52 : 56);
        cv_rect(cx - 28, cy + 40, 56, 18, hot ? mz_kcol(k) : live ? mz_kdim(k) : TE_G1);
        mz_ctext(cx - 28, 56, cy + 41 + (vf != &FONT_M) * 2, vf, val, hot ? C_BLACK : live ? C_WHITE : TE_G2);
    }
}
/* a filter slot's picture (item 8): its passband over 50 Hz .. 15 kHz, HP to LP as they are now (the knobs, SWEEP,
 * FOLLOW, the LFO), the PEAKs as ticks; where it is and PRE / POST */
static void mz_slot_pic(int32_t y, uint32_t k)
{
    int32_t hc, lc, x0 = 8, w = 224, xh, xl, a = mesh_v[MSL_ID(k, MSL_ASSIGN)], yb = y + 16;
    uint16_t c = TE_COL[(k ? 3u : 1u)], cd = TE_DIM[(k ? 3u : 1u)];
    char t[28];
    msl_cuts(k, &hc, &lc);
    xh = x0 + clamp(hc, 0, 128 << 8) * w / (128 << 8), xl = x0 + clamp(lc, 0, 128 << 8) * w / (128 << 8);
    str_cpy(t, k ? "SLOT B  " : "SLOT A  ", sizeof t);
    str_cpy(t + 8, NM_SLA[clamp(a, 0, MSA_N - 1)], sizeof t - 8u);
    if (a >= MSA_VOC)
        str_cpy(t + str_len(t), mesh_v[MSL_ID(k, MSL_PREPOST)] ? "  POST" : "  PRE", sizeof t - str_len(t));
    cv_text(x0, y, &FONT_S, t, a ? c : TE_G3);
    cv_rect(x0, yb, w, 12, TE_G1);
    if (!a)
        return;
    if (xl > xh)
        cv_rect(xh, yb, xl - xh, 12, cd);
    cv_rect(xh, yb - 2, 2, 16, c), cv_rect(xl - 2, yb - 2, 2, 16, c);
    if (mesh_v[MSL_ID(k, MSL_HPPEAK)])
        cv_rect(xh - 1, yb - 2 - mesh_v[MSL_ID(k, MSL_HPPEAK)] / 32, 4, 2 + mesh_v[MSL_ID(k, MSL_HPPEAK)] / 32, C_WHITE);
    if (mesh_v[MSL_ID(k, MSL_LPPEAK)])
        cv_rect(xl - 3, yb - 2 - mesh_v[MSL_ID(k, MSL_LPPEAK)] / 32, 4, 2 + mesh_v[MSL_ID(k, MSL_LPPEAK)] / 32, C_WHITE);
}
/* OUTPUTS' picture (item 11): this start's USB LAYOUT, its three pairs as tiles (HEADPHONES' lit), each ring's length
 * (the pairs' with STEM PUNCH on, the master's on the mix); STEREO: the mix alone */
static void mz_out_pic(int32_t y)
{
    static const char *const PN[4][3] = {{"MIX", "", ""}, {"WET", "DRY", "FX"}, {"WET", "DRY", "SYNTH"}, {"VOC", "HARM", "MS"}};
    static const uint8_t PS[4][3] = {{0, 9, 9}, {0, 1, 2}, {0, 1, 3}, {9, 9, 3}};   /* (HEADPHONES' MO_*; 9: none) */
    static const uint8_t PC[4][3] = {{0, 0, 0}, {0, 2, 1}, {0, 2, 3}, {0, 1, 3}};   /* (the tile's colour: TE_COL) */
    uint32_t lay = (uint32_t)usb_layout_now() & 3u, sel = (uint32_t)mesh_v[MID_MAIN] & 3u, p, r = 0, np = lay ? 3u : 1u;
    char t[24], b[12];
    str_cpy(t, "USB  ", sizeof t);
    str_cpy(t + 5, UL_MENU_NAME[lay], sizeof t - 5u);
    cv_text(8, y, &FONT_S, t, TE_G3);
    for (p = 0; p < np; p++) {
        int32_t x = 8 + (int32_t)p * 76, w = lay ? 72 : 224;
        uint32_t ring = lay != 0u, on = PS[lay][p] == sel || (!lay && !sel);   /* (a stem layout: a ring a pair) */
        uint32_t len = ring ? (tp.n ? tp.cap * tp.s : 0u) : punch_cap;   /* (samples at 44.1 kHz) */
        uint16_t c = TE_COL[PC[lay][p]], cd = TE_DIM[PC[lay][p]];
        cv_rect(x, y + 14, w, 36, on ? c : cd);
        cv_text(x + 6, y + 16, &FONT_M, PN[lay][p], on ? C_BLACK : C_WHITE);
        if (len) {
            uint32_t cs = (len * 100u + FS / 2u) / FS;  /* (hundredths of a second, rounded: 65536 is 1.49) */
            b[0] = '0', fmt_fix(b + (cs < 100u), (int32_t)cs, 2);   /* ("0.74", not ".74") */
            str_cpy(b + str_len(b), " S", sizeof b - str_len(b));
        } else
            str_cpy(b, "DRY", sizeof b);              /* (no ring: STEM PUNCH OFF) */
        cv_text(x + 6, y + 34, &FONT_S, b, on ? C_BLACK : TE_G3);
        r += ring && tp.n;
    }
    cv_text(8, y + 54, &FONT_S, !lay ? "STEMS: USB > USB LAYOUT" : r ? (tp.s == 1u ? "RINGS: PUNCH HQ, 44.1 KHZ" : "RINGS: PUNCH, 22 KHZ")
                                                                    : "PAIRS DRY: STEM PUNCH OFF", TE_G3);
}
/* STAGE 2's line: what RATE and the EQ do in this mode */
static const char *sg_note2(void)
{
    uint32_t m = stg.mode % STG_NMODE;
    return m == STG_ADT || m == STG_FLANGE ? "RATE: THE SWEEP'S SPEED" : m == STG_REPEAT ? "REPEAT: HELD, NO FEEDBACK"
                                                                                       : "EQ + LIMIT: IN THE FEEDBACK";
}
/* the STAGE's picture (Â§11.3): one bar at the tempo, its beats; DELAY: the send, then the repeats fading with FEEDBACK;
 * ADT / FLANGE: the reads' sweep at RATE; REVERSE: the backwards segments; REPEAT: the loop held. A TIME past 1 s is
 * drawn grey and says so */
static void mz_stage_pic(int32_t y)
{
    uint32_t m = stg.mode % STG_NMODE, bpm = song.g[G_BPM] > 0 ? (uint32_t)song.g[G_BPM] : 120u, bar = (uint32_t)FS * 240u / bpm;
    uint32_t raw = stg_len_raw(stg.time % STG_TIME_N), len = stg_len(), k;
    int32_t x0 = 8, w = 224, h = 44, g = clamp(song.g[G_DFDBK], 0, 127) * ((stg.lim & 1u) ? 323 : 246), a = 32768;
    int past = raw > STG_MAX && m != STG_ADT && m != STG_FLANGE;
    uint16_t c = past ? TE_G3 : TE_COL[1], cd = TE_DIM[1];
    for (k = 0; k <= 4u; k++)                           /* the beats */
        cv_rect(x0 + (int32_t)(k * (uint32_t)w / 4u) - (k == 4u), y, 1, h, TE_G1);
    if (m == STG_ADT || m == STG_FLANGE) {              /* the sweep: the read's delay over the bar */
        uint32_t inc = LFO_INC[stg.rate & 127u] * (bar / CTL / (uint32_t)w), ph = 0;
        for (k = 0; k < (uint32_t)w; k++, ph += inc) {
            cv_rect(x0 + (int32_t)k, y + h / 2 - (osc_sine(ph) * (h / 2 - 4) >> 15), 2, 2, c);
            if (m == STG_ADT)
                cv_rect(x0 + (int32_t)k, y + h / 2 - (osc_sine(ph + 0x40000000u) * (h / 2 - 4) >> 15), 1, 1, C_WHITE);
        }
        cv_text(x0, y + h + 4, &FONT_S, m == STG_ADT ? "TWO READS NEAR 20 / 27 MS" : "SWEPT 0.5 .. 7.5 MS", TE_G3);
        return;
    }
    if (m == STG_REVERSE || m == STG_REPEAT) {          /* the segments: backwards ramps, or the one loop again */
        uint32_t L = m == STG_REVERSE && len > STG_REV_MAX ? STG_REV_MAX : len;
        int32_t sw = (int32_t)((uint64_t)L * (uint32_t)w / bar);
        sw = sw < 4 ? 4 : sw;
        for (k = 0; (int32_t)k * sw < w; k++) {
            int32_t sx = x0 + (int32_t)k * sw, ew = w - (int32_t)k * sw, j;
            ew = ew > sw ? sw : ew;
            for (j = 0; j < ew; j++) {
                int32_t hh = m == STG_REVERSE ? (h - 8) * (sw - j) / sw : (h - 8) * (k ? 2 : 3) / 3;
                cv_rect(sx + j, y + h - 4 - hh, 1, hh, k ? cd : c);
            }
            cv_rect(sx, y, 1, h, C_WHITE);
        }
    } else {                                            /* DELAY: the send, then the repeats */
        cv_rect(x0, y + 4, 3, h - 8, C_WHITE);
        for (k = 1; k < 64u; k++) {
            int32_t x = x0 + (int32_t)((uint64_t)k * len * (uint32_t)w / bar), hh;
            a = (int32_t)(((int64_t)a * g) >> 15);
            a = a > 32768 ? 32768 : a;
            hh = (h - 8) * (a >> 3) / 4096;
            if (x >= x0 + w || hh < 2)
                break;
            cv_rect(x, y + h - 4 - hh, 3, hh, c);
        }
    }
    if (past) {
        cv_text(x0, y + h + 4, &FONT_S, "PAST 1 S AT THIS TEMPO: PLAYS 1 S", TE_COL[3]);
    } else {
        char t[12];
        uint32_t ms = len * 1000u / (uint32_t)FS;
        str_cpy(t, "0000 MS", sizeof t);
        t[0] = (char)('0' + ms / 1000u % 10u), t[1] = (char)('0' + ms / 100u % 10u), t[2] = (char)('0' + ms / 10u % 10u);
        t[3] = (char)('0' + ms % 10u);
        cv_text(x0, y + h + 4, &FONT_S, m == STG_REPEAT ? "THE LOOP HELD: NOTHING NEW IN" : t, TE_G3);
    }
}
/* the ARP's picture (§12.4): 16 steps across, the notes as rows (held, else a C E G for reference), a tile a note in
 * the lane's colour; a tie joins two, a ratchet splits one, a transposed step wears a mark (up / down), a NOTES /
 * MUTATE step a white corner, a rest a grey dash. Under it the generators' rows (RHYTHM / TRANSPOSE / DEVIATE / NOTES,
 * their hits). The same ma_eval the arp plays with: turning a value redraws it at once, playing or not; the step
 * playing is lit */
static ma_lane_t mz_apv __attribute__((section(".pool")));
static void mz_arp_pic(int32_t y)
{
    uint32_t l = mesh_arp_lane(), ln = l ? LN_HARM : LN_MS, n, i, spb, base, lo = 127, hi = 0, cur = 99u, live;
    const ma_lane_t *L = &mal[l];
    track_t *t = ma_track(l);
    uint8_t lst[16];
    ma_out_t o[16];
    int32_t x0 = 8, w = 14, h = 40, gy;
    uint16_t c = mz_lc(ln, 100), cd = mz_lc(ln, 45);
    const char *info = 0;
    n = ma_notes(t, L, lst);
    if (!n) {                                           /* (no keys: a C E G to see the shape by) */
        lst[0] = 60, lst[1] = 64, lst[2] = 67, n = 3;
        info = "NO KEYS: SHOWN ON C E G";
    }
    if (L->v[MA_SRC] == MAS_PLAYED) {                   /* PLAYED: the captured pattern, its notes by their places;
                                                         * ARMED and CAPTURING drawn apart (the owner, 2026-12-06: armed
                                                         * looked like recording): ARMED a flashing REC tile, nothing
                                                         * captured yet; CAPTURING red, the bar counting, the notes as
                                                         * they are played (a held note to now) */
        uint32_t cap = mar[l].cap, mlen = (uint32_t)clamp(ma_mlen, 1, 16), pl = cap == 2u ? mlen * 192u : L->plen ? L->plen : 1u;
        uint32_t now = cap == 2u ? mar[l].ct / MA_TICK : 0u, mr = 1, blink = (fm1_ms / 400u) & 1u;
        uint16_t red = RGB(235, 60, 70);
        if (cap == 1u) {
            cv_rect(x0, y, 224, h, blink ? RGB(110, 24, 34) : TE_G1);
            mz_ctext(x0, 224, y + h / 2 - 9, &FONT_M, "ARMED: PLAY TO START", blink ? C_WHITE : red);
            cv_text(x0, y + h + 6, &FONT_S, "FIRST KEY STARTS IT  REC: CANCEL", red);
            return;
        }
        for (i = 0; i < L->pn; i++)
            mr = L->ev[i].rank + 1u > mr ? L->ev[i].rank + 1u : mr;
        cv_rect(x0, y, 224, h, cap == 2u ? RGB(52, 20, 26) : TE_G1);
        if (cap == 2u) {                                /* (capturing: the notes' heights by pitch, ranks come at the end) */
            uint32_t lo = 127, hi = 0;
            for (i = 0; i < L->pn; i++)
                lo = mar[l].capn[i] < lo ? mar[l].capn[i] : lo, hi = mar[l].capn[i] > hi ? mar[l].capn[i] : hi;
            for (i = 0; i < L->pn; i++) {
                uint32_t len = L->ev[i].len ? L->ev[i].len : (now > L->ev[i].at ? now - L->ev[i].at : 1u);
                int32_t x = x0 + (int32_t)((uint32_t)L->ev[i].at * 224u / pl), ww = (int32_t)(len * 224u / pl);
                int32_t yy = y + h - 6 - (int32_t)((uint32_t)(mar[l].capn[i] - lo) * (uint32_t)(h - 8) / (hi > lo ? hi - lo : 1u));
                cv_rect(x, yy, ww < 2 ? 2 : ww, 5, c);
            }
            cv_rect(x0 + (int32_t)((now % pl) * 224u / pl), y, 1, h, red);   /* (where the capture is) */
            {
                char b[24];
                str_cpy(b, "CAPTURING  BAR ", 24);
                fmt_int(b + str_len(b), (int32_t)(now / 192u + 1u));
                str_cpy(b + str_len(b), " / ", 4);
                fmt_int(b + str_len(b), (int32_t)mlen);
                cv_text(x0, y + h + 6, &FONT_S, b, red);
            }
            return;
        }
        for (i = 0; i < L->pn && L->plen; i++) {
            int32_t x = x0 + (int32_t)((uint32_t)L->ev[i].at * 224u / pl), ww = (int32_t)((uint32_t)L->ev[i].len * 224u / pl);
            int32_t yy = y + h - 6 - (int32_t)(L->ev[i].rank * (uint32_t)(h - 8) / (mr > 1u ? mr - 1u : 1u));
            cv_rect(x, yy, ww < 2 ? 2 : ww, 5, c);
        }
        cv_text(x0, y + h + 6, &FONT_S, L->pn ? "ANY CHORD PLAYS IT  REC: AGAIN" : "REC: CAPTURE OVER THE MOTION", TE_G3);
        return;
    }
    mz_apv = *L;
    if (!mz_apv.v[MA_SRC]) {                            /* (OFF: what ARP would play, drawn dim) */
        mz_apv.v[MA_SRC] = MAS_ARP;
        c = cd, cd = TE_G2;
        info = "SOURCE OFF: K5 TO START";
    }
    spb = ma_spb(&mz_apv);
    /* the 16 steps drawn: playing, the 16 holding the step the arp last played, each with the bar and the dice the arp
     * plays it with (its step and bar: RETRIGGER and the transport decide them, mar ls / lb; SEED 0's salt), so the lit
     * column is the notes heard (the owner, 2026-12-06: "the notes in the display don't always align"); stopped or
     * GATE (the BAR edited) from the bar's start */
    live = mar[l].started && mar[l].step && L->v[MA_SRC] && !mz_arp_gate();
    base = mz_arp_gate() ? ((uint32_t)L->v[MA_BAR] & 7u) * spb : live ? mar[l].ls - mar[l].ls % 16u : 0u;
    for (i = 0; i < 16u; i++) {
        uint32_t s = base + i, bar = live ? (uint32_t)((int32_t)mar[l].lb + (int32_t)(s / spb) - (int32_t)(mar[l].ls / spb)) : s / spb;
        ma_eval(t, &mz_apv, s + (uint32_t)clamp(L->v[MA_OFFSET], 0, 15), lst, n, bar, spb, live ? mar[l].salt : 0u, &o[i]);
        if (o[i].on || o[i].tie) {
            uint32_t j;
            for (j = 0; j < o[i].n; j++)
                lo = o[i].note[j] < lo ? o[i].note[j] : lo, hi = o[i].note[j] > hi ? o[i].note[j] : hi;
        }
    }
    if (lo > hi)
        lo = hi = 60;
    if (live)
        cur = mar[l].ls % 16u;
    else if (mar[l].started && mar[l].step && L->v[MA_SRC])
        cur = (mar[l].step - 1u) % 16u;
    for (i = 0; i < 16u; i++) {                         /* the columns, a beat's four a shade apart */
        int32_t x = x0 + (int32_t)i * w;
        cv_rect(x, y, w - 1, h, (i / 4u) & 1u ? TE_G1 : RGB(36, 36, 52));
        if (i == cur)
            cv_rect(x, y + h, w - 1, 2, C_WHITE);
    }
    for (i = 0; i < 16u; i++) {
        int32_t x = x0 + (int32_t)i * w;
        uint32_t j;
        if (!o[i].on) {
            cv_rect(x + 3, y + h - 3, w - 7, 1, TE_G2);
            continue;
        }
        for (j = 0; j < o[i].n; j++) {
            int32_t yy = y + h - 7 - (int32_t)((o[i].note[j] - lo) * (uint32_t)(h - 10) / (hi > lo ? hi - lo : 1u));
            uint16_t cc = i == cur ? C_WHITE : c;
            if (o[i].rat > 1u) {                        /* a ratchet: split */
                uint32_t r, rw = (uint32_t)(w - 2) / o[i].rat;
                for (r = 0; r < o[i].rat; r++)
                    cv_rect(x + 1 + (int32_t)(r * rw), yy, (int32_t)rw - 1, 5, cc);
            } else {
                cv_rect(x + 1, yy, w - 3 + (o[i].tie ? w : 0), 5, cc);   /* (a tie: into the next) */
            }
            if (o[i].tr)                                /* transposed: a mark above (up) or below (down) */
                cv_rect(x + w / 2 - 2, o[i].tr == 1u ? yy - 3 : yy + 6, 3, 2, TE_COL[2]);
            if (o[i].mut)
                cv_rect(x + 1, yy, 2, 2, C_WHITE);
        }
    }
    gy = y + h + 4;                                     /* the generators' rows */
    {
        const int16_t *v = mz_apv.v;
        uint32_t rr, sd = 0;
        for (rr = 0; rr < 4u; rr++) {
            uint32_t g = rr == 0u ? (v[MA_SRC] == MAS_EUCLID ? MG_EUCLID : v[MA_SRC] == MAS_SEED ? MG_SEED : 0u) :
                         rr == 1u ? (v[MA_TGEN] == MG_CYCLE ? 0u : (uint32_t)v[MA_TGEN]) :
                         rr == 2u ? (v[MA_DGEN] ? (uint32_t)v[MA_DGEN] + 1u : 0u) : (v[MA_NGEN] ? (uint32_t)v[MA_NGEN] + 1u : 0u);
            int32_t a = rr == 0u ? v[MA_RHITS] : rr == 1u ? v[MA_TA] : rr == 2u ? v[MA_DA] : v[MA_NA];
            int32_t b = rr == 0u ? v[MA_RSTEPS] : rr == 1u ? v[MA_TB] : rr == 2u ? v[MA_DB] : v[MA_NB];
            int32_t cc = rr == 0u ? v[MA_RROT] : rr == 1u ? v[MA_TC] : rr == 2u ? v[MA_DC] : v[MA_NC];
            if (!g)
                continue;
            for (i = 0; i < 16u; i++) {
                uint32_t s = base + i + (uint32_t)clamp(v[MA_OFFSET], 0, 15);
                cv_rect(x0 + (int32_t)i * w + 2, gy, w - 5, 3, ma_gen(g, a, b, cc, s, sd, 0u) ? TE_COL[rr] : TE_G1);
            }
            gy += 6;
        }
    }
    if (info && gy < y + h + 20)
        cv_text(x0, gy + 2, &FONT_S, info, TE_G3);
}
static void mz_page_paint(const char *t)
{
    if (mz.scr == MZ_ARP) {                             /* ARP (§12.3): a page's four, the pattern under, every page */
        uint32_t l = mesh_arp_lane(), pg = mz.arpp % MZ_ARP_N;
        mz_hd_rsv = 76;                                 /* (12.3a: the groups' squares in "MS n/12 < >"'s place) */
        mz_headc(MZ_ARPT[pg], "", mz_lc(l ? LN_HARM : LN_MS, 100));
        mz_hd_rsv = 0;
        if (!mz.msg_t && !ui.msg_t)
            mz_pgsq(236 - 8 * 9 + 2, 4, 7, 9, 8u, MZ_ARPG[pg], 0u);
        mz_knobrow(40);
        if (mz_arp_gate()) {                            /* the BAR's 16, as the pads draw them */
            uint32_t pat = mal[l].bar[(uint32_t)mal[l].v[MA_BAR] & 7u].pat, i;
            for (i = 0; i < 16u; i++)
                cv_rect(8 + (int32_t)i * 14, 101, 13, 6, (pat >> i) & 1u ? mz_lc(l ? LN_HARM : LN_MS, 100) : TE_G1);
        }
        mz_arp_pic(110);
        mz_strip(MZ_STRIP_Y);
        return;
    }
    if (mz.scr == MZ_FX) {                              /* FX (s_fx, §11.3): a page's four, its picture under */
        char r[16];
        uint32_t pg = mz.fxp % MZ_FXP_N, q = 3;
        str_cpy(r, "FX ", sizeof r);
        if (pg + 1u >= 10u)
            r[q++] = '1';
        r[q++] = (char)('0' + (pg + 1u) % 10u);
        r[q++] = '/', r[q++] = (char)('0' + MZ_FXP_N / 10u), r[q++] = (char)('0' + MZ_FXP_N % 10u);
        str_cpy(r + q, "  < >", sizeof r - q);
        mz_head(MZ_FXP_T[pg], r);
        mz_knobrow(56);
        if (pg == 0u)
            mz_stage_pic(124);
        else if (pg == MZ_FXP_OUT)
            mz_out_pic(116);
        else if (pg > MZ_FXP_SL)
            mz_slot_pic(124, (pg - MZ_FXP_SL - 1u) / 3u);
        else if (pg == MZ_FXP_SL) {
            mz_slot_pic(122, 0);
            mz_slot_pic(154, 1);
        } else
            cv_text(4, 130, &FONT_S, pg == 1u ? sg_note2() : pg == 2u ? "THE REVERB: ITS OWN SENDS" :
                    pg == 3u ? "VOC: THE VOCODED VOICE" : "MS: THE DRY MS VOICE (MS LEVEL)", TE_G3);
    } else {                                            /* CHORD: its three */
        mz_head(t, "MS  TRACK 3");
        mz_knobrow(56);
    }
    mz_strip(MZ_STRIP_Y);
}
/* a row (SAVE, the browser): a tile in its colour, 28% at rest, whole when it is the one; the label left, the value
 * right */
static void mz_row(int32_t y, uint16_t c, uint16_t cd, const char *l, const char *v, int on)
{
    cv_rect(0, y, 240, 30, on ? c : cd);
    cv_text(8, y + 6, on ? &FONT_M : &FONT_S, l, on ? C_BLACK : C_WHITE);
    cv_text(234 - text_w(&FONT_M, v), y + 6, &FONT_M, v, on ? C_BLACK : C_WHITE);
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
    mz_row(28, TE_COL[0], TE_DIM[0], "K5 PROJECT", v, mz.sv_row == 0u);
    mesh_pat_name(MESH_NTPL_N + mz.sv_pat, nm);
    str_cpy(v, "USER 1  ", sizeof v);
    v[5] = (char)('1' + mz.sv_pat);
    str_cpy(v + str_len(v), mesh_pat_used(MESH_NTPL_N + mz.sv_pat) ? nm : "-", sizeof v - str_len(v));
    mz_row(62, TE_COL[1], TE_DIM[1], "K6 PATCH", v, mz.sv_row == 1u);
    str_cpy(nm, mz_pname[mz.line ? 1 : 0], sizeof nm);
    mz_row(96, TE_COL[2], TE_DIM[2], "K7 K8 NAME", nm[0] ? nm : "-", mz.sv_row == 2u);
    if (mz.sv_row == 2u) {
        int32_t x = 234 - text_w(&FONT_M, nm[0] ? nm : "-"), i;
        for (i = 0; i < (int32_t)mz.sv_pos && nm[i]; i++) {
            char c1[2] = {nm[i], 0};
            x += text_w(&FONT_M, c1);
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
        uint32_t e = (uint32_t)((i % n + n) % n), q;
        char b[16];
        if (e < MESH_NTPL_N + MESH_NPAT) {
            mesh_pat_name(e, b);
            q = e < MESH_NTPL_N ? 2u : 1u;
        } else {
            str_cpy(b, "PROJECT 1", sizeof b);
            b[8] = (char)('1' + e - MESH_NTPL_N - MESH_NPAT);
            if (!mesh_proj_used(e - MESH_NTPL_N - MESH_NPAT))
                str_cpy(b + str_len(b), " -", sizeof b - str_len(b));
            q = 3u;
        }
        mz_row(24 + (int32_t)r * 32, TE_COL[q], TE_DIM[q], b,
               e < MESH_NTPL_N ? "TEMPLATE" : e < MESH_NTPL_N + MESH_NPAT ? "PATCH" : "PROJECT", r == 2u);
    }
    cv_text(4, 190, &FONT_S, "K4 TURNS   OCT+ / PAD KEEP", TE_G3);
    cv_text(4, 210, &FONT_S, "OCT- BACK  KNOB BANK CLOSE", TE_G3);
}
/* ---- the kept pages (ARP, SCALE, GLOBAL ...: SLOOP's pages, mesh-ui-spec.md §2) in the Mesh's look (s_global): the
 * title a grey tag and its place right, the page's four as tiles K5-K8 (the one turned whole, its position a bar),
 * the strip under them (K1-K4 PERFORM, K5-K8 the page's) */
static int mesh_kept_ok(void)
{
    const page_t *pg = cur_page();
    if (ui.home || pg->scope == SC_TRK || pg->scope == SC_STEP || pg->scope == SC_SONG || pg->scope == SC_DRUM)
        return 0;
    if (pg->graph == GR_BROWSE || pg->graph == GR_USER || pg->graph == GR_SLOTS || pg->graph == GR_ROLL ||
        pg->graph == GR_SLCR)
        return 0;
    return !(is_drum(TSEL) && !page_for_drum(pg));
}
static struct { char l[4][12], v[4][16]; int16_t ratio[4]; uint8_t on[4]; } mk;
static void mk_read(void)                               /* the page's four as draw_columns has them */
{
    const page_t *pg = cur_page();
    uint32_t c;
    for (c = 0; c < 4u; c++) {
        int16_t *vp;
        const param_desc_t *d = page_desc(pg, c, &vp);
        char val[12], vu[24];
        const char *unit = "";
        mk.l[c][0] = mk.v[c][0] = 0, mk.ratio[c] = -1, mk.on[c] = 0;
        if (!d || !d->label || d->label[0] == '-')
            continue;
        if (pg->id[c] == G_INFO && pg->scope == SC_GLOBAL) {
            if (!usb.config) {
                str_cpy(mk.l[c], "USB", sizeof mk.l[c]);
                str_cpy(mk.v[c], !usb.up ? "OFF" : usb.setups ? "ENUM" : usb.sof_seen ? "BUS" : "WAIT", sizeof mk.v[c]);
                mk.on[c] = 1;
                continue;
            }
            fmt_int(val, (int32_t)(song.cpu_q8 * 100u / 256u));
            unit = "%";
        } else {
            param_format(d, *vp, val, &unit);
            mk.ratio[c] = (int16_t)(d->fmt == F_ENUM && d->max < 2 ? -1 : RATIO(d, *vp));
        }
        str_cpy(mk.l[c], d->label, sizeof mk.l[c]);
        str_cpy(vu, val, sizeof vu);
        if (unit && unit[0]) {
            if (unit[0] != '%' && unit[0] != '/')
                str_cpy(vu + str_len(vu), " ", sizeof vu - str_len(vu));
            str_cpy(vu + str_len(vu), unit, sizeof vu - str_len(vu));
        }
        mi_units(vu, mk.v[c], sizeof mk.v[c]);
        mk.on[c] = 1;
    }
}
static uint32_t mk_sig(void)
{
    uint32_t c, s = str_hash(0, cur_page()->title) + ui.page * 7u + (ui.hot_t ? ui.hot_col + 1u : 0u) * 101u +
                    (ui.msg_t ? str_hash(5u, ui.msg) : 0u) + (uint32_t)(mz.hot_t ? mz.hot + 1u : 0u) * 32452843u;
    for (c = 0; c < 4u; c++)
        s = str_hash(str_hash(s * 31u, mk.l[c]), mk.v[c]) + (uint32_t)mk.ratio[c];
    for (c = 0; c < 4u; c++) {
        uint32_t id = mz_knob_id(c);
        s = s * 31u + (uint32_t)(id == 0xFFu ? 0 : mesh_get(id)) + id;
    }
    return s;
}
static void mk_paint(void)
{
    const page_t *pg = cur_page();
    uint32_t c, n, k = page_pos(&n);
    char t[16];
    const char *pt = pg->scope == SC_ENGINE ? ENGINES[TSEL->eng_req % NENGINES]->page_title[pg->id[0] != P_E0] : 0;
    t[0] = 0;
    if (n > 1u) {
        fmt_int(t, (int32_t)k);
        str_cpy(t + str_len(t), "/", 2);
        fmt_int(t + str_len(t), (int32_t)n);
    }
    if (!pt && pg->fam == FAM_SCL)                       /* (SLOOP's "SEL": the SCALE button's here) */
        pt = pg->title[3] ? "SCALE 2" : "SCALE";
    mz_head(pt ? pt : pg->title, t);
    for (c = 0; c < 4u; c++) {
        int32_t x = 2 + (int32_t)(c & 1u) * 119, y = 24 + (int32_t)(c >> 1) * 79;
        uint32_t kk = c + 4u;
        int hot = ui.hot_t && ui.hot_col == c && mk.on[c];
        uint16_t fg = hot ? C_BLACK : C_WHITE;
        char v[16];
        cv_rect(x, y, 117, 75, !mk.on[c] ? TE_G1 : hot ? mz_kcol(kk) : mz_kdim(kk));
        mz_chip(x + 3, y + 3, kk, hot);
        if (!mk.on[c]) {
            cv_text(x + 19, y + 3, &FONT_S, "--", TE_G2);
            continue;
        }
        cv_text(x + 19, y + 3, hot ? &FONT_M : &FONT_S, mk.l[c], fg);
        if (text_w(&FONT_L, mk.v[c]) <= 107) {
            cv_text(x + 6, y + 28, &FONT_L, mk.v[c], fg);
        } else {
            mz_fit(v, mk.v[c], &FONT_M, 107);
            cv_text(x + 6, y + 36, &FONT_M, v, fg);
        }
        if (mk.ratio[c] >= 0) {                         /* (the position: a bar along the foot, in its colour) */
            int32_t w = 109 * mk.ratio[c] / 1000;
            cv_rect(x + 4, y + 67, 109, 4, hot ? mz_kdim(kk) : TE_G1);
            cv_rect(x + 4, y + 67, w, 4, hot ? C_BLACK : mz_kcol(kk));
        }
    }
    for (c = 0; c < 4u; c++)
        mz_strip_k(c);
    for (c = 0; c < 4u; c++) {
        char sl[12];
        int hot = ui.hot_t && ui.hot_col == c;
        if (mk.on[c])
            mz_short(sl, mk.l[c], 5u);
        mz_cell(c + 4u, mk.on[c] ? sl : 0, mk.v[c], hot, 1);
    }
}
static uint32_t mk_last;
static int mesh_kept_draw(void)
{
    uint32_t pass, sig;
    if (!mesh_kept_ok())
        return 0;
    if (mz.hot_t)
        mz.hot_t--;
    mk_read();
    sig = mk_sig();
    if (ui.force)
        lcd_fill(0, 0, 240, 240, C_BLACK), mk_last = sig + 1u;
    if (sig == mk_last)
        return 1;
    mk_last = sig;
    cv_lc = 1;
    for (pass = 0; pass < 2u; pass++) {
        cv_begin(240, 120, C_BLACK);
        cv_oy = -(int32_t)(pass * 120u);
        mk_paint();
        cv_oy = 0;
        cv_blit(0, pass * 120u);
    }
    cv_lc = 0;
    return 1;
}
/* the punch pages (FX held, or PERFORM's page; the owner 2026-12-04: "we have our own punch pages"): smk_tpunch.h's
 * page of twelve effects + the sequencer row, and page 2, Selectable Punch In Effects (smk_brep.h), drawn in the Mesh
 * look. The stems are the units' tracks: T1 HARM, T2 LINE, T3 the vocoder and the MS; no drum track */
static const char *mp_stem(uint32_t q)           /* (T3: the vocoder's output while it runs, else the MS dry) */
{
    return q == 0u ? "HARM" : q == 1u ? "LINE" : mesh_v[MID_VOCON] ? "VOC" : "MS";
}
static const uint8_t MP_LINE_RGB[3] = {MZ_LINE_RGB};
static const uint8_t *mp_stem_rgb(uint32_t q)    /* a stem's UNIT colour (1a): HARM cyan, LINE violet, VOC / MS */
{
    return q == 0u ? LANE_RGB[LN_HARM] : q == 1u ? MP_LINE_RGB : LANE_RGB[mesh_v[MID_VOCON] ? LN_VOC : LN_MS];
}
static uint16_t mp_crust(const uint8_t *c, uint32_t pct)   /* a pad (1a): pct of its colour over Crust (17,17,27) */
{
    return RGB(17 + ((int32_t)c[0] - 17) * (int32_t)pct / 100, 17 + ((int32_t)c[1] - 17) * (int32_t)pct / 100,
               27 + ((int32_t)c[2] - 27) * (int32_t)pct / 100);
}
static uint16_t mp_stem_c(uint32_t q, uint32_t pct) { return mp_crust(mp_stem_rgb(q), pct); }
static void mp_pad(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)   /* a pad: a filled tile, rounded */
{
    cv_rect(x, y, w, h, c);
    cv_rect(x, y, 1, 1, C_BLACK), cv_rect(x + w - 1, y, 1, 1, C_BLACK);
    cv_rect(x, y + h - 1, 1, 1, C_BLACK), cv_rect(x + w - 1, y + h - 1, 1, 1, C_BLACK);
}
#define MP_PERF LANE_RGB[LN_PERF]                /* (the punch-ins are PERFORM's: its UNIT colour, Mocha Text) */
static void mp_head(const char *t)
{
    int32_t x;
    mz_headc(t, 0, mz_lc(LN_PERF, 100));
    if (mz.msg_t || ui.msg_t)
        return;
    x = text_w(&FONT_M, t) + 16;
    if (ly_lock != LY_PLAY) {                           /* LOCK: a white tag beside the name */
        int32_t w = text_w(&FONT_M, "LOCK") + 10;
        cv_rect(x, 0, w, 20, C_WHITE);
        cv_text(x + 5, 1, &FONT_M, "LOCK", C_BLACK);
        x += w + 6;
    }
    {                                                   /* what the keys play: the punch-ins, or a track */
        char tb[3] = {'T', (char)('1' + song.sel % NTRK), 0};
        const char *bt = pk_keys ? tb : "FX";
        int32_t w = text_w(&FONT_M, bt) + 10;
        cv_rect(x, 0, w, 20, pk_keys ? mp_stem_c(song.sel % 3u, 100) : TE_G4);
        cv_text(x + 5, 1, &FONT_M, bt, C_BLACK);
    }
}
static uint8_t mp_role_v[4];
static void mp_page1(void)
{
    static const char *const SH[TP_PAGE_N] = {"LOOP 4", "LOOP 8", "LOOP 16", "LOOP 32", "STUTT", "REVERSE", "STOP",
                                              "HALF", "LOOP 8T", "GATE", "REWIND", "FREEZE"};
    static const char *const LBS[SQ_LB_N] = {"2 BAR", "1 BAR", "1/2 B", "1/4", "1/8", "1/16"};
    static const char *const GRS[SQ_GRID_N] = {"4", "8", "16", "4.", "8.", "16."};
    static const char *const RL[4] = {"FADE", "LOOP BK", "RAMP", "KEYS"};
    uint32_t i;
    char r[16];
    r[0] = 0;
    if (thr_req)
        str_cpy(r, thr_req == 3u ? "REV + ECHO" : thr_req == 2u ? "ECHO THROW" : "REV THROW", sizeof r);
    else if (sq_tempo_shown()) {
        fmt_int(r, (int32_t)sq_tempo_shown());
        str_cpy(r + str_len(r), " BPM", 5);
    }
    mp_head("PUNCH");
    if (r[0] && !mz.msg_t && !ui.msg_t)
        cv_text(236 - text_w(&FONT_M, r), 1, &FONT_M, r, TE_G3);   /* (a layer's readout: Medium, 1a) */
    for (i = 0; i < 16u; i++) {                         /* the pads as they sit: four rows of four */
        int32_t x = 2 + (int32_t)(i & 3u) * 60, y = 24 + (int32_t)(i >> 2) * 40;
        char lb[12];
        int on;
        if (i >= TP_PAGE_N) {                           /* row 4: FLIP, LOOP BACK, RAMP UP / DOWN, their settings */
            uint32_t q = i - TP_PAGE_N;
            on = (sq_held >> q) & 1u;
            if (q == SQ_FLIP)
                str_cpy(lb, "FLIP", sizeof lb);
            else if (q == SQ_LOOPBK)
                str_cpy(lb, "LB ", sizeof lb), str_cpy(lb + 3, LBS[sq_lb % SQ_LB_N], 6);
            else
                str_cpy(lb, q == SQ_UP ? "UP " : "DN ", sizeof lb), str_cpy(lb + 3, GRS[sq_grid % SQ_GRID_N], 4);
        } else {
            on = punch.req == (int8_t)TP_PAGE[i];
            str_cpy(lb, SH[i], sizeof lb);
        }
        mp_pad(x, y, 58, 37, mp_crust(i < TP_PAGE_N ? TP_KIND_RGB[TP_PAGE_K[i]] : TP_KIND_RGB[TPK_SEQ], on ? 100u : 25u));
                                                        /* (1a: 25% at rest, held full, Crust text; each in its kind's
                                                         * colour, as Mewcoder's: ROADMAP item 1) */
        mz_fit(lb, lb, &FONT_M, 54);
        mz_ctext(x, 58, y + 11, &FONT_M, lb, on ? C_BLACK : C_WHITE);
    }
    for (i = 0; i < 4u; i++)
        mz_strip_k(i);                                  /* K1-K4: PERFORM, as on every page */
    for (i = 0; i < 4u; i++) {                          /* the page's four (the knob each role is on) */
        uint32_t kk = 4u + i;
        char v[12];
        uint8_t now;
        if (i == 0u)
            fmt_int(v, song.g[G_FXFADE]), now = (uint8_t)song.g[G_FXFADE];
        else if (i == 1u)
            str_cpy(v, LBS[sq_lb % SQ_LB_N], sizeof v), now = sq_lb;
        else if (i == 2u)
            str_cpy(v, GRS[sq_grid % SQ_GRID_N], sizeof v), now = sq_grid;
        else {
            v[0] = pk_keys ? 'T' : 'F', v[1] = pk_keys ? (char)('1' + song.sel % NTRK) : 'X', v[2] = 0;
            now = (uint8_t)(pk_keys ? 1u + song.sel % NTRK : 0u);
        }
        if (now != mp_role_v[i])
            mp_role_v[i] = now, mz.hot = (uint8_t)kk, mz.hot_t = 40;
        mz_cell(kk, RL[i], v, mz.hot_t && mz.hot == kk, 1);
    }
}
static void mp_page2(void)
{
    static const char *const NAME[8] = {"INTVL", "OFFSET", "GRID", "CHANCE", "GATE", "DECAY", "PITCH", "WET"};
    uint32_t k = br_ksel % 3u, i, all = (pg2_hold >> k) & 1u;
    const uint8_t *s = br_s[k];
    mp_head("REPEAT");
    if (!mz.msg_t && !ui.msg_t) {
        const char *tr = all ? "ALL" : mp_stem(k);
        cv_text(236 - text_w(&FONT_M, tr), 1, &FONT_M, tr, all ? C_WHITE : mp_stem_c(k, 100));
    }
    for (i = 0; i < 8u; i++) {                          /* K1-K8: BEAT REPEAT's settings for that stem */
        int32_t x = 2 + (int32_t)(i & 3u) * 60, y = 24 + (int32_t)(i >> 2) * 52;
        uint32_t lit = PG2_K[i] == pg2_last;
        char v[12], lb[12];
        uint16_t fg = lit ? C_BLACK : C_WHITE;
        pg2_val(v, PG2_K[i], s);
        cv_rect(x, y, 58, 49, lit ? mz_kcol(i) : mz_kdim(i));
        mz_chip(x + 2, y + 3, i, lit);
        mz_fit(v, v, &FONT_M, 41);
        cv_text(x + 55 - text_w(&FONT_M, v), y + 2, &FONT_M, v, fg);
        mz_fit(lb, NAME[i], &FONT_S, 56);
        cv_text(x + 2, y + 28, &FONT_S, lb, lit ? C_BLACK : TE_G4);
    }
    cv_text(4, 129, &FONT_S, "PUNCH", TE_G3);
    cv_text(124, 129, &FONT_S, "REPEAT", TE_G3);
    cv_text(4, 213, &FONT_S, "KNOBS SET", TE_G3);
    cv_text(124, 213, &FONT_S, "MUTE", TE_G3);
    for (i = 0; i < 12u; i++) {                         /* the pads: PUNCH, REPEAT over KNOBS SET, MUTE; three stems each */
        uint32_t q = i % 3u, grp = (i / 3u) & 1u, row = i / 6u;
        uint32_t on = (br_on >> q) & 1u, run = on && br_ready && br[q].phase;
        int32_t x = (int32_t)grp * 121 + (int32_t)q * 40, y = 148 + (int32_t)row * 33;
        uint16_t f = mp_stem_c(q, 25u), tc = C_WHITE;  /* (1a: a pad 25% of its unit colour at rest) */
        char lb[8];
        if (!row && !grp && ((tp_sel >> q) & 1u))
            f = mp_stem_c(q, 90u), tc = C_BLACK;        /* PUNCH: the stem punched (lit, 90%) */
        else if (!row && grp && (run || on))
            f = run ? C_WHITE : mp_stem_c(q, 90u), tc = C_BLACK;   /* REPEAT: on; Text while it repeats */
        else if (row && !grp && q == k)
            f = mp_stem_c(q, 100u), tc = C_BLACK;       /* KNOBS SET: this stem (selected: full) */
        else if (row && grp && ((br_mute >> q) & 1u))
            f = TE_COL[3], tc = C_BLACK;                /* MUTE: Peach, the warning (Red is REC / clip only) */
        mp_pad(x, y, 39, 30, f);
        mz_fit(lb, mp_stem(q), &FONT_S, 39);
        mz_ctext(x, 39, y + 6, &FONT_S, lb, tc);
    }
}
static void mp_led(uint32_t p, const uint8_t *c, uint32_t pct)
{
    padled_set(p, (uint8_t)(c[0] * pct / 100u), (uint8_t)(c[1] * pct / 100u), (uint8_t)(c[2] * pct / 100u));
}
/* the pads' lights on the punch pages, as the screen draws them (1a: lit 90%, unlit 25%) */
static int mesh_punch_leds(void)
{
    static const uint8_t PEACH[3] = {250, 179, 135};
    uint32_t c;
    if (ui.layer != LY_FX)
        return 0;
    if (!pg2_on) {
        for (c = 0; c < 16u; c++) {
            int on = c >= TP_PAGE_N ? (int)((sq_held >> (c - TP_PAGE_N)) & 1u) : punch.req == (int8_t)TP_PAGE[c];
            mp_led(c, c >= TP_PAGE_N ? TP_KIND_RGB[TPK_SEQ] : TP_KIND_RGB[TP_PAGE_K[c]], on ? 90u : 25u);   /* (kinds) */
        }
        return 1;
    }
    for (c = 0; c < 4u; c++) {                          /* page 2: PUNCH, REPEAT / KNOBS SET, MUTE (no drum column) */
        const uint8_t *s;
        int on = (br_on >> c) & 1u, run = on && br_ready && br[c].phase;
        if (c == TRK_DRUM) {
            padled_set(c, 0, 0, 0), padled_set(4u + c, 0, 0, 0), padled_set(8u + c, 0, 0, 0), padled_set(12u + c, 0, 0, 0);
            continue;
        }
        s = mp_stem_rgb(c);
        mp_led(c, s, (tp_sel >> c) & 1u ? 90u : 25u);
        if (run)
            mp_led(4u + c, MP_PERF, 90u);
        else
            mp_led(4u + c, s, on ? 90u : 25u);
        mp_led(8u + c, s, c == br_ksel ? 90u : 25u);
        if ((br_mute >> c) & 1u)
            mp_led(12u + c, PEACH, 90u);
        else
            mp_led(12u + c, s, 25u);
    }
    return 1;
}
static uint32_t mp_last;
static uint8_t mp_pg;
static void mesh_punch_draw(void)
{
    uint32_t pass, i, sig = pg2_on * 7u + (ly_lock != LY_PLAY) * 13u + pk_keys * 31u + song.sel * 37u + thr_req * 41u +
                             (uint32_t)punch.req * 43u + sq_held * 47u + sq_lb * 53u + sq_grid * 59u +
                             (uint32_t)song.g[G_FXFADE] * 61u + sq_tempo_shown() * 67u + tp_sel * 71u + br_on * 73u +
                             br_mute * 79u + br_ksel * 83u + pg2_hold * 89u + pg2_last * 97u + br_ready * 101u +
                             (uint32_t)(mz.hot_t ? mz.hot + 1u : 0u) * 103u + (uint32_t)mz.msg_t * 107u +
                             (uint32_t)ui.msg_t * 109u + str_hash(0, ui.msg);
    if (mz.hot_t)
        mz.hot_t--;
    if (mz.msg_t)
        mz.msg_t--;
    for (i = 0; i < 4u; i++) {
        uint32_t id = mz_knob_id(i);
        sig = sig * 31u + (uint32_t)(id == 0xFFu ? 0 : mesh_get(id));
    }
    for (i = 0; i < 3u; i++)
        sig = sig * 31u + (uint32_t)(br[i].phase != 0) + br_s[i][0] +
              br_s[i][1] * 3u + br_s[i][2] * 5u + br_s[i][3] * 7u + br_s[i][4] * 11u + br_s[i][5] * 13u +
              br_s[i][6] * 17u + br_s[i][7] * 19u;
    if (ui.force || mp_pg != pg2_on + 1u) {
        if (mp_pg == 0u)                                /* (first shown: K5-K8 as they are, none lit) */
            mp_role_v[0] = (uint8_t)song.g[G_FXFADE], mp_role_v[1] = sq_lb, mp_role_v[2] = sq_grid,
            mp_role_v[3] = (uint8_t)(pk_keys ? 1u + song.sel % NTRK : 0u);
        lcd_fill(0, 0, 240, 240, C_BLACK), mp_last = sig + 1u, mp_pg = (uint8_t)(pg2_on + 1u);
    }
    if (sig == mp_last)
        return;
    mp_last = sig;
    cv_lc = 1;
    for (pass = 0; pass < 2u; pass++) {
        cv_begin(240, 120, C_BLACK);
        cv_oy = -(int32_t)(pass * 120u);
        if (pg2_on)
            mp_page2();
        else
            mp_page1();
        cv_oy = 0;
        cv_blit(0, pass * 120u);
    }
    cv_lc = 0;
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
    s = s * 31u + mesh_unit_in(0) * 5u + mesh_unit_in(1) * 7u + mesh_line_in() * 11u;   /* (the lanes' inputs: item 16) */
    s = s * 31u + (uint32_t)mz_muted(LN_VOC) + (uint32_t)mz_muted(LN_HARM) * 2u + (uint32_t)mz_muted(LN_MS) * 4u;   /* (MUTEs) */
    if (mz.scr == MZ_HOME && mz_legend_on()) {          /* (the legend: its tiles as the pads light, the meters moving) */
        uint8_t c[3];
        s = s * 31u + 1u;
        for (k = 0; k < 16u; k++) {
            mz_pad_rgb(k, c);
            s = s * 31u + c[0] + c[1] * 3u + c[2] * 7u;
        }
    }
    s = s * 31u + (uint32_t)mal[mesh_arp_lane()].v[MA_HOLD] * 7u + mesh_arp_lane();   /* (the header's HOLD badge) */
    if (mz.scr == MZ_FX)                                /* (the FX pages: the page, the picture's inputs) */
        s = s * 31u + mz.fxp * 7u + (uint32_t)stg.mode * 13u + (uint32_t)stg.rate * 17u + (uint32_t)stg.lim * 19u;
    if (mz.scr == MZ_ARP) {                             /* (the ARP: the lane's values, its bars, the notes, the step) */
        uint32_t l = mesh_arp_lane();
        const uint8_t *b = (const uint8_t *)&mal[l];
        s = s * 31u + mz.arpp * 7u + l * 3u + mar[l].cap * 5u + TSEL->nheld * 11u;
        for (k = 0; k < (uint32_t)__builtin_offsetof(ma_lane_t, ev) + 6u * mal[l].pn; k++)
            s = s * 33u + b[k];
        for (k = 0; k < TSEL->nheld; k++)
            s = s * 31u + TSEL->held[k];
        if (mar[l].started)
            s = s * 31u + mar[l].step % 16u + mar[l].ls * 17u + mar[l].lb * 19u + mar[l].salt;   /* (what the picture
                                                         * follows: the step played, its bar, the dice) */
        if (mar[l].cap)                                 /* (ARMED's flash, CAPTURING's line and bar: they move) */
            s = s * 31u + (fm1_ms / 400u & 1u) + (mar[l].cap == 2u ? mar[l].ct / MA_TICK / 6u * 2u : 0u);
    }
    if (mz.scr == MZ_HOME) {
        mtr_update();
        s += (uint32_t)(mtr_lv[0] >> 2) * 1000373u + (uint32_t)(mtr_lv[1] >> 2) * 1000379u;
        for (k = 0; k < 3u; k++) {                      /* (the lanes' meters, as drawn: they were not here, so HOME
                                                         * moved them only when something else changed; 2026-12-07) */
            int32_t pk = mz_lane_pk(k == 0u ? LN_VOC : k == 1u ? LN_HARM : LN_MS);
            s = s * 31u + (pk > 0 ? mesh_isqrt((uint32_t)pk) * 144u / 219u : 0u) / 4u;
        }
        s = s * 31u + vpg.byp * 3u + vpg.brsel * 5u + vpg.addsel * 7u + voc_dry * 11u + voc_bridge * 13u + voc_hf * 17u;
    }                                                   /* (the VOC lane's BYPASS / BRIDGING / ADDITION: item 3) */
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
    cv_lc = 1;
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
        else if (mz.scr == MZ_ARP)
            mz_page_paint("ARP");
        else
            mz_page_paint("FX");
        cv_oy = 0;
        cv_blit(0, pass * 120u);
    }
    cv_lc = 0;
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
