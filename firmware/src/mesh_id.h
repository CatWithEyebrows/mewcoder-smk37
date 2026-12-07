/* SPDX-License-Identifier: GPL-3.0-only */
/* Mewcoder Mesh: the Mesh ID table (mesh-ui-spec.md §1: one parameter table). Every Mesh control has a fixed ID (a
 * byte, append-only: projects, the CC map, the motion and the editor keep them). The pages, the fader banks, PERFORM's
 * knobs and the lanes' quick controls set values through mesh_turn / mesh_set only.
 * Where a value lives (MK_*):
 *   MK_OWN  mesh_v[id]: Mesh's own (the MS voice's panel, ms_voice.c reads it; the modes, the sweeps ...)
 *   MK_TP   trk[a].p[b]
 *   MK_G    song.g[b]
 *   MK_U8   a uint8_t of the vocoder / harmoniser / punch (p), 0 .. max; drawn as its menu row (mi = the MI_ item)
 *   MK_I16  an int16_t (p), min .. max
 *   MK_I8   an int8_t (p), min .. max
 *   MK_ARP  the ARP's (0xC0 + MA_*, mesh_arp.h): the selected lane's (MS: track 3, HARM: track 1), so a value is a
 *           lane's as the motion that records it is; GATE 2's three are the BAR being edited's
 * The MS voice plays (ms_voice.c): the CARRIER's LP CUT / PEAK are the menu's CARRIER > CUTOFF / RESO, its ENVELOPES'
 * ATTACK .. RELEASE (EG 2) track 3's ADSR, LEVEL .. REV SEND track 3's; what is not built yet is drawn dim (mesh_live).
 * Included by mesh_ui.c (after ui_menu.c, ui_vpage.c, ui_hpage.c). */
#pragma once
#if !SMK_MESH_BUILD
#error "mesh_id.h: the Mesh build only"
#endif

enum { MK_OWN, MK_TP, MK_G, MK_U8, MK_I16, MK_I8, MK_ARP };

/* the MS patch's IDs (CARRIER 0x00.., LINE the same + MID_LINE); a page row is four of them */
enum {
    MID_TYPE, MID_UNISON, MID_COPIES, MID_DETUNE,          /* VOICE  K1-K4 */
    MID_V1LVL, MID_V2LVL, MID_NOISE, MID_RING,             /*        K5-K8 */
    MID_V1SCALE, MID_V1WAVE, MID_V1PW, MID_V1FM,           /* OSC */
    MID_V2SCALE, MID_V2WAVE, MID_V2PITCH, MID_V2FM,
    MID_HPCUT, MID_HPPEAK, MID_HPMG, MID_HPEG,             /* FILTERS */
    MID_LPCUT, MID_LPPEAK, MID_LPMG, MID_LPEG,
    MID_E1DLY, MID_E1ATK, MID_E1REL, MID_E2HOLD,           /* ENVELOPES */
    MID_E2ATK, MID_E2DEC, MID_E2SUS, MID_E2REL,
    MID_MGWAVE, MID_MGFREQ, MID_SHSRC, MID_SHCLK,          /* MG / PLAY */
    MID_PORTA, MID_VELVCA, MID_VELLPF, MID_SPREAD,
    MID_GATE, MID_GPAT, MID_GRATE, MID_GDEPTH,             /* GATE / OUT */
    MID_LEVEL, MID_PAN, MID_FXSEND, MID_REVSEND,
    MID_PATH, MID_INPUT, MID_EXTLVL, MID_VCAMODE,          /* PATH / ESP (the LINE's) */
    MID_ESPSIG, MID_ESPLOW, MID_ESPHIGH, MID_ESPTHR,
    MID_SWEEP,                                             /* the section's SWEEP (bank G) */
    MID_MS_N
};
#define MID_LINE 0x40u                                     /* + an MS ID: the LINE patch's */
#define MID_PAGES_N 7u                                     /* VOICE OSC FILTERS ENVELOPES MG/PLAY GATE/OUT PATH/ESP */
/* the inputs' routes (the menu's INPUT > IN 1 / IN 2, voc_inl / voc_inr, as IDs for the editor: the owner 2026-12-07);
 * in the gap after the LINE's IDs (0x79 ..), the high range being full */
enum { MID_IN1 = MID_LINE + MID_MS_N, MID_IN2, MID_MSHARM, MID_ULAY, MID_PAIR1, MID_PAIR2, MID_PAIR3, MID_RT_END };

/* the rest (0x80..) */
enum {
    MID_GSWEEP = 0x80,                                     /* the global SWEEP (§6a) */
    MID_LVOC, MID_LHARM, MID_LMS, MID_LLINE,               /* bank A LEVELS */
    MID_VBYP, MID_VBRG, MID_VADD, MID_VFX,                 /* HOME VOC quick: BYPASS (DRY), BRIDGING, ADDITION, FX SEND */
    MID_HMIX, MID_HFB, MID_HVIN, MID_HFX,                  /* HOME HARM quick: MIX, FEEDBACK, VOICE IN, FX SEND */
    MID_HMIC1, MID_HMIC2, MID_HMIC3,                       /* bank D: the voices' MICRO */
    MID_TRIML, MID_TRIMR, MID_DRY,                         /* bank F INPUT */
    MID_SVOC, MID_SHARM, MID_SMS, MID_FXRET,               /* bank E SENDS */
    MID_SLOTA, MID_SLOTB,                                  /* bank G: the slots' SWEEP (build 4: the slots) */
    MID_PFADE, MID_PXFADE, MID_MLEN, MID_UNDO,             /* HOME PERFORM quick: FADE, XFADE, MOTION LENGTH, UNDO */
    MID_VOCON, MID_HARMON, MID_CHAIN, MID_ORDER,           /* HOME pads 5-8 */
    MID_LOOPLEN, MID_BRGRID,                               /* LOOP's length, BEAT REPEAT's grid */
    MID_RSIZE, MID_RDAMP, MID_DTIME, MID_DFDBK,            /* the FX page (today's reverb and delay, until build 3) */
    MID_DMIX, MID_HPITCH,
    MID_CHORD, MID_STRUM, MID_VLEAD,                       /* the CHORD page (SEQ MS: track 3 until build 5) */
    MID_INPAIR,                                            /* INPUT > STEREO PAIR: IN 2 follows IN 1, one source (build 3) */
    MID_SMODE, MID_STIME, MID_SLOW, MID_SHIGH,             /* the FX STAGE (§11, build 3; FEEDBACK MID_DFDBK, RETURN */
    MID_SLIM, MID_SRATE,                                   /*   MID_DMIX: mesh_stage.h) */
    MID_RRET, MID_HREV,                                    /* the reverb's RETURN, HARM > REV */
    MID_GL_END,                                            /* (MESH_GL's end) */
    MID_SLA0 = MID_GL_END,                                 /* slot A's MSL_* (build 4, item 8: 0xB5 .. 0xBF) */
    MID_END = MID_SLA0 + 11
};
/* a filter slot's settings (mesh-ui-spec.md §6a, §7 SLOTS; hq-insert-build.md §4b), one table for both slots as the
 * MS patch's for CARRIER / LINE: slot A at MID_SLA0, slot B at MID_SLB0. FOLLOW and the LFO each move both cutoffs
 * (the MS-20's T.EXT); the ESP as a source waits for the ESP */
enum { MSL_ASSIGN, MSL_PREPOST, MSL_HPCUT, MSL_HPPEAK, MSL_LPCUT, MSL_LPPEAK, MSL_FOLLOW, MSL_FTIME, MSL_LRATE,
       MSL_LSHAPE, MSL_LAMT, MSL_N };
enum { MSA_OFF, MSA_CARR, MSA_INPUT, MSA_VOC, MSA_HARM, MSA_MAIN, MSA_N };   /* ASSIGN */
#define MID_HI0 0xF1u                                      /* after the ARP's: slot B, then the outputs' and SWEEP FOLLOWS */
enum {
    MID_SLB0 = MID_HI0,                                    /* slot B's MSL_* (0xF1 .. 0xFB) */
    MID_SWFOL = MID_SLB0 + MSL_N,                          /* SLOTS > SWEEP FOLLOWS: ALL / SLOTS / MS (§6a) */
    MID_MAIN,                                              /* OUTPUTS > HEADPHONES: what the headphone out (3.5 mm jack) plays (item 11) */
    MID_SPUNCH,                                            /* OUTPUTS > STEM PUNCH: the pairs' rings (smk_tpunch.h stem_fx) */
    MID_HI_END
};
_Static_assert(MID_END - MID_SLA0 == MSL_N, "mesh_id.h: slot A's IDs");
#define MESH_NV 256u
_Static_assert(MID_END <= MID_ARP && MID_ARP + MA_N <= MID_HI0 && MID_HI_END <= MESH_NV && MID_RT_END <= MID_GSWEEP,
               "mesh_id.h: the ID ranges");
#define MSL_ID(k, p) ((k) ? MID_SLB0 + (p) : MID_SLA0 + (p))   /* slot k's setting p */

static int16_t mesh_v[MESH_NV] __attribute__((section(".pool")));   /* MK_OWN values (the project keeps them; the pool:
                                                           * .data + .bss is full; set at boot, mesh_store_boot) */
static uint8_t mesh_perf[4] = {MID_LPCUT, MID_LPPEAK, MID_LPMG, MID_GSWEEP};   /* PERFORM K1-K4 (§4.1) */

typedef struct {
    param_desc_t d;
    uint8_t kind, a, b, mi;                                /* MK_TP: track a, param b; MK_G: b; MK_U8: mi (its row) */
    void *p;
} mesh_id_t;

static const char *const NM_MTYPE[] = {"MS-20", "MS-10"};
static const char *const NM_UNI[] = {"OFF", "VOICE", "OSC"};
static const char *const NM_RING[] = {"VCO", "INPUT"};
static const char *const NM_V1W[] = {"TRI", "SAW", "PULSE", "NOISE"};
static const char *const NM_V2W[] = {"SAW", "SQR", "NARROW", "RING"};
static const char *const NM_V1S[] = {"32'", "16'", "8'", "4'"};
static const char *const NM_V2S[] = {"16'", "8'", "4'", "2'"};
static const char *const NM_MGW[] = {"TRI", "SAW", "RAMP", "RECT"};
static const char *const NM_SHS[] = {"NOISE", "MG", "INPUT"};
static const char *const NM_SHC[] = {"MG", "TEMPO", "GATE"};
static const char *const NM_PATH[] = {"SYNTH", "FILTER", "MIX", "FOLLOW"};
static const char *const NM_LIN[] = {"IN L", "IN R", "IN L+R"};
static const char *const NM_VCA[] = {"DRONE", "TRIG", "KEYS"};   /* (2026-12-07: DRONE first, the LINE as it
                                                           * always played; TRIG kept its value) */
static const char *const NM_ONOFF2[] = {"OFF", "ON"};
static const char *const NM_RT[MESH_RT_N] = {"VOICE>BOTH", "VOICE>VOC", "VOICE>HARM", "MS", "LINE", "CARRIER",
                                             "OFF"};   /* (the menu's order: smk_vocoder.h MESH_RT_ORD) */
static const char *const NM_ULAY[] = {"STEREO", "WET/DRY/FX", "WET/DRY/SYN", "AUTO", "CUSTOM"};   /* (mesh_ulay) */
static const char *const NM_CHAIN[] = {"CHAIN", "PARALLEL"};
static const char *const NM_ORDER[] = {"VOC>HARM", "HARM>VOC"};
static const char *const NM_LOOPL[] = {"LOOP 32", "LOOP 16", "LOOP 8", "LOOP 4"};   /* (the punch loops there are) */
static const char *const NM_GRID[] = {"1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32", "1/32T", "1/64"};   /* (BEAT
                                                           * REPEAT's GRID: smk_brep.h BR_GRIDN) */
static const char *const NM_SMODE[] = {"DELAY", "ADT", "FLANGE", "REVERSE", "REPEAT"};   /* (mesh_stage.h STG_*) */
static const char *const NM_STIME[] = {"1/32", "1/16T", "1/16", "1/16D", "1/8T", "1/8", "1/8D", "1/4T", "1/4", "1/4D",
                                       "1/2", "25ms", "50ms", "75ms", "100ms", "150ms", "200ms", "300ms", "400ms",
                                       "500ms", "750ms", "1s"};
static const char *const NM_SLIM[] = {"SAFE", "H949"};
static const char *const NM_ASRC[] = {"OFF", "ARP", "EUCLID", "SEED", "PLAYED"};
static const char *const NM_ASTY[MST_N] = {"UP", "DOWN", "UP-DOWN", "DOWN-UP", "UP & DN", "DN & UP", "CONVERGE",
                                           "DIVERGE", "CON+DIV", "PINKY UP", "PINKY UD", "THUMB UP", "THUMB UD",
                                           "AS PLAYED", "CHORD", "RANDOM", "RND OTHER", "RND ONCE", "WALK", "REPEAT"};
static const char *const NM_ARATE[MA_RATE_N] = {"1/1", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64", "1/4T", "1/8T",
                                                "1/16T", "1/32T", "1/64T", "1/4D", "1/8D", "1/16D", "1/32D", "FREE"};
static const char *const NM_AOM[] = {"UP", "DOWN", "UP-DOWN", "ALT"};
static const char *const NM_ART[] = {"OFF", "NOTE", "BAR"};
static const char *const NM_AVAR[] = {"A", "B", "C", "D", "E", "F", "G", "H"};
static const char *const NM_ATGEN[] = {"OFF", "CYCLE", "EUCLID", "SEED"};
static const char *const NM_AGEN[] = {"OFF", "EUCLID", "SEED"};
static const char *const NM_ADEP[] = {"1", "2", "3", "4", "5", "6", "7", "ANY"};
static const char *const NM_AFROM[] = {"KEYS", "CHORD", "TRACKER"};
static const char *const NM_AGATE[] = {"KEYS", "VOICE", "PATTERN", "MS GATE"};
static const char *const NM_AQ[] = {"OFF", "1/32", "1/16", "1/8"};
static const char *const NM_ABAR[] = {"BAR 1", "BAR 2", "BAR 3", "BAR 4", "BAR 5", "BAR 6", "BAR 7", "BAR 8"};
static const char *const NM_AMOVE[] = {"NONE", "ROTATE", "HITS", "SEED"};
static const char *const NM_AAND[] = {"OFF", "AND"};
static const char *const NM_AVEL[] = {"PLAYED", "FIXED", "RAMP", "ACCENT"};
static const char *const NM_AORD[] = {"NOTE", "PLAYED"};
static const char *const NM_GPAT[] = {"1", "2", "3", "4", "5", "6", "7", "8"};
static const char *const NM_SLA[MSA_N] = {"OFF", "EXT CARR", "INPUT", "VOC OUT", "HARM OUT", "MAIN"};
static const char *const NM_PREPOST[] = {"PRE", "POST"};
static const char *const NM_FTIME[] = {"2/60ms", "5/150ms", "15/400ms", "40/1s"};   /* FOLLOW's attack / release */
#define MSL_RATE_N 19u
#define MSL_RATE_SYNC 9u                                   /* (the first nine: the tempo's) */
static const char *const NM_LRATE[MSL_RATE_N] = {"4 BAR", "2 BAR", "1 BAR", "1/2", "1/4", "1/4T", "1/8", "1/8T", "1/16",
                                                 "0.1Hz", "0.2Hz", "0.5Hz", "1Hz", "2Hz", "3Hz", "5Hz", "8Hz", "12Hz",
                                                 "20Hz"};
static const char *const NM_LSHAPE[] = {"TRI", "SQR", "S/H"};
static const char *const NM_SWFOL[] = {"ALL", "SLOTS", "MS"};
static const char *const NM_MAIN[] = {"WET", "DRY", "FX", "SYNTH"};   /* (fx.c MO_*: the headphones) */
static const char *const NM_SPUNCH[] = {"OFF", "PUNCH", "PUNCH HQ"};  /* (smk_tpunch.h SFX_*) */

#define MD(l, f, lo, hi, df, n) {l, f, lo, hi, df, n, 0}
#define OWN(l, f, lo, hi, df, n) {MD(l, f, lo, hi, df, n), MK_OWN, 0, 0, 0, 0}
#define TPID(l, f, lo, hi, df, t, pp) {MD(l, f, lo, hi, df, 0), MK_TP, t, pp, 0, 0}
#define GID(l, f, lo, hi, df, g) {MD(l, f, lo, hi, df, 0), MK_G, 0, g, 0, 0}
#define U8ID(l, hi, v, m) {MD(l, F_INT, 0, hi, 0, 0), MK_U8, 0, 0, m, (void *)&(v)}
#define I16ID(l, f, lo, hi, df, v) {MD(l, f, lo, hi, df, 0), MK_I16, 0, 0, 0, (void *)&(v)}
#define I8ID(l, f, lo, hi, df, v) {MD(l, f, lo, hi, df, 0), MK_I8, 0, 0, 0, (void *)&(v)}

/* the CARRIER's MS IDs (the LINE's: the same, MK_OWN throughout until build 4) */
static const mesh_id_t MESH_MS[MID_MS_N] = {
    OWN("TYPE", F_ENUM, 0, 1, 0, NM_MTYPE), OWN("UNISON", F_ENUM, 0, 2, 0, NM_UNI), OWN("COPIES", F_INT, 2, 3, 2, 0),
    OWN("DETUNE", F_INT, 0, 127, 12, 0),
    OWN("VCO1", F_PCT, 0, 127, 127, 0), OWN("VCO2", F_PCT, 0, 127, 0, 0), OWN("NOISE", F_PCT, 0, 127, 0, 0),
    OWN("RING", F_ENUM, 0, 1, 0, NM_RING),
    OWN("SCALE", F_ENUM, 0, 3, 2, NM_V1S), OWN("WAVE", F_ENUM, 0, 3, 1, NM_V1W), OWN("PW", F_PCT, 0, 127, 64, 0),
    OWN("FM MG", F_PCT, 0, 127, 0, 0),
    OWN("SCALE", F_ENUM, 0, 3, 1, NM_V2S), OWN("WAVE", F_ENUM, 0, 3, 0, NM_V2W), OWN("PITCH", F_BIPCT, -64, 63, 0, 0),
    OWN("FM EG", F_PCT, 0, 127, 0, 0),
    OWN("HP CUT", F_CUTOFF, 0, 127, 0, 0), OWN("HP PEAK", F_PCT, 0, 127, 0, 0), OWN("HP MG", F_PCT, 0, 127, 0, 0),
    OWN("HP EG2", F_PCT, 0, 127, 0, 0),
    {MD("LP CUT", F_INT, 0, 127, 127, 0), MK_U8, 0, 0, MI_VCUT, (void *)&voc_cut},   /* (today's carrier: the saws') */
    {MD("LP PEAK", F_INT, 0, 127, 0, 0), MK_U8, 0, 0, MI_VRES, (void *)&voc_res},
    OWN("LP MG", F_PCT, 0, 127, 0, 0), OWN("LP EG2", F_PCT, 0, 127, 0, 0),
    OWN("EG1 DLY", F_PCT, 0, 127, 0, 0), OWN("EG1 ATK", F_PCT, 0, 127, 0, 0), OWN("EG1 REL", F_PCT, 0, 127, 40, 0),
    OWN("EG2 HOLD", F_PCT, 0, 127, 0, 0),
    TPID("ATTACK", F_TIME, 0, 127, 0, VOC_TRK, P_ATK), TPID("DECAY", F_TIME, 0, 127, 60, VOC_TRK, P_DEC),
    TPID("SUSTAIN", F_PCT, 0, 127, 127, VOC_TRK, P_SUS), TPID("RELEASE", F_TIME, 0, 127, 20, VOC_TRK, P_REL),
    OWN("MG WAVE", F_ENUM, 0, 3, 0, NM_MGW), OWN("MG FREQ", F_PCT, 0, 127, 50, 0),
    OWN("S/H SRC", F_ENUM, 0, 2, 0, NM_SHS), OWN("S/H CLK", F_ENUM, 0, 2, 0, NM_SHC),
    OWN("PORTA", F_PCT, 0, 127, 0, 0), OWN("VEL>VCA", F_PCT, 0, 127, 64, 0), OWN("VEL>LPF", F_PCT, 0, 127, 0, 0),
    OWN("SPREAD", F_PCT, 0, 127, 0, 0),
    OWN("GATE", F_ENUM, 0, 1, 0, NM_ONOFF2), OWN("PATTERN", F_ENUM, 0, 7, 0, NM_GPAT), OWN("RATE", F_PCT, 0, 127, 64, 0),
    OWN("DEPTH", F_PCT, 0, 127, 127, 0),
    TPID("LEVEL", F_PCT, 0, 127, 100, VOC_TRK, P_LEVEL), TPID("PAN", F_BIPCT, -64, 63, 0, VOC_TRK, P_PAN),
    OWN("STG SEND", F_PCT, 0, 127, 0, 0), OWN("REV SEND", F_PCT, 0, 127, 0, 0),   /* (item 9: the dry MS voice's own,
                                                           * MS > STG / MS > REV; the vocoded voice's are VOC's, bank E) */
    OWN("PATH", F_ENUM, 0, 3, 0, NM_PATH), OWN("INPUT", F_ENUM, 0, 2, 1, NM_LIN), OWN("EXT LVL", F_PCT, 0, 127, 100, 0),
    OWN("VCA", F_ENUM, 0, 2, 0, NM_VCA),
    OWN("SIG LVL", F_PCT, 0, 127, 64, 0), OWN("LOW CUT", F_PCT, 0, 127, 0, 0), OWN("HIGH CUT", F_PCT, 0, 127, 127, 0),
    OWN("THRESH", F_PCT, 0, 127, 40, 0),
    OWN("SWEEP", F_FILT, -64, 63, 0, 0),
};

static const mesh_id_t MESH_GL[MID_GL_END - MID_GSWEEP] = {
    OWN("SWEEP", F_FILT, -64, 63, 0, 0),                  /* (§6a: an offset on each section's SWEEP, never on what feeds
                                                           * the vocoder: ms_voice.c ms_gsweep. SLOOP's DJ filter is gone) */
    TPID("VOC", F_PCT, 0, 127, 100, VOC_TRK, P_LEVEL), TPID("HARM", F_PCT, 0, 127, 100, 0, P_LEVEL),   /* (the units'
                                                           * tracks' levels: the vocoder track 3, the harmoniser 1) */
    OWN("MS", F_PCT, 0, 127, 0, 0), OWN("LINE", F_PCT, 0, 127, 100, 0),
    U8ID("BYPASS", VOC_MIX_N - 1u, voc_dry, MI_VDRY), U8ID("BRIDGING", VOC_BR_N - 1u, voc_bridge, MI_VBR),
    U8ID("ADDITION", VOC_MIX_N - 1u, voc_hf, MI_VHF), TPID("STG SEND", F_PCT, 0, 127, 0, VOC_TRK, P_DLY),
    I16ID("MIX", F_PCT, 0, 127, 64, hm_wd), I16ID("FEEDBACK", F_PCT, 0, 127, 0, hm_fb),
    {MD("VOICE IN", F_PCT, 0, 127, 100, 0), MK_U8, 0, 0, 0, (void *)&hm_send[0]}, TPID("FX SEND", F_PCT, 0, 127, 0, 0, P_DLY),
    I8ID("V1 MICRO", F_INT, -100, 100, 0, hs.mic[0]), I8ID("V2 MICRO", F_INT, -100, 100, 0, hs.mic[1]),
    I8ID("V3 MICRO", F_INT, -100, 100, 0, hs.mic[2]),
    U8ID("IN L TRIM", VOC_TRIM_N - 1u, voc_trim[0], MI_VTRL), U8ID("IN R TRIM", VOC_TRIM_N - 1u, voc_trim[1], MI_VTRR),
    OWN("DRY", F_PCT, 0, 127, 0, 0),
    TPID("VOC>STG", F_PCT, 0, 127, 0, VOC_TRK, P_DLY), TPID("HARM>FX", F_PCT, 0, 127, 0, 0, P_DLY),   /* (HARM>FX: unused
                                                           * since build 3, the harmoniser has no stage send) */
    TPID("VOC>REV", F_PCT, 0, 127, 0, VOC_TRK, P_REV), GID("STG RET", F_PCT, 0, 127, 64, G_DMIX),   /* (MID_SMS: was
                                                           * MS>FX, never played; VOC and MS are one track) */
    OWN("SLOT A", F_FILT, -64, 63, 0, 0), OWN("SLOT B", F_FILT, -64, 63, 0, 0),
    GID("FADE", F_INT, 0, 15, 0, G_FXFADE), U8ID("XFADE", TPX_N - 1u, tp_xfl, MI_XFADE),
    OWN("MOTION", F_INT, 1, 16, 4, 0), OWN("UNDO", F_INT, 0, 1, 0, 0),
    OWN("VOC", F_ENUM, 0, 1, 1, NM_ONOFF2), OWN("HARM", F_ENUM, 0, 1, 0, NM_ONOFF2),
    OWN("MODE", F_ENUM, 0, 1, 0, NM_CHAIN), OWN("ORDER", F_ENUM, 0, 1, 0, NM_ORDER),
    OWN("LOOP", F_ENUM, 0, 3, 3, NM_LOOPL), OWN("GRID", F_ENUM, 0, 8, 4, NM_GRID),
    GID("REV SIZE", F_PCT, 0, 127, 64, G_RSIZE), GID("REV DAMP", F_PCT, 0, 127, 64, G_RDAMP),
    GID("DLY TIME", F_INT, 0, 8, 1, G_DTIME), GID("FEEDBACK", F_PCT, 0, 127, 40, G_DFDBK),   /* (DLY TIME: SLOOP's,
                                                           * unused since build 3: the STAGE's TIME is MID_STIME) */
    GID("RETURN", F_PCT, 0, 127, 64, G_DMIX), I16ID("PITCH", F_BIPCT, -64, 63, 0, hm_pitch),
    {MD("CHORD", F_ENUM, 0, 5, 0, N_CHORD), MK_TP, VOC_TRK, P_CHORD, 0, 0}, TPID("STRUM", F_INT, -60, 60, 0, VOC_TRK, P_STRUM),
    {MD("VLEAD", F_ENUM, 0, 1, 0, N_ONOFF), MK_TP, VOC_TRK, P_VLEAD, 0, 0},
    OWN("PAIR", F_ENUM, 0, 1, 0, NM_ONOFF2),
    OWN("MODE", F_ENUM, 0, 4, 0, NM_SMODE), OWN("TIME", F_ENUM, 0, 21, 8, NM_STIME),
    OWN("LOW dB", F_INT, -12, 18, 0, 0), OWN("HIGH dB", F_INT, -12, 4, 0, 0),
    OWN("FB LIMIT", F_ENUM, 0, 1, 0, NM_SLIM), OWN("RATE", F_PCT, 0, 127, 40, 0),
    OWN("RETURN", F_PCT, 0, 127, 100, 0), TPID("HARM>REV", F_PCT, 0, 127, 0, 0, P_REV),
};
_Static_assert(sizeof MESH_GL / sizeof MESH_GL[0] == MID_GL_END - MID_GSWEEP, "MESH_GL: one row an ID");
static const mesh_id_t MESH_SL[MSL_N] = {                  /* a slot's (both slots': MSL_ID) */
    OWN("ASSIGN", F_ENUM, 0, MSA_N - 1, MSA_OFF, NM_SLA), OWN("PRE/POST", F_ENUM, 0, 1, 0, NM_PREPOST),
    OWN("HP CUT", F_CUTOFF, 0, 127, 0, 0), OWN("HP PEAK", F_PCT, 0, 127, 0, 0),
    OWN("LP CUT", F_CUTOFF, 0, 127, 127, 0), OWN("LP PEAK", F_PCT, 0, 127, 0, 0),
    OWN("FOLLOW", F_BIPCT, -64, 63, 0, 0), OWN("F TIME", F_ENUM, 0, 3, 1, NM_FTIME),
    OWN("LFO RATE", F_ENUM, 0, MSL_RATE_N - 1, 12, NM_LRATE), OWN("LFO SHAPE", F_ENUM, 0, 2, 0, NM_LSHAPE),
    OWN("LFO AMT", F_BIPCT, -64, 63, 0, 0),
};
static const mesh_id_t MESH_RT[MID_RT_END - MID_IN1] = {    /* the routes (mesh_get / mesh_set: an index of MESH_RT_ORD) */
    {MD("IN 1", F_ENUM, 0, MESH_RT_N - 1, 0, NM_RT), MK_U8, 0, 0, 0, (void *)&voc_inl},
    {MD("IN 2", F_ENUM, 0, MESH_RT_N - 1, 0, NM_RT), MK_U8, 0, 0, 0, (void *)&voc_inr},
    OWN("MS>HARM", F_PCT, 0, 127, 0, 0),                  /* §11.1: the MS voice into the HARMONISER, beside the routes */
    {MD("LAYOUT", F_ENUM, 0, 4, 0, NM_ULAY), MK_U8, 0, 0, 0, 0},   /* §11.6 (mesh_ulay: a replug past AUTO / CUSTOM) */
    {MD("PAIR 1-2", F_ENUM, 0, PS_N - 1, PS_VOC, NM_PSRC), MK_U8, 0, 0, 0, (void *)&mesh_pair[0]},
    {MD("PAIR 3-4", F_ENUM, 0, PS_N - 1, PS_HARM, NM_PSRC), MK_U8, 0, 0, 0, (void *)&mesh_pair[1]},
    {MD("PAIR 5-6", F_ENUM, 0, PS_N - 1, PS_MS, NM_PSRC), MK_U8, 0, 0, 0, (void *)&mesh_pair[2]},
};
static const mesh_id_t MESH_XT[MID_HI_END - MID_SWFOL] = {   /* after slot B */
    OWN("SWEEP FOL", F_ENUM, 0, 2, 0, NM_SWFOL),
    OWN("HEADPHONES", F_ENUM, 0, 3, 0, NM_MAIN),   /* (the owner 2026-12-07: Headphone Out, the 3.5 mm jack) */
    {MD("STEM PUNCH", F_ENUM, 0, 2, 1, NM_SPUNCH), MK_U8, 0, 0, 0, (void *)&stem_fx},   /* (the menu's PUNCH > STEM FX) */
};

/* the ARP's (MK_ARP, 0xC0 + MA_*; the generators' A / B / C read HITS / STEPS / ROTATE under EUCLID, DENSITY (of 16)
 * / LENGTH / SEED under SEED: the page names them as they are) */
#define AID(l, f, lo, hi, df, n) {MD(l, f, lo, hi, df, n), MK_ARP, 0, 0, 0, 0}
static const mesh_id_t MESH_ARP[MA_N] = {
    AID("SOURCE", F_ENUM, 0, 4, MAS_OFF, NM_ASRC), AID("STYLE", F_ENUM, 0, MST_N - 1, MST_UP, NM_ASTY),
    AID("RATE", F_ENUM, 0, MA_RATE_N - 1, 4, NM_ARATE), AID("GATE %", F_INT, 5, 100, 50, 0),
    AID("OCTAVES", F_INT, 1, 4, 1, 0), AID("OCT DIR", F_ENUM, 0, 3, 0, NM_AOM), AID("REPEATS", F_INT, 1, 4, 1, 0),
    AID("SWING %", F_INT, 0, 100, 0, 0),
    AID("STEPS", F_INT, 0, 8, 0, 0), AID("DIST", F_INT, -12, 12, 1, 0), AID("RETRIG", F_ENUM, 0, 2, 1, NM_ART),
    AID("OFFSET", F_INT, 0, 15, 0, 0),
    AID("MUTATE %", F_INT, 0, 100, 0, 0), AID("DEVIATE %", F_INT, 0, 100, 0, 0), AID("VAR A-H", F_ENUM, 0, 7, 0, NM_AVAR),
    AID("SEED", F_INT, 0, 999, 0, 0),
    AID("TRANSPOSE", F_ENUM, 0, 3, 0, NM_ATGEN), AID("T HITS", F_INT, 0, 16, 4, 0), AID("T STEPS", F_INT, 1, 16, 8, 0),
    AID("T ROT", F_INT, 0, 999, 0, 0),
    AID("DEVIATE", F_ENUM, 0, 2, 0, NM_AGEN), AID("D HITS", F_INT, 0, 16, 3, 0), AID("D STEPS", F_INT, 1, 16, 8, 0),
    AID("D ROT", F_INT, 0, 999, 0, 0),
    AID("NOTES", F_ENUM, 0, 2, 0, NM_AGEN), AID("N HITS", F_INT, 0, 16, 3, 0), AID("N STEPS", F_INT, 1, 16, 8, 0),
    AID("DEPTH", F_ENUM, 0, 7, 0, NM_ADEP),
    AID("FROM", F_ENUM, 0, 2, 0, NM_AFROM), AID("GATE", F_ENUM, 0, 3, 0, NM_AGATE),
    AID("QUANT", F_ENUM, 0, 3, 2, NM_AQ), AID("N ROT", F_INT, 0, 999, 0, 0),
    AID("CYCLE", F_INT, 1, 8, 1, 0), AID("BAR", F_ENUM, 0, 7, 0, NM_ABAR), AID("MOVE", F_ENUM, 0, 3, 0, NM_AMOVE),
    AID("AMOUNT", F_INT, -8, 8, 1, 0),
    AID("BAR VAR", F_ENUM, 0, 7, 0, NM_AVAR), AID("BAR HITS", F_INT, 0, 16, 0, 0), AID("BAR ROT", F_INT, 0, 15, 0, 0),
    AID("V + PAT", F_ENUM, 0, 1, 0, NM_AAND),
    AID("STEPS", F_INT, 2, 16, 16, 0), AID("HITS", F_INT, 0, 16, 7, 0), AID("ROTATE", F_INT, 0, 999, 0, 0),
    AID("ACCENT", F_INT, 0, 16, 4, 0),
    AID("VEL", F_ENUM, 0, 3, MVL_FIXED, NM_AVEL), AID("DECAY %", F_INT, 0, 100, 0, 0),
    AID("HOLD", F_ENUM, 0, 1, 0, NM_ONOFF2), AID("ORDER", F_ENUM, 0, 1, 0, NM_AORD),
    AID("FREE MS", F_INT, 20, 2000, 250, 0),
};
static uint32_t mesh_arp_lane(void) { return ma_lane_of(TSEL); }
static int16_t *mesh_arp_lref(uint32_t lane, uint32_t i)   /* the value an ARP ID is on a lane (GATE 2's: the BAR's) */
{
    ma_lane_t *L = &mal[lane & 1u];
    ma_bar_t *b = &L->bar[(uint32_t)L->v[MA_BAR] & 7u];
    static int16_t view;
    if (i == MA_BVAR)
        view = b->var;
    else if (i == MA_BHITS)
        view = b->hits;
    else if (i == MA_BROT)
        view = b->rot;
    else
        return &L->v[i % MA_N];
    return &view;
}
static void mesh_arp_lput(uint32_t lane, uint32_t i, int32_t v)
{
    ma_lane_t *L = &mal[lane & 1u];
    ma_bar_t *b = &L->bar[(uint32_t)L->v[MA_BAR] & 7u];
    if (i == MA_BVAR)
        b->var = (uint8_t)v;
    else if (i == MA_BHITS)
        b->hits = (uint8_t)v;
    else if (i == MA_BROT)
        b->rot = (uint8_t)v;
    else
        L->v[i % MA_N] = (int16_t)v;
}
static int16_t *mesh_arp_ref(uint32_t i) { return mesh_arp_lref(mesh_arp_lane(), i); }   /* (the selected lane's) */
static void mesh_arp_put(uint32_t i, int32_t v) { mesh_arp_lput(mesh_arp_lane(), i, v); }

/* the descriptor of an ID; 0 for none */
static const mesh_id_t *mesh_id(uint32_t id)
{
    if (id < MID_LINE + MID_MS_N)
        return (id & 0x3Fu) < MID_MS_N ? &MESH_MS[id & 0x3Fu] : 0;
    if (id >= MID_IN1 && id < MID_RT_END)
        return &MESH_RT[id - MID_IN1];
    if (id >= MID_GSWEEP && id < MID_GL_END)
        return &MESH_GL[id - MID_GSWEEP];
    if (id >= MID_SLA0 && id < MID_END)
        return &MESH_SL[id - MID_SLA0];
    if (id >= MID_SLB0 && id < MID_SLB0 + MSL_N)
        return &MESH_SL[id - MID_SLB0];
    if (id >= MID_SWFOL && id < MID_HI_END)
        return &MESH_XT[id - MID_SWFOL];
    if (id >= MID_ARP && id < MID_ARP + MA_N)
        return &MESH_ARP[id - MID_ARP];
    return 0;
}
/* the LINE's MS IDs are its own values (MK_OWN) until build 4: the carrier's links above are the CARRIER's only */
static int mesh_line(uint32_t id) { return id >= MID_LINE && id < MID_LINE + MID_MS_N; }

static int32_t mesh_get(uint32_t id)
{
    const mesh_id_t *m = mesh_id(id);
    if (!m)
        return 0;
    if (m->kind == MK_ARP)
        return *mesh_arp_ref(id - MID_ARP);
    if (id == MID_ULAY)
        return (int32_t)mesh_ulay();
    if (id >= MID_PAIR1 && id <= MID_PAIR3)             /* (AUTO: what the pair carries; CUSTOM: its setting) */
        return mesh_pair_now(id - MID_PAIR1);
    if (id == MID_IN1 || id == MID_IN2) {               /* (a route: its place in the menu's order) */
        uint32_t r = *(const uint8_t *)m->p % VR_N, k = 0;
        while (k + 1u < MESH_RT_N && MESH_RT_ORD[k] != r)
            k++;
        return (int32_t)k;
    }
    if (mesh_line(id) || m->kind == MK_OWN)
        return mesh_v[id & 0xFFu];
    switch (m->kind) {
    case MK_TP: return trk[m->a % NTRK].p[m->b];
    case MK_G: return song.g[m->b];
    case MK_U8: return *(const uint8_t *)m->p;
    case MK_I16: return *(const int16_t *)m->p;
    default: return *(const int8_t *)m->p;
    }
}
static void mesh_set(uint32_t id, int32_t v)
{
    const mesh_id_t *m = mesh_id(id);
    if (!m)
        return;
    v = clamp(v, m->d.min, m->d.max);
    if (m->kind == MK_ARP) {
        mesh_arp_put(id - MID_ARP, v);
        return;
    }
    if (id == MID_ULAY) {
        mesh_ulay_set((uint32_t)v);
        return;
    }
    if (id >= MID_PAIR1 && id <= MID_PAIR3) {           /* (as the menu's rows: a pair set makes the layout CUSTOM) */
        mesh_pair_put(id - MID_PAIR1, (uint32_t)v);
        return;
    }
    if (id == MID_IN1 || id == MID_IN2) {               /* (as the menu's row: STEREO PAIR on, IN 2 turns IN 1 too) */
        uint8_t *x = id == MID_IN1 || mesh_v[MID_INPAIR] ? &voc_inl : &voc_inr;
        *x = MESH_RT_ORD[v % MESH_RT_N];
        if (mesh_v[MID_INPAIR])
            voc_inr = voc_inl;
        return;
    }
    if (mesh_line(id) || m->kind == MK_OWN) {
        mesh_v[id & 0xFFu] = (int16_t)v;
        return;
    }
    switch (m->kind) {
    case MK_TP: trk[m->a % NTRK].p[m->b] = (int16_t)v; break;
    case MK_G: song.g[m->b] = (int16_t)v; break;
    case MK_U8: *(uint8_t *)m->p = (uint8_t)v; break;
    case MK_I16: *(int16_t *)m->p = (int16_t)v; break;
    default: *(int8_t *)m->p = (int8_t)v; break;
    }
}
/* the LINE's INPUT is where the menu's INPUT sends LINE (build 3: each input routed on its own), shown, never a second
 * setting to disagree with it: bit 0 IN 1, bit 1 IN 2 */
static uint32_t mesh_line_in(void)
{
    return (VOC_ROUTE(voc_inl) == VR_T2 ? 1u : 0u) | (VOC_ROUTE(voc_inr) == VR_T2 ? 2u : 0u);
}
/* a knob's detents (accelerated over the range, as the pages') */
static void mesh_turn(uint32_t id, uint32_t role, int32_t s)
{
    const mesh_id_t *m = mesh_id(id);
    if (!m)
        return;
    if (id == MID_LINE + MID_INPUT) {                     /* (a view: the routes are the menu's) */
        ui_say("LINE INPUT:", "MENU > INPUT");
        return;
    }
    mesh_set(id, mesh_get(id) + (m->d.names || m->d.max - m->d.min < 24 ? (s > 0 ? 1 : -1) : accel(role, s, m->d.max - m->d.min)));
}
/* a fader 0..127 onto the ID's range */
static void mesh_fader(uint32_t id, uint32_t pos)
{
    const mesh_id_t *m = mesh_id(id);
    if (m)
        mesh_set(id, m->d.min + (int32_t)((pos & 127u) * (uint32_t)(m->d.max - m->d.min) + 63u) / 127);
}
/* the ID's value as text (the menu row's words where it is one) */
static void mesh_text(uint32_t id, char *val, uint32_t n)
{
    const mesh_id_t *m = mesh_id(id);
    const char *unit;
    char b[16];
    val[0] = 0;
    if (!m)
        return;
    if (id == MID_LINE + MID_INPUT) {
        static const char *const N[4] = {"NONE", "IN 1", "IN 2", "IN 1+2"};
        str_cpy(val, N[mesh_line_in() & 3u], n);
        return;
    }
    if (!mesh_line(id) && m->kind == MK_U8 && m->mi) {
        uint16_t c;
        const char *t = mi_value(m->mi, &c);
        str_cpy(val, t ? t : "", n);
        return;
    }
    if (m->d.fmt == F_ENUM && m->d.names) {              /* (whole: param_format keeps 5 letters, FLANGE, PARALLEL) */
        str_cpy(val, m->d.names[clamp(mesh_get(id), m->d.min, m->d.max)], n);
        return;
    }
    param_format(&m->d, mesh_get(id), b, &unit);
    str_cpy(val, b, n);
    if (unit && *unit && str_len(val) + str_len(unit) < n)
        str_cpy(val + str_len(val), unit, n - str_len(val));
}
/* the MS IDs that play (ms_voice.c), a bit an ID: the CARRIER's, the LINE's; the rest are drawn dim */
#define MSB(x) (1ull << (x))
static const uint64_t MS_LIVE_C = MSB(MID_TYPE) | MSB(MID_UNISON) | MSB(MID_COPIES) | MSB(MID_DETUNE) | MSB(MID_V1LVL) |
    MSB(MID_V2LVL) | MSB(MID_NOISE) | MSB(MID_V1SCALE) | MSB(MID_V1WAVE) | MSB(MID_V1PW) | MSB(MID_V1FM) |
    MSB(MID_V2SCALE) | MSB(MID_V2WAVE) | MSB(MID_V2PITCH) | MSB(MID_V2FM) | MSB(MID_HPCUT) | MSB(MID_HPPEAK) |
    MSB(MID_HPMG) | MSB(MID_HPEG) | MSB(MID_LPCUT) | MSB(MID_LPPEAK) | MSB(MID_LPMG) | MSB(MID_LPEG) | MSB(MID_E1DLY) |
    MSB(MID_E1ATK) | MSB(MID_E1REL) | MSB(MID_E2ATK) | MSB(MID_E2DEC) | MSB(MID_E2SUS) | MSB(MID_E2REL) |
    MSB(MID_MGWAVE) | MSB(MID_MGFREQ) | MSB(MID_VELVCA) | MSB(MID_VELLPF) | MSB(MID_LEVEL) | MSB(MID_PAN) |
    MSB(MID_FXSEND) | MSB(MID_REVSEND) | MSB(MID_SWEEP) | MSB(MID_EXTLVL);   /* (EXT LVL: IN > MS, §11) */
static const uint64_t MS_LIVE_L = MSB(MID_TYPE) | MSB(MID_HPCUT) | MSB(MID_HPPEAK) | MSB(MID_HPMG) | MSB(MID_LPCUT) |
    MSB(MID_LPPEAK) | MSB(MID_LPMG) | MSB(MID_MGWAVE) | MSB(MID_MGFREQ) | MSB(MID_LEVEL) | MSB(MID_PATH) |
    MSB(MID_EXTLVL) | MSB(MID_SWEEP) | MSB(MID_INPUT) | MSB(MID_FXSEND) | MSB(MID_REVSEND) |   /* (the sends: T1 / T2's,
                                                           * ms_pins) */
    MSB(MID_VCAMODE) | MSB(MID_E2ATK) | MSB(MID_E2DEC) | MSB(MID_E2SUS) | MSB(MID_E2REL) | MSB(MID_HPEG) | MSB(MID_LPEG) |
    MSB(MID_V1LVL) | MSB(MID_V2LVL) | MSB(MID_NOISE) | MSB(MID_V1SCALE) | MSB(MID_V1WAVE) | MSB(MID_V1PW) |
    MSB(MID_V2SCALE) | MSB(MID_V2WAVE) | MSB(MID_V2PITCH);   /* (§11: the LINE as a voice, VCA / EG 2, MIX's VCOs) */
static int mesh_live(uint32_t id)
{
    const mesh_id_t *m = mesh_id(id);
    if (!m)
        return 0;
    if (id < MID_LINE + MID_MS_N)
        return (int)((mesh_line(id) ? MS_LIVE_L : MS_LIVE_C) >> (id & 0x3Fu) & 1u);
    return m->kind != MK_OWN || id == MID_VOCON || id == MID_HARMON || id == MID_LOOPLEN || id == MID_BRGRID ||
           (id >= MID_SMODE && id <= MID_RRET) || id == MID_GSWEEP || id == MID_LMS || id == MID_LLINE ||
           id == MID_MLEN || id == MID_UNDO || id == MID_CHAIN || id == MID_ORDER || id == MID_INPAIR ||
           id == MID_SLOTA || id == MID_SLOTB || id >= MID_SLA0 || id == MID_MSHARM;   /* (ms_voice.c reads these, the slots mesh_slots.h;
                                                           * UNDO: mesh_ui.c. Not built: DRY) */
}
static void mesh_defaults(void)                            /* the own values to their defaults (a new project) */
{
    uint32_t i;
    for (i = 0; i < MESH_NV; i++) {
        const mesh_id_t *m = mesh_id(i);
        if (m && (mesh_line(i) || m->kind == MK_OWN))
            mesh_v[i] = m->d.def;
    }
    voc_inl = VR_VOX, voc_inr = VR_T2;                     /* (INPUT: IN 1 the voice to both units, IN 2 the LINE) */
    ma_defaults(0), ma_defaults(1);                        /* (the ARP: both lanes') */
}
