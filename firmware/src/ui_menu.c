/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* SLOOP menu (HOME held), in sections as the pages are (2.4): SCREEN (COLOR, ZOOM, KNOB ACCEL (2.7); SMK-37: KNOB
 * LAYOUT, then KNOB ACCEL), LIGHTS (LIGHTS, KEYS, NOTES), AUDIO (LOWCUT, USB AUDIO, USB SERIAL (FELUCCA_CDC builds
 * only), USB RATE (2.7 beta), FILTER RESO (2.7.2)), SMK-37: USB (USB LAYOUT: the stems), SEQ (2.7.1: STEP ADVANCE,
 * DRUM PREVIEW), SMK-37: PLAY (KEY
 * VELOCITY, BEND UP, BEND DOWN, LIMITER), MIDI (TRS MIDI OUT, MODE, CHANNEL, LOCAL), DAW (CC MAP, KNOBS, EDIT MAP,
 * RESET MAP), SYSTEM (2ND CORE (dualcore), HARDWARE CALIBRATION, LEARN CLEAR (2.6), ABOUT). The SMK-37 keeps every
 * row the SLOOP manual lists in its section; its own rows are in PLAY, MIDI and DAW.
 * SELECT goes to the section before / after (stopping at the ends), KNOB 1..4 set the section's settings in order (the knob's colour marks
 * its row), PRESETS moves the cursor; OCT+ steps the cursor's setting round or opens it (CALIBRATION, ABOUT),
 * OCT- closes (from ABOUT: back to the section). */
/* ------------------------------------------------------------ menu --- */
/* (2.7: USB SERIAL only in a build with the serial console, FELUCCA_CDC=1: the FM-1's build has none. SMK-37: four rows a
 * section (K5..K8); a FELUCCA_CDC=1 SMK-37 build, a developer's, has USB SERIAL in AUDIO where USB RATE is) */
#define MI_HAS_RATE !(BOARD_SMK37 && FELUCCA_CDC)
enum { MI_COLOR, MI_ZOOM,
#if BOARD_SMK37
       MI_KLAY,                                    /* SMK-37: SCREEN > KNOB LAYOUT (panel.c knob_enc), the third row as before */
#endif
       MI_ACCEL,
       MI_LIGHTS, MI_KEYS, MI_NOTES,
#if BOARD_SMK37
       MI_SAVER,                                   /* SMK-37: LIGHTS > SCREENSAVER (splash.c cats_idle; kept, smkset) */
#endif
       MI_LOWCUT, MI_USB,
#if FELUCCA_CDC
       MI_SERIAL,
#endif
#if MI_HAS_RATE
       MI_RATE,
#endif
       MI_FRESO,
#if BOARD_SMK37
       MI_LAYOUT,                                  /* SMK-37: USB > USB LAYOUT (usb.c usb_layout; main.c re-plugs USB) */
       MI_SRATE,                                   /* SMK-37: USB > STEM RATE (usb.c stem_rate; main.c re-plugs USB) */
       MI_SFILT,                                   /* SMK-37: USB > STEM FILTER (usb.c stem_light, live) */
       MI_SPAIR,                                   /* SMK-37: USB > STEREO PAIR (fx.c smk_pair: SYNTHS+RET's 5-6; live;
                                                    * harmoniser-spec.md §10c) */
       MI_SLVL,                                    /* SMK-37: STEMS > STEM LEVEL (fx.c stem_lv, live; kept, smkset) */
       MI_SFX,                                     /* SMK-37: PUNCH > STEM FX (smk_tpunch.h stem_fx, live) */
       MI_PFADE,                                   /* SMK-37: PUNCH > FADE (GLO G_FXFADE: as SELECT on the FX page) */
       MI_XFADE,                                   /* SMK-37: PUNCH > XFADE (smk_tpunch.h tp_xfl, live) */
       MI_CURVE,                                   /* SMK-37: PUNCH > CURVE (smk_tpunch.h tp_lin, live) */
       MI_RTRIP, MI_RVAR,                          /* SMK-37: PUNCH 2 > TRIPLETS, VARIATION (BEAT REPEAT, smk_brep.h);
                                                    * kept, smkset (FREEZE DELAY: gone, 2026-11-21) */
#if SMK_UAC_IN_PROBE
       MI_VSETUP, MI_VCARR, MI_VINL, MI_VINR,      /* the vocoder build: SETUP > SETUP, CARRIER, IN L, IN R
                                                    * (smk_vocoder.h; kept, project.c) */
#if SMK_MESH_BUILD
       MI_VPAIR,                                   /* Mesh: INPUT > STEREO PAIR (mesh_v MID_INPAIR: IN 2 follows IN 1) */
       MI_PAIR1, MI_PAIR2, MI_PAIR3,               /* Mesh: PAIRS > 1-2, 3-4, 5-6 (smk_vocoder.h mesh_pair: CUSTOM's
                                                    * sources; AUTO shows what each carries, fx.c mo_now) */
#endif
       MI_VTRL, MI_VTRR,                           /* INPUT > TRIM L, TRIM R, each with its meter (smk_vocoder.h voc_trim,
                                                    * uin_pk; kept, project.c) */
#if !SMK_UAC_PROBE
       MI_UIN,                                     /* INPUT > AUDIO IN (usb.c uin_mode, live; USB's until 2026-11-13, its
                                                    * place now STEREO PAIR's) */
#endif
       MI_VMODE, MI_VLVL, MI_VDRY, MI_VHF,         /* the vocoder build: VOCODER > MODE, LEVEL, DRY, HF (smk_vocoder.h:
                                                    * the audio track, track 3; live, not kept) */
       MI_VCUT, MI_VRES, MI_VVM, MI_VPINK,         /* CARRIER > CUTOFF, RESO (the saws' low-pass), VOICE, NOISE (the
                                                    * VSM201's voice mode, its pink filter); live, not kept */
       MI_VBR, MI_VTHR, MI_VAGC, MI_VMWA,          /* SILENCE > BRIDGE, THRESHOLD (the VSM201's silence bridging), AGC (the
                                                    * carrier's; kept, project.c) */
       MI_VTILT, MI_VCOL, MI_VBLEND, MI_VNORM,     /* BRIDGE TONE > TILT, COLOUR, BLEND, NORMAL (the whole output's: the
                                                    * VSM201's weights; smk_vocoder.h; kept, project.c) */
       MI_VFHQ,                                    /* QUALITY > FULL HQ (smk_vocoder.h voc_fullhq: HQ in FULL too, on a
                                                    * switch until A/B'd; kept, project.c) */
       MI_VEATT, MI_VEREL, MI_VGDEL, MI_VBRM,      /* ENVELOPE > ATTACK, RELEASE (the bands' envelopes), GATE DELAY (the
                                                    * external carrier's gate), BRIDGE MODE (smk_vocoder.h voc_brmode);
                                                    * kept, project.c */
#if SMK_HARM_BUILD                                 /* (Mewcoder: no HARMONY, LANE THIN, LANE RATE) */
       MI_HON, MI_HINT, MI_HNOTE, MI_LMONO,        /* HARMONY > HARMONY (smk_harm.h hm_on: T1 the harmoniser; kept,
                                                    * project.c), INTERVALS (hm_int: FIXED / SCALE; kept),
                                                    * project.c), SUNG NOTE (the tracker's, a readout) */
       MI_LT0, MI_LT1, MI_LT2, MI_LT3,             /* LANE THIN > VOICE, T2, T3, DRUMS (smk_harm.h hm_thin: a lane's voices
                                                    * may fade under load; kept, project.c; harmoniser-spec.md §13u) */
       MI_LR0, MI_LR1, MI_LR2, MI_LR3,             /* LANE RATE > VOICE, T2, T3, DRUMS (hm_lrate: 44.1 / 22K; kept) */
#endif
       MI_PC1, MI_PC2, MI_PC3,                     /* POLY CAP > T1, T2, T3 (hm_pcap: OFF, 1..5 while HARMONY / the VOCODER
                                                    * runs; kept with the project, §13w-2) */
#if SMK_CEM
       MI_FSLOPE, MI_FWARM, MI_FDRIFT,             /* FILTER > SLOPE, WARMTH, DRIFT (smk_cem.h: the CEM / LADDER filter
                                                    * wherever it runs; kept, project.c vocset) */
       MI_TF1, MI_TF2, MI_TF3, MI_TF4,             /* TRACK FILTER > T1, T2, T3, DRUMS: each track's FILTER (bank B) SVF /
                                                    * CEM / LADDER (fx.c tflt; kept) */
#endif
#endif
#endif
       MI_ADV, MI_DPREV,
#if BOARD_SMK37
       MI_FRET,                                    /* SMK-37: SEQ > FLIP RETURN (smk_seqfx.h sq_carry, live) */
       MI_VEL, MI_BUP, MI_BDN, MI_LIMIT,           /* SMK-37: PLAY > KEY VELOCITY (smk_vel.h), BEND UP, BEND DOWN (smk_wheel.h),
                                                    * LIMITER (fx.c lim_classic) */
       MI_TRS, MI_MODE, MI_DCH, MI_LOCAL,          /* SMK-37: MIDI > TRS MIDI OUT (smk_midi_out.h), MODE, CHANNEL, LOCAL
                                                    * (smk_daw.h) */
       MI_DMAP, MI_KREL, MI_DEDIT, MI_DRESET,      /* SMK-37: DAW > CC MAP, KNOBS, EDIT MAP, RESET MAP (ui_daw.c) */
#endif
       MI_CPU1, MI_PANEL, MI_LCLEAR, MI_ABOUT, MI_COUNT };
#if !MI_HAS_RATE
#define MI_RATE 0xFFu                              /* (no row: never an item) */
#endif
#if BOARD_SMK37
enum { CATS_OFF, CATS_ABOUT, CATS_SAVER };            /* (splash.c: the cats while the unit runs) */
#define CATS_IDLE_N 6u
#define CATS_IDLE_DEF 3u                               /* 5 min (the owner) */
static uint8_t cats_idle = CATS_IDLE_DEF;              /* LIGHTS > SCREENSAVER: splash.c CATS_IDLE_MIN's index (smkset) */
static void cats_open(uint32_t why);
#endif
static const char *const MI_NAME[MI_COUNT] = {"COLOR", "ZOOM",
#if BOARD_SMK37
                                              "KNOB LAYOUT",
#endif
                                              "KNOB ACCEL", "LIGHTS", "KEYS", "NOTES",
#if BOARD_SMK37
                                              "SCREENSAVER",
#endif
                                              "SPEAKER LOWCUT", "USB AUDIO",
#if FELUCCA_CDC
                                              "USB SERIAL",
#endif
#if MI_HAS_RATE
                                              "USB RATE",
#endif
                                              "FILTER RESO",
#if BOARD_SMK37
                                              "USB LAYOUT", "STEM RATE", "STEM FILTER", "STEREO PAIR", "STEM LEVEL",
                                              "STEM FX", "FADE", "XFADE", "CURVE", "TRIPLETS", "VARIATION",
#if SMK_UAC_IN_PROBE
#if SMK_MESH_BUILD
                                              "SETUP", "CARRIER", "IN 1", "IN 2", "STEREO PAIR", "PAIR 1-2", "PAIR 3-4",
                                              "PAIR 5-6", "TRIM 1", "TRIM 2",
#else
                                              "SETUP", "CARRIER", "IN L", "IN R", "TRIM L", "TRIM R",
#endif
#if !SMK_UAC_PROBE
                                              "AUDIO IN",
#endif
                                              "MODE", "LEVEL", "DRY", "HF", "CUTOFF", "RESO", "VOICE", "NOISE",
                                              "BRIDGE", "THRESHOLD", "AGC", "MOD WHEEL", "TILT", "COLOUR", "BLEND", "RESPONSE",
                                              "FULL HQ", "ATTACK", "RELEASE", "GATE DELAY", "BRIDGE MODE",
#if SMK_MESH_BUILD
                                              "HARMONY", "INTERVALS", "SUNG NOTE",
                                              "HARM MONO", "HARM THIN", "T2", "T3", "DRUMS", "HARM RATE", "T2", "T3", "DRUMS",
                                              "T1", "T2", "MS POLY",
#else
#if SMK_HARM_BUILD
                                              "HARMONY", "INTERVALS", "SUNG NOTE",
                                              "LANE MONO", "VOICE", "T2", "T3", "DRUMS", "VOICE", "T2", "T3", "DRUMS",
#endif
                                              "T1", "T2", "T3",
#endif
#if SMK_CEM
                                              "SLOPE", "WARMTH", "DRIFT", "T1", "T2", "T3", "DRUMS",
#endif
#endif
#endif
                                              "STEP ADVANCE", "DRUM PREVIEW",
#if BOARD_SMK37
                                              "FLIP RETURN", "KEY VELOCITY", "BEND UP", "BEND DOWN", "LIMITER", "TRS MIDI OUT",
                                              "MODE", "CHANNEL", "LOCAL", "CC MAP", "KNOBS", "EDIT MAP", "RESET MAP",
#endif
                                              "2ND CORE", "HARDWARE CALIBRATION", "MIDI LEARN CLEAR", "ABOUT"};
#define MI_SYS0 MI_CPU1
#if BOARD_SMK37
#if SMK_CEM                                       /* (the filter build: FILTER, TRACK FILTER after POLY CAP) */
#define MS_FILT_E MS_FILT, MS_TFILT,
#define MS_FILT_N "FILTER", "TRACK FILTER",
#define MS_FILT_F MI_FSLOPE, MI_TF1,
#define MI_AFTER_PC MI_FSLOPE
#else
#define MS_FILT_E
#define MS_FILT_N
#define MS_FILT_F
#define MI_AFTER_PC MI_ADV
#endif
#if SMK_CEM
#define SMK_CEM_ROWS_OK (MI_TF1 - MI_FSLOPE <= 4 && MI_ADV - MI_TF1 <= 4)
#else
#define SMK_CEM_ROWS_OK 1
#endif
#if SMK_MESH_BUILD
/* Mewcoder Mesh (mesh-ui-spec.md §7): its own sections and rows (no DAW, drums, SLOOP lanes, CEM / TRACK FILTER, STEREO
 * PAIR). A row is a position: MI_AT(p) the item there, ui.menu_sel a position; the rows that come with later builds
 * (MODE, MS, SLOTS, FX) join then */
/* build 3 (mesh-audit.md §3, §8): no row locks another or repeats a pad / page. Gone: SETUP (fixed: the units' tracks
 * only), VOCODER > MODE and HARMONY > HARMONY (pads 5 and 6), CARRIER (the MS voice and its pages), the old POLY CAP and
 * LANE sections, LIMITER (HARMONY overrode CLASSIC: Mesh is always SOFT) */
/* Mesh state the rows read (ms_voice.c, after mesh_id.h: its table names the MI_ rows, so it comes after this file) */
enum { MF_VOCON, MF_HARMON, MF_CHAIN, MF_ORDER, MF_INPAIR };
static int mesh_fl(uint32_t f);
static void mesh_fl_set(uint32_t f, int v);
static const uint8_t MESH_ROWS[] = {
    MI_COLOR, MI_ZOOM, MI_KLAY, MI_ACCEL,                        /* SCREEN */
    MI_LIGHTS, MI_KEYS, MI_NOTES, MI_SAVER,                      /* LIGHTS */
    MI_LOWCUT, MI_USB,                                           /* AUDIO */
#if FELUCCA_CDC
    MI_SERIAL,
#endif
    MI_VINL, MI_VINR, MI_VPAIR,                                  /* INPUT */
#if !SMK_UAC_PROBE
    MI_UIN,
#endif
    MI_VTRL, MI_VTRR,                                            /* TRIM */
    MI_LAYOUT, MI_SRATE, MI_SFILT, MI_SLVL,                      /* USB */
    MI_PAIR1, MI_PAIR2, MI_PAIR3,                                /* PAIRS (§11.6) */
    MI_PC3, MI_LT0, MI_LR0, MI_LMONO,                            /* MODE: what a chained mode may trade (CPU) */
    MI_VLVL, MI_VDRY, MI_VHF, MI_VFHQ,                           /* VOCODER */
    MI_VBR, MI_VTHR, MI_VAGC, MI_VMWA,                           /* SILENCE */
    MI_VTILT, MI_VCOL, MI_VBLEND, MI_VNORM,                      /* BRIDGE TONE */
    MI_VEATT, MI_VEREL, MI_VGDEL, MI_VBRM,                       /* ENVELOPE */
    MI_HINT, MI_HNOTE,                                           /* HARMONY */
    MI_SFX, MI_PFADE, MI_XFADE, MI_CURVE,                        /* PUNCH */
    MI_RTRIP, MI_RVAR,                                           /* PUNCH 2 */
    MI_ADV, MI_FRET,                                             /* SEQ */
    MI_VEL, MI_BUP, MI_BDN,                                      /* PLAY */
    MI_TRS,                                                      /* MIDI */
    MI_CPU1, MI_PANEL, MI_LCLEAR, MI_ABOUT};                     /* SYSTEM */
#define MI_NPOS ((uint32_t)sizeof MESH_ROWS)
#define MI_AT(p) ((uint32_t)MESH_ROWS[(p) % MI_NPOS])
enum { MS_SCREEN, MS_LIGHTS, MS_AUDIO, MS_INPUT, MS_TRIM, MS_USB, MS_PAIRS, MS_MODE, MS_VOC, MS_SIL, MS_TONE, MS_ENV,
       MS_HARM, MS_PUNCH, MS_PUNCH2, MS_SEQ, MS_PLAY, MS_MIDI, MS_SYSTEM, MS_COUNT };
static const char *const MS_NAME[MS_COUNT] = {"SCREEN", "LIGHTS", "AUDIO", "INPUT", "TRIM", "USB", "PAIRS", "MODE", "VOCODER",
                                              "SILENCE", "BRIDGE TONE", "ENVELOPE", "HARMONY", "PUNCH", "PUNCH 2", "SEQ",
                                              "PLAY", "MIDI", "SYSTEM"};
#define MP_A (8u)
#define MP_I (MP_A + 2u + (uint32_t)(FELUCCA_CDC != 0))
#define MP_T (MP_I + 3u + (uint32_t)!SMK_UAC_PROBE)
#define MP_U (MP_T + 2u)
#define MP_M (MP_U + 7u)                                /* (after USB's 4 and PAIRS' 3) */
static const uint8_t MS_FIRST[MS_COUNT + 1] = {0, 4, MP_A, MP_I, MP_T, MP_U, MP_U + 4u, MP_M, MP_M + 4u, MP_M + 8u,
                                               MP_M + 12u, MP_M + 16u, MP_M + 20u, MP_M + 22u, MP_M + 26u, MP_M + 28u,
                                               MP_M + 30u, MP_M + 33u, MP_M + 34u, MP_M + 38u};
_Static_assert(MP_M + 38u == sizeof MESH_ROWS, "MESH_ROWS: the sections' rows");
#define MI_VOC0 MI_VSETUP
#elif SMK_UAC_IN_PROBE && !SMK_HARM_BUILD           /* Mewcoder: POLY CAP after ENVELOPE */
enum { MS_SCREEN, MS_LIGHTS, MS_AUDIO, MS_USB, MS_STEMS, MS_PUNCH, MS_PUNCH2, MS_SETUP, MS_INPUT, MS_VOC, MS_CARR, MS_SIL, MS_TONE, MS_QUAL,
       MS_ENV, MS_PCAP, MS_FILT_E MS_SEQ, MS_PLAY, MS_MIDI, MS_DAW, MS_SYSTEM, MS_COUNT };
static const char *const MS_NAME[MS_COUNT] = {"SCREEN", "LIGHTS", "AUDIO", "USB", "STEMS", "PUNCH", "PUNCH 2", "SETUP", "INPUT", "VOCODER",
                                              "CARRIER", "SILENCE", "BRIDGE TONE", "QUALITY", "ENVELOPE", "POLY CAP", MS_FILT_N
                                              "SEQ", "PLAY", "MIDI", "DAW", "SYSTEM"};
static const uint8_t MS_FIRST[MS_COUNT + 1] = {MI_COLOR, MI_LIGHTS, MI_LOWCUT, MI_LAYOUT, MI_SLVL, MI_SFX, MI_RTRIP, MI_VSETUP, MI_VTRL,
                                               MI_VMODE, MI_VCUT, MI_VBR, MI_VTILT, MI_VFHQ, MI_VEATT, MI_PC1, MS_FILT_F MI_ADV,
                                               MI_VEL, MI_TRS,
                                               MI_DMAP, MI_SYS0, MI_COUNT};
#define MI_VOC0 MI_VSETUP
#elif SMK_UAC_IN_PROBE
enum { MS_SCREEN, MS_LIGHTS, MS_AUDIO, MS_USB, MS_STEMS, MS_PUNCH, MS_PUNCH2, MS_SETUP, MS_INPUT, MS_VOC, MS_CARR, MS_SIL, MS_TONE, MS_QUAL,
       MS_ENV, MS_HARM, MS_LTHIN, MS_LRATE, MS_PCAP, MS_FILT_E MS_SEQ, MS_PLAY, MS_MIDI, MS_DAW, MS_SYSTEM, MS_COUNT };
static const char *const MS_NAME[MS_COUNT] = {"SCREEN", "LIGHTS", "AUDIO", "USB", "STEMS", "PUNCH", "PUNCH 2", "SETUP", "INPUT", "VOCODER",
                                              "CARRIER", "SILENCE", "BRIDGE TONE", "QUALITY", "ENVELOPE", "HARMONY", "LANE THIN",
                                              "LANE RATE", "POLY CAP", MS_FILT_N "SEQ", "PLAY", "MIDI",
                                              "DAW", "SYSTEM"};
static const uint8_t MS_FIRST[MS_COUNT + 1] = {MI_COLOR, MI_LIGHTS, MI_LOWCUT, MI_LAYOUT, MI_SLVL, MI_SFX, MI_RTRIP, MI_VSETUP, MI_VTRL,
                                               MI_VMODE, MI_VCUT, MI_VBR, MI_VTILT, MI_VFHQ, MI_VEATT, MI_HON, MI_LT0, MI_LR0, MI_PC1, MS_FILT_F MI_ADV,
                                               MI_VEL, MI_TRS,
                                               MI_DMAP, MI_SYS0, MI_COUNT};
#define MI_VOC0 MI_VSETUP
#else
enum { MS_SCREEN, MS_LIGHTS, MS_AUDIO, MS_USB, MS_STEMS, MS_PUNCH, MS_PUNCH2, MS_SEQ, MS_PLAY, MS_MIDI, MS_DAW, MS_SYSTEM, MS_COUNT };
static const char *const MS_NAME[MS_COUNT] = {"SCREEN", "LIGHTS", "AUDIO", "USB", "STEMS", "PUNCH", "PUNCH 2", "SEQ", "PLAY", "MIDI", "DAW",
                                              "SYSTEM"};
static const uint8_t MS_FIRST[MS_COUNT + 1] = {MI_COLOR, MI_LIGHTS, MI_LOWCUT, MI_LAYOUT, MI_SLVL, MI_SFX, MI_RTRIP, MI_ADV, MI_VEL, MI_TRS,
                                               MI_DMAP, MI_SYS0, MI_COUNT};
#define MI_VOC0 MI_ADV
#endif
#if !SMK_MESH_BUILD                               /* (Mesh: MESH_ROWS' sections, asserted there) */
_Static_assert(MI_LIGHTS - MI_COLOR <= 4 && MI_LAYOUT - MI_LOWCUT <= 4 && MI_SLVL - MI_LAYOUT <= 4 && MI_SFX - MI_SLVL <= 4 &&
               MI_RTRIP - MI_SFX <= 4 &&
               MI_VOC0 - MI_RTRIP <= 4 &&
#if SMK_UAC_IN_PROBE && !SMK_HARM_BUILD
               MI_VTRL - MI_VOC0 <= 4 && MI_VMODE - MI_VTRL <= 4 && MI_VCUT - MI_VMODE <= 4 && MI_VBR - MI_VCUT <= 4 && MI_VTILT - MI_VBR <= 4 && MI_VFHQ - MI_VTILT <= 4 && MI_VEATT - MI_VFHQ <= 4 && MI_PC1 - MI_VEATT <= 4 && MI_AFTER_PC - MI_PC1 <= 4 && SMK_CEM_ROWS_OK &&
#elif SMK_UAC_IN_PROBE
               MI_VTRL - MI_VOC0 <= 4 && MI_VMODE - MI_VTRL <= 4 && MI_VCUT - MI_VMODE <= 4 && MI_VBR - MI_VCUT <= 4 && MI_VTILT - MI_VBR <= 4 && MI_VFHQ - MI_VTILT <= 4 && MI_VEATT - MI_VFHQ <= 4 && MI_HON - MI_VEATT <= 4 && MI_LT0 - MI_HON <= 4 && MI_LR0 - MI_LT0 <= 4 && MI_PC1 - MI_LR0 <= 4 && MI_AFTER_PC - MI_PC1 <= 4 && SMK_CEM_ROWS_OK &&
#else
               MI_ADV - MI_VOC0 <= 4 &&
#endif
               MI_VEL - MI_ADV <= 4 &&
               MI_TRS - MI_VEL <= 4 &&
               MI_DMAP - MI_TRS <= 4 && MI_SYS0 - MI_DMAP <= 4 && MI_COUNT - MI_SYS0 <= 4,
               "SMK-37: four rows a section (K5..K8)");
#endif
#define MS_GAP 10                                  /* (eight tabs: those around this one that fit, menu_tabs) */
#else
enum { MS_SCREEN, MS_LIGHTS, MS_AUDIO, MS_SEQ, MS_SYSTEM, MS_COUNT };   /* (2.7.1: SEQ) */
static const char *const MS_NAME[MS_COUNT] = {"SCREEN", "LIGHTS", "AUDIO", "SEQ", "SYSTEM"};   /* (AUDIO: and USB) */
static const uint8_t MS_FIRST[MS_COUNT + 1] = {MI_COLOR, MI_LIGHTS, MI_LOWCUT, MI_ADV, MI_CPU1, MI_COUNT};   /* rows of each */
#define MS_GAP 6                                   /* (2.7.1: five sections: 6, the last ends at 236) */
#endif

#ifndef MI_AT
#define MI_NPOS MI_COUNT                           /* (the builds but Mesh: a row's position is its item) */
#define MI_AT(p) (p)
#endif
UI_SMALL static int mi_cpu1_have(void)                      /* the second core is running (cpu1.c; the host tests have no cpu1.c) */
{
#if FELUCCA_CPU1
    return cpu1_state == CPU1_OK;
#else
    return 0;
#endif
}
static const char *const LIGHTS_NAME[LIGHTS_N] = {"OFF", "LOW", "MID", "HIGH"};   /* every button lit, the labels readable */
static const char *const KEYS_NAME[KEYS_N] = {"OFF", "C KEYS", "WHITE KEYS", "ALL KEYS"};      /* keys lit too, at the LIGHTS level */
#define MI_Y0 26                                   /* the first row, under the section tabs */
#if BOARD_SMK37
#define MI_ARM_RESET 0xD5u                         /* ui.arm: RESET MAP armed (OCT+ again; ui_daw.c the rest) */
#endif
#if SMK_MESH_BUILD
#define MI_DY 48                                   /* (Mesh: Roboto's large type sits lower; the fourth row's value
                                                    * inside the screen) */
#else
#define MI_DY 50                                   /* a row: the label, the value in large type */
#endif

UI_SMALL static uint32_t mi_sec(uint32_t i)                 /* the section of item i */
{
    uint32_t k = 0;
    while (k + 1u < MS_COUNT && i >= MS_FIRST[k + 1u])
        k++;
    return k;
}
UI_SMALL static uint32_t mi_row(uint32_t i) { return i - MS_FIRST[mi_sec(i)]; }   /* its row: KNOB 1 + row sets it */

#if BOARD_SMK37
/* USB LAYOUT (usb.c UL_*): the names as the menu shows them, the layouts this build makes and the knob's step
 * through them */
#if SMK_MESH_BUILD
static const char *const UL_MENU_NAME[UL_N] = {"STEREO", "WET/DRY/FX", "WET/DRY/SYN", "PER UNIT"};   /* (item 11) */
#else
static const char *const UL_MENU_NAME[UL_N] = {"STEREO", "DRUMS+RET", "SYNTHS+RET", "ALL DRY"};
#endif
static int replug_pending(void);                   /* (main.c: a new layout or rate is about to be plugged) */
/* the guide under STEM RATE and STEM FILTER (two short lines beside the value): what each choice costs */
#if SMK_UAC_IN_PROBE
/* SETUP > CARRIER as shown: EXT L / EXT R (3, 4) when IN L / IN R is CARRIER, else the saws' choice (0 .. 2) */
UI_SMALL static uint32_t mi_carr_now(void)
{
    return voc_inl % VR_N == VR_CARR ? 3u : voc_inr % VR_N == VR_CARR ? 4u : voc_saws % VCS_N;
}
#endif
#if BOARD_SMK37
#ifndef SMK_PAIR_STATE                                  /* (fx.c's STEREO PAIR; a host test of this file alone) */
#define SP_RET 0u
#define SP_DRUMS 1u
#define SP_T1 2u
#define SP_N 5u
static uint8_t smk_pair;
#define SMK_PAIR_STATE 1
#endif
#endif
UI_SMALL static const char *mi_guide(uint32_t i, uint32_t line)
{
    static const char *const G[4][2] = {{"RESAMPLED ON", "THE KEYBOARD"}, {"LIGHTEST:", "PC CONVERTS"},
                                        {"CLEANEST", "TOP END"}, {"1/3 LESS CPU", "BUSY PATTERNS"}};
    if (i == MI_SRATE)
        return stem_rate & 2u ? (line ? "HUB SAFE" : "16 BIT:") : G[stem_rate & 1u][line & 1u];
    if (i == MI_SFILT)
        return stem_rate & 1u ? (line ? "AT 44.1 KHZ" : "NOT USED") : G[2u + (stem_light & 1u)][line & 1u];
#if SMK_UAC_IN_PROBE
    if (i == MI_VCARR) {                                /* (2 SAWS: where it fits) */
        uint32_t v = mi_carr_now(), su = voc_setup % VSU_N;
        if (v == 2u && su == VSU_FULL)
            return line ? "NOT IN FULL" : "NEEDS A SETUP";
        if (v == 2u && su == VSU_SYNTH)
            return line ? "CPU TIGHT" : "VOC + SYNTH:";
        if (v == 0u)
            return line ? "IN VOC ALONE" : "TWO SAWS";
        return "";
    }
#if SMK_CEM
    if (i == MI_TF1 && hm_on)                           /* (T1 the harmoniser: no FILTER) */
        return line ? "NO FILTER" : "HARMONY ON:";
#endif
    if (i == MI_VMODE && hm_on)                         /* (HARMONY on: the vocoder off) */
        return line ? "HARMONY ON" : "LOCKED:";
#ifdef SMK_HARM
    if (i == MI_LIMIT && hm_on && lim_classic)          /* (fx.c LIM_CLS: CLASSIC back when HARMONY goes off) */
        return line ? "HARMONY ON" : "SOFT WHILE";
#endif
    if (i == MI_SPAIR) {                                /* (SYNTHS+RET only; the return mono where the source was) */
        static const char *const CH[SP_N] = {"", "ON CH 4", "ON CH 1", "ON CH 2", "ON CH 3"};
        if (usb_layout != UL_SYNTHS)
            return line ? "SYNTHS+RET" : "NEEDS";
        return smk_pair % SP_N ? (line ? CH[smk_pair % SP_N] : "RET MONO") : (line ? "ON 5-6" : "EFFECTS");
    }
#if SMK_MESH_BUILD
    if (i == MI_VINL || i == MI_VINR) {                 /* (where it goes now: every value works, a unit off just waits;
                                                         * eleven characters a line beside the large value) */
        uint32_t r = (i == MI_VINL ? voc_inl : voc_inr) % VR_N;
        int von = mesh_fl(MF_VOCON) != 0, hon = mesh_fl(MF_HARMON) != 0;
        if (i == MI_VINR && mesh_fl(MF_INPAIR))
            return line ? "AS IN 1" : "STEREO:";
        {                                               /* (two inputs to one unit: it hears them mixed; item 16) */
            uint32_t sh = mesh_dest(voc_inl) & mesh_dest(voc_inr);
            if (sh)
                return line ? "IN 1 + IN 2" : sh == 3u ? "BOTH HEAR" : sh & 1u ? "VOC HEARS" : sh & 2u ? "HARM HEARS"
                                                                                                  : sh & 4u ? "LINE HEARS" : "MS HEARS";
        }
        if (r == VR_VOX)
            return !line ? "VOICE TO" : von && hon ? (mesh_fl(MF_CHAIN) ? "BOTH UNITS" : mesh_fl(MF_ORDER) ? "HARM, CHAIN"
                                                                                                         : "VOC, CHAIN")
                                      : hon ? "HARMONISER" : "VOCODER";
        if (r == VR_T3)
            return !line ? "VOICE TO" : von ? "VOCODER" : "VOC IS OFF";
        if (r == VR_HARM)
            return !line ? "VOICE TO" : hon ? "HARMONISER" : "HARM IS OFF";
        if (r == VR_T2)
            return line ? "MS FILTERS" : "THROUGH";
        if (r == VR_MSX)
            return line ? "THE MS VOICE" : "INSIDE";
        if (r == VR_CARR)
            return line ? "CARRIER" : "EXTERNAL";
        return "";
    }
    if (i == MI_PAIR1 || i == MI_PAIR2 || i == MI_PAIR3)   /* (what moves them: AUTO's units, CUSTOM's knob) */
        return usb_layout != UL_DRY ? (line ? "A LAYOUT'S" : "FIXED IN") : mesh_pcust ? (line ? "YOUR CHOICE" : "CUSTOM:")
                                                                                       : (line ? "FOLLOWS UNITS" : "AUTO:");
    if (i == MI_VPAIR)
        return mesh_fl(MF_INPAIR) ? (line ? "ONE SOURCE" : "IN 1 + IN 2") : (line ? "ON ITS OWN" : "EACH INPUT");
#endif
    if (i == MI_VINL || i == MI_VINR) {                 /* (what the route needs or does) */
        uint32_t r = (i == MI_VINL ? voc_inl : voc_inr) % VR_N;
        if (r == VR_HARM)
            return hm_on ? (line ? "HARMONISER" : "TO THE") : (line ? "HARMONY ON" : "NEEDS");   /* (13 characters
                                                         * at most beside HARMONY: "THE HARMONISER" ran off the screen) */
        if (r == VR_T1 && hm_on)
            return line ? "HARMONY ON" : "T1 IS";
#if !SMK_CEM                                            /* (the filter build: a route overrides the synth, any SETUP) */
        if ((r == VR_T1 || r == VR_T2) && !(VSU_SKIP(voc_setup % VSU_N) >> (r - VR_T1) & 1u))
            return line ? (r == VR_T1 ? "T1 OFF" : "T2 OFF") : "NEEDS A SETUP";
#endif
        if (r == VR_CARR)
            return hm_on ? (line ? "HARMONY ON" : "VOCODER OFF:") : (line ? "GATE IT" : "T3 NOTES");
        if (r == VR_T1 || r == VR_T2)
            return line ? "ITS CHAIN" : (SMK_CEM ? "SYNTH OFF:" : "AUDIO THROUGH");   /* (the filter build: the track's
                                                         * synth set aside, the input through its chain) */
        if (r == VR_T3 && hm_on)
            return line ? "ITS LANE" : "T3 AUDIO:";      /* (HARMONY: T3 an audio track, harmonised on its own lane) */
        if (r == VR_T3)                                 /* (the owner, 2026-11-12: TRACK 3 read as the vocoder only; it
                                                         * is T3's input, dry through its chain in MODE AUDIO) */
            return voc_mode % VM_N == VM_SAW ? (line ? "ITS VOICE" : "T3 VOCODER:") : (line ? "DRY, ITS FX" : "T3 AUDIO:");
        return "";
    }
#endif
    return 0;
}
#if SMK_MESH_BUILD
static int ul_offered(uint32_t l) { return l < UL_N; }   /* (Mesh, item 11: its own three, UL_MENU_NAME) */
#else
static int ul_offered(uint32_t l) { return l < UL_N; }
#endif
UI_SMALL static uint32_t ul_step(uint32_t l, int32_t s)
{
    uint32_t k, n = l % UL_N;
    for (k = 0; k < UL_N; k++) {
        uint32_t m = s > 0 ? n + 1u : s < 0 ? n + UL_N - 1u : n + 1u;   /* (OCT+: round) */
        if (s > 0 && m >= UL_N)
            return l;                                   /* (the knob stops at the ends) */
        if (s < 0 && n == 0u)
            return l;
        n = m % UL_N;
        if (ul_offered(n))
            return n;
    }
    return l;
}
#endif
/* item i's value as shown, and its colour */
UI_SMALL static const char *mi_value(uint32_t i, uint16_t *c)
{
    *c = C_HI;
    switch (i) {
    case MI_COLOR:                                    /* (2.7) your theme, by its name */
        if (theme_shown()) {
            static char b[9];
            uint32_t k;
            for (k = 0; k < 8u && theme.name[k]; k++)
                b[k] = theme.name[k];
            b[k] = 0;
            return k ? b : "MY THEME";
        }
        return PALETTES[settings.palette % NPALETTES].name;
    case MI_ZOOM: return settings.zoom ? "ON" : "OFF";
    case MI_ACCEL: return knob_accel_off ? "OFF" : "ON";   /* (2.7) the knobs speed up with a fast turn */
    case MI_ADV: return step_adv_off ? "OFF" : "ON";      /* (2.7.1) the STEP page's cursor moves on when the keys are let go */
    case MI_DPREV: return drum_preview ? "ON" : "OFF";     /* (2.7.1) a drum sound picked with a knob is heard */
    case MI_LIGHTS: return LIGHTS_NAME[lights_lvl % LIGHTS_N];
    case MI_KEYS:
        *c = lights_lvl ? C_HI : C_DIM;               /* (needs LIGHTS) */
        return KEYS_NAME[lights_keys % KEYS_N];
    case MI_NOTES: return lights_notes ? "ON" : "OFF";
#if BOARD_SMK37
    case MI_SAVER: {                                  /* the cats after this long untouched, stopped */
        static const char *const N[CATS_IDLE_N] = {"OFF", "1 MIN", "2 MIN", "5 MIN", "10 MIN", "30 MIN"};
        return N[cats_idle % CATS_IDLE_N];
    }
#endif
    case MI_LOWCUT: return settings.lowcut ? "ON" : "OFF";
    case MI_USB: return usb_full ? "FULL" : "MASTER";
#if FELUCCA_CDC
    case MI_SERIAL: return usb_serial ? "ON" : "OFF";
#endif
    case MI_RATE: {                                   /* (2.7 beta) the rates the USB audio input offers (usb.c) */
        static const char *const R[3] = {"AUTO", "44.1 KHZ", "48 KHZ"};
        return R[usb_rate % 3u];
    }
    case MI_FRESO: {                                  /* (2.7.2) the track filter's resonance, 0 (clean) .. 10 (fx.c) */
        static char b[4];
        if (!flt_reso) {
            *c = C_DIM;
            return "OFF";
        }
        fmt_int(b, flt_reso > 10u ? 10 : flt_reso);
        return b;
    }
    case MI_CPU1:                                     /* the render on both cores (fx.c); live, the sound is the same */
        *c = mi_cpu1_have() ? C_HI : C_DIM;
        return cpu1_off ? "OFF" : "ON";
#if BOARD_SMK37
    case MI_VEL: return VEL_NAME[vel_mode % VEL_N];
    case MI_TRS:
        if (trs_out && smo.dead) {                    /* (the UART never finished a byte: OCT+ tries again) */
            *c = C_AMB;
            return "NOT SENDING";
        }
        return trs_out ? "ON" : "OFF";
    case MI_KLAY: return knob_layout ? "SMK" : "FM-1";
    case MI_MODE: return daw_on ? "DAW" : "SYNTH";
    case MI_DCH: {
        static char b[4];
        fmt_int(b, daw_ch);
        return b;
    }
    case MI_LOCAL:
        *c = daw_on ? C_HI : C_DIM;                   /* (DAW mode only) */
        return daw_local ? "ON" : "OFF";
    case MI_DMAP: return daw_user ? "USER" : "DEFAULT";
    case MI_KREL: return daw_rel ? "RELATIVE" : "ABSOLUTE";
    case MI_DRESET: {                                 /* the USER map's entries not as DEFAULT; OCT+ twice resets it */
        static char b[16];
        uint32_t n = daw_user_changed();
        if (ui.arm == MI_ARM_RESET && ui.arm_t) {
            *c = C_AMB;
            return "OCT+ AGAIN";
        }
        if (!n) {
            *c = C_DIM;
            return "NONE CHANGED";
        }
        fmt_int(b, (int32_t)n);
        str_cpy(b + str_len(b), " CHANGED", 9);
        return b;
    }
    case MI_LIMIT:
#ifdef SMK_HARM
        if (lim_classic && hm_on) {                   /* HARMONY forces SOFT (fx.c LIM_CLS; harmoniser-spec.md §13d):
                                                       * amber, CLASSIC kept for when HARMONY goes off */
            *c = C_AMB;
            return "SOFT";
        }
#endif
        return lim_classic ? "CLASSIC" : "SOFT";
#if SMK_MESH_BUILD
    case MI_LAYOUT: return usb_layout % UL_N == UL_DRY ? (mesh_pcust ? "CUSTOM" : "AUTO") : UL_MENU_NAME[usb_layout % UL_N];
#else
    case MI_LAYOUT: return UL_MENU_NAME[usb_layout % UL_N];   /* (usb.c: at the next start) */
#endif
    case MI_SFX: {                                    /* the stems' effects: the SLICER's STUT, or the punch-ins */
#if SMK_MESH_BUILD
        static const char *const N[SFX_N] = {"OFF", "PUNCH", "PUNCH HQ"};   /* (item 11: the pairs' rings) */
#else
        static const char *const N[SFX_N] = {"SLICER", "PUNCH", "PUNCH HQ"};
#endif
        *c = usb_layout_now() ? C_HI : C_DIM;          /* (STEREO: no stems, no effect) */
        return N[stem_fx % SFX_N];
    }
    case MI_PFADE: {                                  /* the punch-ins' fade (0 the shortest .. 15) */
        static char b[4];
        fmt_int(b, song.g[G_FXFADE]);
        return b;
    }
    case MI_XFADE: {                                  /* the stems' shortest stitch (dim without STEM FX) */
        static const char *const N[TPX_N] = {"2.9 MS", "1.5 MS", "5.8 MS"};
        *c = usb_layout_now() && stem_fx ? C_HI : C_DIM;
        return N[tp_xfl % TPX_N];
    }
    case MI_CURVE:
        *c = usb_layout_now() && stem_fx ? C_HI : C_DIM;
        return tp_lin ? "LINEAR" : "EQUAL";
    case MI_SLVL: {                                   /* the stems' level: the stereo mix's full scale on a stem */
        static const char *const N[STLV_N] = {"-18 DB", "-12 DB", "-6 DB"};
        *c = usb_layout_now() ? C_HI : C_DIM;
        return N[stem_lv % STLV_N];
    }
    case MI_RTRIP:                                    /* BEAT REPEAT's GRID with the triplets (Ableton's NO TRIPLETS) */
        return br_trip ? "ON" : "OFF";
    case MI_RVAR: {                                   /* each repeat's GRID at random around it, 0 .. 10 */
        static char b[4];
        fmt_int(b, br_var);
        return b;
    }

#if SMK_UAC_IN_PROBE
    case MI_VCARR: {                                  /* the carrier: the saws, or a channel (dim: not vocoding; 2 SAWS
                                                       * in FULL: amber, one plays) */
        static const char *const N[5] = {"AUTO", "1 SAW", "2 SAWS", "EXT L", "EXT R"};
        uint32_t v = mi_carr_now();
        *c = !(VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW) ? C_DIM : v == 2u && voc_setup % VSU_N == VSU_FULL ? C_AMB : C_HI;
        return N[v];
    }
    case MI_VEATT: {                                  /* the bands' envelopes' attack (dim: not vocoding) */
        static const char *const N[VOC_EATT_N] = {"3 MS", "5 MS", "8 MS", "12 MS", "20 MS", "30 MS"};
        *c = VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW ? C_HI : C_DIM;
        return N[voc_eatt % VOC_EATT_N];
    }
    case MI_VEREL: {                                  /* .. their release */
        static const char *const N[VOC_EREL_N] = {"8 MS", "15 MS", "25 MS", "40 MS", "60 MS", "100 MS"};
        *c = VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW ? C_HI : C_DIM;
        return N[voc_erel % VOC_EREL_N];
    }
    case MI_VSETUP: {                                 /* the tracks beside the audio track, and HQ (dim: AUDIO IN off) */
        static const char *const N[VSU_N] = {"FULL", "VOC + DRUMS", "VOC + SYNTH", "VOC ALONE"};
        static const char *const NH[VSU_N] = {"FULL", "NO SYNTH", "NO DRUMS", "INPUTS ONLY"};   /* (HARMONY on: no
                                                       * vocoder; the same four settings, harmoniser-spec.md §10a-2) */
        *c = VOC_AUDIO_ON ? C_HI : C_DIM;
        return (hm_on ? NH : N)[voc_setup % VSU_N];
    }
#if SMK_MESH_BUILD
    case MI_VINL:                                     /* each input's route (dim: AUDIO IN off; IN 2 paired) */
    case MI_VINR: {
        static const char *const N[VR_N] = {"VOC", "CARRIER", "-", "LINE", "OFF", "HARM", "BOTH", "MS"};   /* (the voice to ..: the guide) */
        uint32_t r = (i == MI_VINL ? voc_inl : voc_inr) % VR_N;
        *c = !VOC_AUDIO_ON || (i == MI_VINR && mesh_fl(MF_INPAIR)) ? C_DIM : C_HI;
        return N[r];
    }
    case MI_PAIR1:                                    /* a pair's source: CUSTOM's (lit), else what it carries now (dim) */
    case MI_PAIR2:
    case MI_PAIR3: {
        uint32_t p = i - MI_PAIR1;
        *c = usb_layout == UL_DRY && mesh_pcust ? C_HI : C_DIM;
        return NM_PSRC[mesh_pair_now(p)];
    }
    case MI_VPAIR:
        *c = VOC_AUDIO_ON ? C_HI : C_DIM;
        return mesh_fl(MF_INPAIR) ? "ON" : "OFF";
#else
    case MI_VINL:                                     /* each USB channel's destination (dim: AUDIO IN off; a track
                                                       * the SETUP leaves on: amber, not used) */
    case MI_VINR: {
        static const char *const N[VR_N] = {"TRACK 3", "CARRIER", "T1", "T2", "OFF",
#if SMK_HARM_BUILD
                                            "HARMONY"
#endif
        };
        uint32_t r = (i == MI_VINL ? voc_inl : voc_inr) % VR_N;
        *c = !VOC_AUDIO_ON ? C_DIM : (!SMK_CEM && (r == VR_T1 || r == VR_T2) && !(VSU_SKIP(voc_setup % VSU_N) >> (r - VR_T1) & 1u)) ||
                                         (r == VR_T1 && hm_on) || (r == VR_HARM && !hm_on) || (r == VR_CARR && hm_on)
                                         ? C_AMB : C_HI;
        return N[r];
    }
#endif
    case MI_VTRL:                                     /* each side's level before its route, -18 .. +6 dB (dim: AUDIO
                                                       * IN off) */
    case MI_VTRR: {
        static char b[8];
        int32_t db = (int32_t)(voc_trim[i == MI_VTRR] % VOC_TRIM_N) - (int32_t)VOC_TRIM_0;
        *c = VOC_AUDIO_ON ? C_HI : C_DIM;
        b[0] = db > 0 ? '+' : db < 0 ? '-' : 0;
        fmt_int(b + (db != 0), db < 0 ? -db : db);
        str_cpy(b + str_len(b), " DB", 4);
        return b;
    }
    case MI_VFHQ:                                     /* HQ in FULL (dim: another SETUP, already HQ, or the vocoder off) */
        *c = VOC_AUDIO_ON && voc_setup % VSU_N == VSU_FULL ? C_HI : C_DIM;
        return voc_fullhq ? "HQ" : "OFF";
    case MI_VBRM:                                     /* FIXED, FOLLOW (dim: no bridging: the same) */
        *c = VOC_AUDIO_ON && voc_bridge ? C_HI : C_DIM;
        return voc_brmode ? "FOLLOW" : "FIXED";
#if SMK_HARM_BUILD
    case MI_HON:                                      /* track 1 the harmoniser, or a synth */
        *c = C_HI;
        return hm_on ? "ON: T1" : "OFF";
    case MI_HINT:                                     /* the keys: fixed intervals from C4, or from the sung note in the
                                                       * song's key (dim: HARMONY off) */
        *c = hm_on ? C_HI : C_DIM;
        return hm_int ? "SCALE" : "FIXED";
#endif
#if SMK_CEM
    case MI_FSLOPE:                                   /* the CEM / LADDER low-pass: four stages, or two */
        *c = C_HI;
        return cem_slope ? "12 DB" : "24 DB";
    case MI_FWARM:                                    /* 0 .. 100: odd harmonics (0, buzzy) .. even (100, thick) */
    case MI_FDRIFT: {                                 /* 0 .. 100 (0 OFF): each voice's pitch and cutoff wander */
        static char b[6];
        uint32_t v = i == MI_FWARM ? cem_warm : cem_drift;
        *c = C_HI;
        if (i == MI_FDRIFT && !v)
            return "OFF";
        fmt_int(b, (int32_t)v);
        return b;
    }
    case MI_TF1: case MI_TF2: case MI_TF3: case MI_TF4: {   /* the track's FILTER (bank B): SVF as before, CEM, LADDER
                                                       * (dim: T1 while HARMONY is on: it has none) */
        static const char *const N[TFT_N] = {"SVF", "CEM", "LADDER"};
        uint32_t k = i - MI_TF1;
        *c = k == 0u && hm_on ? C_DIM : C_HI;
        return N[cem_tt[k] % TFT_N];
    }
#endif
    case MI_PC1: case MI_PC2: case MI_PC3: {          /* POLY CAP (§13w-2): the value, dimmed with why where it does
                                                       * nothing (kept: it acts again when the engine or mode changes) */
        static char b[14];
        uint32_t k = i - MI_PC1, cp = hm_pcap[k];
        const track_t *t = &trk[k];
        if (cp == HM_PCAP_AUTO) {                     /* AUTO: what it does now (4 on FM6, else none) */
            int fm = ENGINES[t->engine] == &ENG_FM6;
            *c = fm && (hm_on || (VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW)) ? C_HI : C_DIM;
            return fm ? "AUTO: 4" : "AUTO: OFF";
        }
        int na = (k == 0u && hm_on) || VOC_TRK_AUDIO(t) || TRK_VMODE(t) != V_POLY;
        *c = !cp || na || cp >= NVOICE || !(hm_on || (VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW)) ? C_DIM : C_HI;
        if (!cp)
            return "OFF";
        b[0] = (char)('0' + cp), b[1] = 0;
        if (na)
            str_cpy(b + 1, " N/A", 13);
        else if (cp >= NVOICE)
            str_cpy(b + 1, " NO EFFECT", 13);
        return b;
    }
#if SMK_HARM_BUILD
    case MI_LMONO:                                    /* the lanes mono while the stems stream (§13v-6) */
        *c = hm_on ? C_HI : C_DIM;
        return hm_lmono ? "WITH STEMS" : "OFF";
    case MI_LT0: case MI_LT1: case MI_LT2: case MI_LT3:   /* a lane's voices may fade under load (dim: HARMONY off) */
        *c = hm_on ? C_HI : C_DIM;
        return (hm_thin >> (i - MI_LT0)) & 1u ? "ON" : "OFF";
    case MI_LR0: case MI_LR1: case MI_LR2: case MI_LR3:   /* a lane's voices every sample, or once a pair */
        *c = hm_on ? C_HI : C_DIM;
        return (hm_lrate >> (i - MI_LR0)) & 1u ? "22K" : "44.1K";
    case MI_HNOTE: {                                  /* the tracker's note (dim: it runs with INTERVALS SCALE only) */
        static char b[6];
        uint32_t nt = hm.tnote;
        *c = hm_on && hm_int ? C_HI : C_DIM;
        if (!hm_on || !hm_int || !nt)
            return "--";
        note_name(b, nt);
        return b;
    }
#endif
    case MI_VGDEL: {                                  /* the external carrier's gate held after the notes, 0 .. 50 ms
                                                       * (dim: no channel to CARRIER) */
        static const char *const N[11] = {"0 MS", "5 MS", "10 MS", "15 MS", "20 MS", "25 MS", "30 MS", "35 MS",
                                          "40 MS", "45 MS", "50 MS"};
        *c = VOC_EXT_CARR ? C_HI : C_DIM;
        return N[voc_gdel % 11u];
    }
    case MI_VMODE: {                                  /* track 3, the audio track: the input dry, or vocoded over the
                                                       * saws (dim: AUDIO IN off, track 3 its engine) */
        static const char *const N[VM_N] = {"AUDIO", "VOCODER"};
        *c = !VOC_AUDIO_ON ? C_DIM : hm_on ? C_AMB : C_HI;   /* (HARMONY on: AUDIO, locked) */
        return N[voc_mode % VM_N];
    }
    case MI_VCUT:                                     /* the carrier's low-pass, 0 .. 127 (dim: not vocoding) */
    case MI_VRES: {
        static char b[6];
        *c = VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW ? C_HI : C_DIM;
        fmt_int(b, i == MI_VCUT ? voc_cut : voc_res);
        return b;
    }
    case MI_VVM: {                                    /* the VSM201's VOICE MODE */
        static const char *const N[VV_N] = {"AUTO", "VOICED", "UNVOICED"};
        *c = VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW ? C_HI : C_DIM;
        return N[voc_vmode % VV_N];
    }
    case MI_VPINK:                                    /* the unvoiced replacement: WHITE, PINK (dim: VOICED only) */
        *c = VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW && voc_vmode % VV_N != VV_VOICED ? C_HI : C_DIM;
        return voc_pink == 2u ? "SOFT" : voc_pink ? "PINK" : "WHITE";
    case MI_VMWA: {                                   /* MOD WHEEL (VOCODER): what the wheel does on track 3 */
        static const char *const N[VOC_MWA_N] = {"VIBRATO", "BRIDGE TILT", "NOISE BLEND"};
        *c = VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW ? C_HI : C_DIM;
        return N[voc_mwa % VOC_MWA_N];
    }
    case MI_VAGC: {                                   /* the carrier AGC's ceiling */
        static const char *const N[VOC_AGC_N] = {"OFF", "PEAKS", "LIGHT", "FULL"};
        *c = VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW ? C_HI : C_DIM;
        return N[voc_agc % VOC_AGC_N];
    }
    case MI_VBR: {                                    /* the silence bridging's level: OFF, -48 .. 0 dB */
        static char b[10];
        uint32_t k = voc_bridge % VOC_BR_N;
        *c = VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW ? C_HI : C_DIM;
        if (!k)
            return "OFF";
        b[0] = '-';
        fmt_int(b + (k < VOC_BR_N - 1u), (int32_t)(3u * (VOC_BR_N - 1u - k)));
        str_cpy(b + str_len(b), " DB", 4);
        return b;
    }
    case MI_VTHR: {                                   /* the speech / pause detector's threshold (dim: no bridging) */
        static char b[10];
        int32_t db = VOC_THR_DBV(voc_thr);
        *c = VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW && voc_bridge ? C_HI : C_DIM;
        b[0] = '-';
        fmt_int(b + 1, -db);
        str_cpy(b + str_len(b), " DB", 4);
        return b;
    }
    case MI_VTILT: {                                  /* the bridge's tilt, -3 .. +3 dB an octave (dim: no bridging) */
        static char b[12];
        int32_t h = (int32_t)(voc_tilt % VOC_TILT_N) - (int32_t)VOC_TILT_FLAT;   /* half dB */
        *c = VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW && voc_bridge ? C_HI : C_DIM;
        if (!h)
            return "FLAT";
        b[0] = h < 0 ? '-' : '+';
        fmt_int(b + 1, (h < 0 ? -h : h) / 2);
        str_cpy(b + str_len(b), h & 1 ? ".5 DB/OCT" : ".0 DB/OCT", 10);
        return b;
    }
    case MI_VCOL: {                                   /* the input's envelopes in a pause, 0 .. 100 % */
        static char b[6];
        *c = VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW ? C_HI : C_DIM;
        fmt_int(b, (int32_t)(voc_colour % VOC_COLOUR_N) * 10);
        str_cpy(b + str_len(b), " %", 3);
        return b;
    }
    case MI_VBLEND:                                   /* SUM, FILL (dim: COLOUR 0 or no bridging: the same) */
        *c = VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW && voc_bridge && voc_colour ? C_HI : C_DIM;
        return voc_blend ? "FILL" : "SUM";
    case MI_VNORM:                                    /* FLAT, NORMAL (the VSM201's weights), EMPHASIS (the vocoder page's
                                                       * channels: the next build, as NORMAL); the page's VOCODER selector */
        *c = VOC_AUDIO_ON && voc_mode % VM_N == VM_SAW ? C_HI : C_DIM;
        return voc_emsel ? "EMPHASIS" : voc_norm ? "NORMAL" : "FLAT";
    case MI_VLVL: {                                   /* make-up gain, -12 .. +18 dB in 3 dB steps */
        static char b[10];
        int32_t db = 3 * (int32_t)(voc_level % VOC_LEVEL_N) - 12;
        b[0] = db < 0 ? '-' : '+';
        fmt_int(b + 1, db < 0 ? -db : db);
        str_cpy(b + str_len(b), " DB", 4);
        return b;
    }
    case MI_VDRY:                                     /* the plain voice blended back, the speech addition */
    case MI_VHF: {
        static const char *const N[VOC_MIX_N] = {"OFF", "-30 DB", "-27 DB", "-24 DB", "-21 DB", "-18 DB", "-15 DB",
                                                 "-12 DB", "-9 DB", "-6 DB", "-3 DB", "0 DB"};
        return N[(i == MI_VDRY ? voc_dry : voc_hf) % VOC_MIX_N];
    }
#endif
#if SMK_UAC_IN_PROBE && !SMK_UAC_PROBE
    case MI_UIN: {                                    /* the computer's audio: OFF, ON, TEST (dim: none arriving) */
        static const char *const N[3] = {"OFF", "ON", "TEST"};
        *c = uin.alt ? C_HI : C_DIM;
        return N[uin_mode % 3u];
    }
#endif
    case MI_FRET: return sq_carry ? "CARRY" : "SLIP";   /* FLIP / LOOP BACK let go: the grid's place, or on from theirs */
    case MI_SRATE:                                    /* the stems' rate (STEREO: USB RATE's, this one dim) */
        *c = usb_layout != UL_STEREO ? C_HI : C_DIM;
    {
        static const char *const N[4] = {"48 KHZ", "44.1 KHZ", "48 / 16 BIT", "44.1 / 16"};   /* (16 bit: a hub's) */
        return N[stem_rate & 3u];
    }
    case MI_SFILT:                                    /* the resampler's filter (44.1: none, dim) */
        *c = usb_layout != UL_STEREO && !(stem_rate & 1u) ? C_HI : C_DIM;
        return stem_light ? "LIGHT" : "FULL";
    case MI_SPAIR: {                                  /* channels 5-6: the effects return, or a source in stereo (amber
                                                       * outside SYNTHS+RET: not used there) */
        static const char *const N[SP_N] = {"RET", "DRUMS", "T1", "T2", "T3"};
        *c = usb_layout == UL_SYNTHS ? C_HI : C_AMB;
        return N[smk_pair % SP_N];
    }
    case MI_BUP:
    case MI_BDN: {                                    /* semitones of the pitch wheel up / down, the internal sounds */
        static char b[2][16];
        uint32_t st = i == MI_BUP ? bend_up : bend_dn;
        char *t = b[i == MI_BDN];
        if (!st)
            return "OFF";
        t[0] = i == MI_BUP ? '+' : '-';
        fmt_int(t + 1, (int32_t)st);
        str_cpy(t + str_len(t), st == 1u ? " SEMITONE" : " SEMITONES", 11);
        return t;
    }
#endif
    case MI_LCLEAR: {                                 /* (2.6) the CCs MIDI LEARN holds; OCT+ clears them */
        static char b[8];
        uint32_t n = ml_count();
        if (!n) {
            *c = C_DIM;
            return "NONE";
        }
        fmt_int(b, (int32_t)n);
        str_cpy(b + str_len(b), " CC", 4);
        return b;
    }
    default:
        *c = C_DIM;
        return "";                                    /* (an action: OCT+ opens it) */
    }
}

#if BOARD_SMK37
/* the rows that draw two guide lines beside the value (STEM RATE: RESAMPLED ON / THE KEYBOARD) */
UI_SMALL static int mi_guided(uint32_t i)
{
    return i == MI_SRATE || i == MI_SFILT
#if SMK_UAC_IN_PROBE
           || i == MI_VINL || i == MI_VINR || i == MI_VCARR || i == MI_SPAIR || (i == MI_VMODE && hm_on)
#if SMK_MESH_BUILD
           || i == MI_VPAIR || i == MI_PAIR1 || i == MI_PAIR2 || i == MI_PAIR3
#endif
#ifdef SMK_HARM
           || (i == MI_LIMIT && hm_on && lim_classic)
#endif
#endif
        ;
}
UI_SMALL static int32_t mi_guide_w(uint32_t i)
{
    const char *a = mi_guide(i, 0), *b = mi_guide(i, 1);
    int32_t wa = a ? text_w(&FONT_S, a) : 0, wb = b ? text_w(&FONT_S, b) : 0;
    return wa > wb ? wa : wb;
}
#endif
#if SMK_MESH_BUILD
#define MESH_SEL(m, o) (m)
#define MI_NOTE (cur ? C_BLACK : TE_G4)                  /* (a row's note, RESTART: on its tile, not amber) */
static uint8_t mtr_lit;                                  /* (the meter's row is the one: its tile lit) */
#define MTR_AIM (mtr_lit ? C_BLACK : TE_G4)
/* (mesh-ui-spec.md 1a: units in their own case.) A value's unit words, whole tokens only: DB dB, KHZ kHz, HZ Hz,
 * MS ms, DB/OCT dB/oct; anything else as it was (NOT USED, 5 MIN, SEMITONES) */
UI_SMALL static const char *mi_units(const char *v, char *o, uint32_t n)
{
    static const char *const U[5][2] = {{"DB", "dB"}, {"KHZ", "kHz"}, {"HZ", "Hz"}, {"MS", "ms"}, {"DB/OCT", "dB/oct"}};
    uint32_t a = 0, b = 0;
    if (!v)
        return v;
    while (v[a] && b + 1u < n) {
        uint32_t e = a, u;
        while (v[e] && v[e] != ' ')
            e++;
        for (u = 0; u < 5u; u++) {
            uint32_t k = 0;
            while (k < e - a && U[u][0][k] == v[a + k])
                k++;
            if (k == e - a && !U[u][0][k])
                break;
        }
        if (u < 5u && a > 0u) {                         /* (a unit follows a number: never the first word) */
            const char *s = U[u][1];
            while (*s && b + 1u < n)
                o[b++] = *s++;
        } else {
            uint32_t k;
            for (k = a; k < e && b + 1u < n; k++)
                o[b++] = v[k];
        }
        a = e;
        if (v[a] == ' ' && b + 1u < n)
            o[b++] = v[a++];
    }
    o[b] = 0;
    return o;
}
/* a value cut to the room, Medium, with a dot where it was cut */
UI_SMALL static void mi_fit(char *o, const char *v, int32_t room)
{
    uint32_t n = str_len(v);
    str_cpy(o, v, 32);
    if (n > 31u)
        n = 31u;
    while (n > 1u && text_w(&FONT_M, o) > room) {
        n--;
        o[n - 1u] = '.', o[n] = 0;
    }
}
#else
#define MESH_SEL(m, o) (o)
#define MI_NOTE C_AMB
#define MTR_AIM C_DIM
#endif
#if SMK_UAC_IN_PROBE
/* INPUT's meters: each side's peak after its TRIM (usb.c uin_pk, taken and cleared each frame), on a -48 .. 0 dBFS bar:
 * the level falls back ~24 dB a second, the peak holds ~1.5 s; green to -12, amber to -3, red above (0 dBFS: CLIP); a
 * white tick at -10 dBFS, the level to aim for (VOCODER.md) */
#define MTR_W 96                                   /* (the bar's pixels: 2 a dB) */
static uint8_t mtr_lv[2], mtr_pk[2], mtr_hold[2], mtr_clip[2];
static uint32_t mtr_px(uint32_t p)                 /* |sample| (0 .. 32768) -> 0 .. MTR_W (2 px a dB above -48 dBFS) */
{
    static const uint16_t T[12] = {32768, 30935, 29205, 27571, 26029, 24573, 23198, 21900, 20675, 19519, 18427, 17396};
    uint32_t e = 0, k = 0;                         /* (T: 0, -0.5 .. -5.5 dB) */
    if (p == 0u)
        return 0;
    while (p < 16384u && e < 9u)                   /* (6.02 dB an octave: 12 px) */
        p <<= 1, e++;
    while (k < 11u && p < T[k + 1u])
        k++;
    k = e * 12u + k;                               /* (half dBs down) */
    return k >= 96u ? 0u : MTR_W - k;
}
UI_SMALL static void mtr_update(void)
{
    uint32_t c, p;
    for (c = 0; c < 2u; c++) {
        p = uin_pk[c];
        uin_pk[c] = 0;                             /* (taken: the audio core sets it again) */
        p = mtr_px(p);
        mtr_lv[c] = (uint8_t)(p > mtr_lv[c] ? p : mtr_lv[c] > 2u ? mtr_lv[c] - 2u : 0u);   /* (~24 dB/s at 30 fps) */
        if (p >= mtr_pk[c] || !mtr_hold[c])
            mtr_pk[c] = (uint8_t)p, mtr_hold[c] = 45u;
        else
            mtr_hold[c]--;
        mtr_clip[c] = (uint8_t)(p >= MTR_W ? 45u : mtr_clip[c] ? mtr_clip[c] - 1u : 0u);
    }
}
UI_SMALL static void mtr_draw(int32_t x, int32_t y, uint32_t c)
{
    int32_t lv = mtr_lv[c], pk = mtr_pk[c], g = MTR_W - 24, a = MTR_W - 6;   /* (-12, -3 dBFS) */
    cv_rect(x, y, MTR_W, 10, C_LINE);
    cv_rect(x, y, lv < g ? lv : g, 10, RGB(70, 210, 100));
    if (lv > g)
        cv_rect(x + g, y, (lv < a ? lv : a) - g, 10, RGB(255, 190, 0));
    if (lv > a)
        cv_rect(x + a, y, lv - a, 10, RGB(255, 60, 60));
    if (pk > 0)
        cv_rect(x + pk - 1, y - 2, 2, 14, pk > a ? RGB(255, 60, 60) : pk > g ? RGB(255, 190, 0) : RGB(70, 210, 100));
    cv_rect(x + MTR_W - 20, y + 11, 1, 4, C_WHITE);   /* (-10 dBFS: aim here) */
    if (mtr_clip[c])
        cv_text(x, y + 14, &FONT_S, "CLIP", RGB(255, 60, 60));
    else
        cv_text(x, y + 14, &FONT_S, "AIM -10", MTR_AIM);
}
#endif
UI_SMALL static void draw_menu(void)
{
    uint32_t i, pass, sec = mi_sec(ui.menu_sel % MI_NPOS);
    uint32_t sig = ui.menu * 7u + ui.menu_sel * 131u + settings.palette * 1009u + settings.lowcut * 7919u +
                   settings.zoom * 104729u + lights_lvl * 1299709u + lights_keys * 15485863u + ml_count() * 2654435u +
                   lights_notes * 32452843u + usb_full * 49979687u + usb_serial * 86028121u + usb_rate * 15486719u + theme_shown() * 32452867u + theme.crc + cpu1_off * 122949829u +
                   knob_accel_off * 179424673u + drum_preview * 236887691u + step_adv_off * 373587883u + flt_reso * 512927357u;
#if BOARD_SMK37
    sig += vel_mode * 179424673u + trs_out * 373587883u + smo.dead * 573259391u + bend_up * 817504243u +
           bend_dn * 941083987u + lim_classic * 1500450271u + knob_layout * 2147483647u + usb_layout * 433494437u +
           stem_fx * 160481183u + stem_rate * 275604541u + stem_light * 393342743u + tp_xfl * 694847539u +
           tp_lin * 795918341u + (uint32_t)song.g[G_FXFADE] * 899809363u + sq_carry * 961748927u +
           (uint32_t)usb_layout_now() * 452930459u + (uint32_t)replug_pending() * 553105243u;
#if SMK_UAC_IN_PROBE
    sig += voc_mode * 1000033u + voc_level * 1000037u + voc_dry * 1000039u + voc_hf * 1000081u + uin.alt * 1000099u +
           (uint32_t)UIN_TEST * 1000117u + voc_cut * 1000121u + voc_res * 1000133u + (uint32_t)VOC_AUDIO_ON * 1000151u +
           voc_vmode * 1000159u + voc_pink * 1000171u + voc_bridge * 1000183u + voc_thr * 1000187u +
           voc_tilt * 1000193u + voc_colour * 1000199u + voc_blend * 1000211u + voc_agc * 1000213u +
           voc_norm * 1000231u + voc_emsel * 1000249u + voc_mwa * 1000253u + voc_setup * 1000273u +
           voc_inl * 1000289u + voc_inr * 1000291u + voc_gdel * 1000303u + voc_eatt * 1000313u + voc_erel * 1000333u + voc_saws * 1000357u +
           voc_brmode * 1000409u;
    sig += voc_trim[0] * 1000363u + voc_trim[1] * 1000367u;
#ifdef SMK_HARM
    sig += hm_on * 1000427u + hm_want * 1000429u + (uint32_t)hm.tnote * 1000433u +   /* (HARMONY, SUNG NOTE: 67ba07e left
                                                         * them out, the screen stayed on OFF though the knob turned it) */
           (uint32_t)(trk[0].p[P_SCALE] != 0) * 1000439u;
#endif
    if (ui.menu == 1 && sec == MS_INPUT) {          /* (the meters move: a frame each time they do) */
        mtr_update();
        sig += (uint32_t)(mtr_lv[0] >> 1) * 1000373u + (uint32_t)(mtr_lv[1] >> 1) * 1000379u + mtr_pk[0] * 1000381u +
               mtr_pk[1] * 1000393u + (uint32_t)(mtr_clip[0] != 0) * 1000397u + (uint32_t)(mtr_clip[1] != 0) * 1000403u;
    }   /* (2026-11-11: SETUP's four: without them
                                                         * the screen did not follow the knob) */
#endif
    sig += daw_on * 1000003u + daw_ch * 2000029u + daw_local * 3000017u + daw_user * 4000037u + daw_rel * 5000011u +
           daw_user_changed() * 6000047u + (ui.arm == MI_ARM_RESET && ui.arm_t) * 7000003u;
#endif
#if BOARD_SMK37
    if (ui.menu == 1) {                             /* (2026-11-12) every row of the section as it would be drawn: its
                                                     * value, the value's colour and the guide lines. The list above is
                                                     * kept by hand and twice missed new items (SETUP's four in
                                                     * 2b96130, HARMONY in 67ba07e: the knob worked, the screen stayed),
                                                     * this does not depend on it: whatever a row shows, a change of it
                                                     * redraws the menu */
        uint32_t k;
        for (k = MS_FIRST[sec]; k < MS_FIRST[sec + 1u]; k++) {
            uint16_t c = 0;
            const char *v = mi_value(MI_AT(k), &c), *g0 = mi_guide(MI_AT(k), 0), *g1 = mi_guide(MI_AT(k), 1);
            sig = str_hash(sig, v ? v : "") * 31u + c;
            sig = str_hash(sig, g0 ? g0 : "");
            sig = str_hash(sig, g1 ? g1 : "");
        }
    }
#endif
    if (!ui.force && sig == ui.menu_sig)
        return;
    ui.menu_sig = sig;
    if (ui.force)                                   /* head + rule + two bands cover rows 0..229 */
        lcd_fill(0, H_HEAD + 1 + 124 + 95, 240, 240 - (H_HEAD + 1 + 124 + 95), C_BLACK);
    cv_begin(240, H_HEAD, C_BLACK);
#if SMK_MESH_BUILD
    {   /* (mesh-ui-spec.md 1a: the title a filled tag, the section right in Overlay) */
        const char *tt = ui.menu == 2 ? "ABOUT" : "SETUP";
        cv_rect(0, 0, text_w(&FONT_M, tt) + 10, 20, TE_G4);
        cv_text(5, 1, &FONT_M, tt, C_BLACK);
    }
#else
    cv_text(4, 1, &FONT_S, ui.menu == 2 ? "ABOUT" : "MENU", C_HI);
#endif
    if (ui.menu != 2) {                             /* the section and its number, as a page's "ENV DEST 2/2" */
#if SMK_MESH_BUILD
        char t[24];                                 /* ("BRIDGE TONE 10/18": 18 with its end; t[16] overran it) */
#else
        char t[16];                                 /* (FM-1 byte-identical: its sections fit) */
#endif
        str_cpy(t, MS_NAME[sec], 16);
        str_cpy(t + str_len(t), " ", 2);
        fmt_int(t + str_len(t), (int32_t)sec + 1);
        str_cpy(t + str_len(t), "/", 2);
        fmt_int(t + str_len(t), MS_COUNT);
        cv_text(236 - text_w(&FONT_S, t), 1, &FONT_S, t, MESH_SEL(TE_G3, C_GRAY));
#if SMK_MESH_BUILD
        mesh_hold_badge(text_w(&FONT_M, "SETUP") + 10, 236 - text_w(&FONT_S, t));   /* (ARP HOLD, always in sight) */
#endif
    }
    cv_blit(0, Y_HEAD);
    lcd_fill(0, H_HEAD, 240, 1, C_LINE);
    for (pass = 0; pass < 2u; pass++) {             /* the canvas holds 124 rows: draw in two bands */
        cv_begin(240, pass ? 95u : 124u, C_BLACK);
        cv_oy = pass ? -124 : 0;
        if (ui.menu == 2) {
            cv_text(4, 4, &FONT_L, BRAND_NAME, C_WHITE);
            cv_rect(BRAND_SAIL_X, 10, 8, 4, TE_COL[0]), cv_rect(BRAND_SAIL_X, 16, 12, 4, TE_COL[1]);   /* the sail */
            cv_rect(BRAND_SAIL_X, 22, 16, 4, TE_COL[2]), cv_rect(BRAND_SAIL_X, 28, 20, 4, TE_COL[3]);
            cv_text(4, 36, &FONT_S, BRAND_BASED, C_AMB);
#ifdef SMK_BUILD_ID
            {   /* SMK-37: the commit built (and the vocoder build's mark), right of BASED ON */
                const char *id = SMK_UAC_IN_PROBE ? SMK_BUILD_ID " VOC" : SMK_BUILD_ID;
                cv_text(236 - text_w(&FONT_S, id), 36, &FONT_S, id, C_GRAY);
            }
#endif
            cv_text(4, 54, &FONT_S, FELUCCA_VERSION, C_HI);
            cv_text(236 - text_w(&FONT_S, __DATE__), 54, &FONT_S, __DATE__, C_GRAY);   /* build date */
            cv_text(cv_text(4, 72, &FONT_S, "LEO KUROSHITA", C_HI) + 8, 72, &FONT_S, "@KUROGEDELIC", C_AMB);
            cv_text(4, 88, &FONT_S, "H\xDCGELTON INSTRUMENTS", C_HI);   /* Latin-1 U-umlaut */
            cv_text(4, 104, &FONT_S, "HUGELTON.COM", C_AMB);
#if FELUCCA_CPU1
            {
                char sv[12];
                cpu1_supplies(sv);                  /* (2.7) SYSVDD, VDC14 now: 1.38V 1.60V (fm1_sys.h) */
                cv_text(236 - text_w(&FONT_S, sv), 104, &FONT_S, sv, C_GRAY);
            }
#endif
            cv_text(4, 119, &FONT_S, "GPL-3.0, NO WARRANTY", C_HI);
#if FELUCCA_CPU1                                    /* (the host tests include this file without cpu1.c) */
            cv_text(236 - text_w(&FONT_S, cpu1_label()), 119, &FONT_S, cpu1_label(), C_AMB);   /* 2 CORES / 1 CORE (cpu1.c) */
#endif
#ifdef BRAND_URL
            cv_text(4, 132, &FONT_S, BRAND_URL, C_AMB);
#else
            cv_text(4, 132, &FONT_S, "GITHUB.COM/ISOD89/SLOOP-FM1", C_AMB);   /* (the source of this firmware) */
#endif
#if SMK_MESH_BUILD
            cv_text(4, 146, &FONT_S, "FONT: ROBOTO CONDENSED (OFL)", C_DIM);
#else
            cv_text(4, 146, &FONT_S, "FONT: TERMINUS (OFL)", C_DIM);
#endif
            cv_text(4, 159, &FONT_S, "SAMPLES: VERSILIAN (CC0)", C_DIM);
            cv_text(4, 172, &FONT_S, "+ SONIC PI (CC0)", C_DIM);
            cv_text(4, 185, &FONT_S, "PHASE: CRISPYZEBRA (GPL)", C_DIM);
            cv_text(4, 198, &FONT_S, "VOICE: REF. KLATTSCH (MIT)", C_DIM);
        } else {
            int32_t x = 4;
#if BOARD_SMK37
            uint32_t a = sec, z = sec;              /* the tabs around this one that fit (232 px): < > where there are more */
            int32_t tw = text_w(&FONT_S, MS_NAME[sec]);
            for (;;) {
                int32_t wr = z + 1u < MS_COUNT ? text_w(&FONT_S, MS_NAME[z + 1u]) + MS_GAP : 999;
                int32_t wl = a > 0u ? text_w(&FONT_S, MS_NAME[a - 1u]) + MS_GAP : 999;
                if (tw + wr <= 208)
                    tw += wr, z++;
                else if (tw + wl <= 208)
                    tw += wl, a--;
                else
                    break;
            }
            x = 120 - tw / 2;
            if (a > 0u)
                cv_text(2, 4, &FONT_S, "<", C_DIM);
            if (z + 1u < MS_COUNT)
                cv_text(230, 4, &FONT_S, ">", C_DIM);
            for (i = a; i <= z; i++) {
#else
            for (i = 0; i < MS_COUNT; i++) {        /* the sections as tabs: this one lit */
#endif
                int32_t w = text_w(&FONT_S, MS_NAME[i]);
#if SMK_MESH_BUILD
                if (i == sec)                       /* (the section a filled tab, Medium; the rest Overlay) */
                    w = text_w(&FONT_M, MS_NAME[i]), cv_rect(x - 3, 2, w + 6, 19, TE_G4);
                cv_text(x, 3, i == sec ? &FONT_M : &FONT_S, MS_NAME[i], i == sec ? C_BLACK : TE_G3);
#else
                if (i == sec)
                    cv_rect(x - 2, 3, w + 4, 18, C_LINE);
                cv_text(x, 4, &FONT_S, MS_NAME[i], i == sec ? C_WHITE : C_DIM);
#endif
                x += w + MS_GAP;
            }
            for (i = MS_FIRST[sec]; i < MS_FIRST[sec + 1u]; i++) {
                uint32_t r = i - MS_FIRST[sec];
                int32_t y = MI_Y0 + (int32_t)r * MI_DY, xv;
                int cur = i == ui.menu_sel;
#if SMK_MESH_BUILD
                uint32_t i = MI_AT(r + MS_FIRST[sec]);   /* (Mesh: the item at this position; the rest as below) */
#endif
                uint16_t vc;
                const char *v = mi_value(i, &vc);
#if SMK_MESH_BUILD
                char vu[32];
#endif
#if BOARD_SMK37
                char k[4] = {'K', knob_digit(EN_K1 + r), 0, 0};   /* (KNOB 1..4: K5..K8, or K1..K4, KNOB LAYOUT) */
#else
                char k[4] = {'K', (char)('1' + r), 0, 0};
#endif
#if SMK_MESH_BUILD                                      /* (Mesh, mesh-ui-spec.md 1a: the row a tile in its knob's
                                                         * colour, 28% at rest, whole when it is the one; the knob's
                                                         * number a chip; the value Medium, large where it fits) */
                cv_rect(0, y - 2, 240, MI_DY - 3, cur ? TE_COL[r & 3u] : TE_DIM[r & 3u]);
                cv_rect(4, y, 11, 15, cur ? C_BLACK : TE_COL[r & 3u]);   /* (rows, from y: the name's capitals 2..12,
                                                         * the value's 18..39, the tile -2..42) */
                cv_text(4 + (11 - text_w(&FONT_M, k + 1)) / 2, y, &FONT_M, k + 1, cur ? TE_COL[r & 3u] : C_BLACK);
                cv_text(20, y, cur ? &FONT_M : &FONT_S, MI_NAME[i], cur ? C_BLACK : C_WHITE);
                if (cur)
                    vc = C_BLACK;
                else if (vc == C_HI)
                    vc = C_WHITE;
                else if (vc == C_DIM || vc == C_GRAY || vc == C_LINE)
                    vc = TE_G4;                         /* (not in effect: Subtext, still read on the tile) */
                v = mi_units(v, vu, sizeof vu);
                {   /* (the room the value has: the row, less its guides or meter on the right) */
                    int32_t room = 228;
#if BOARD_SMK37
                    if (mi_guided(i) && !((i == MI_LAYOUT || i == MI_SRATE) && replug_pending()))
                        room = 236 - mi_guide_w(i) - 8 - 8;
#endif
#if SMK_UAC_IN_PROBE
                    if (i == MI_VTRL || i == MI_VTRR)
                        room = 130 - 8 - 8;
#endif
                    if (v[0] && text_w(&FONT_L, v) <= room) {
                        xv = cv_text(8, y + 15, &FONT_L, v, vc);
                    } else if (v[0]) {
                        char f[32];
                        mi_fit(f, v, room);
                        xv = cv_text(8, y + 24, &FONT_M, f, vc);
                    } else {
                        xv = 0;
                    }
                }
                if (!v[0]) {
                    xv = cv_text(8, y + 24, &FONT_S, "OCT+ OPENS", cur ? C_BLACK : TE_G4);
                }
                vc = cur ? C_BLACK : C_HI;              /* (the guides below: on the tile, black or Subtext) */
#else
                cv_rect(4, y + 2, 4, MI_DY - 8, cur ? C_WHITE : TE_COL[r & 3u]);   /* the knob's colour */
                xv = cv_text(14, y, &FONT_S, k, TE_COL[r & 3u]);
                cv_text(xv + 6, y, &FONT_S, MI_NAME[i], cur ? C_WHITE : C_GRAY);
                if (v[0] && text_w(&FONT_L, v) <= 222) {
                    xv = cv_text(14, y + 16, &FONT_L, v, cur && vc == C_HI ? C_WHITE : vc);
                } else if (v[0]) {                      /* (too wide for the large type: WHITE KEYS) */
                    xv = cv_text(14, y + 24, &FONT_S, v, cur && vc == C_HI ? C_WHITE : vc);
                } else {
                    xv = cv_text(14, y + 24, &FONT_S, "OCT+ OPENS", cur ? C_WHITE : C_DIM);
                }
#endif
                if (i == MI_COLOR) {                    /* the palette's colours */
                    uint32_t q;
                    for (q = 0; q < 5u; q++)
                        cv_rect(xv + 10 + (int32_t)q * 14, y + MESH_SEL(26, 28), 10, 10, pal[q]);
                }
                if (i == MI_RATE && usb_rate != usb_rate_now())
                    cv_text(xv + 8, y + MESH_SEL(25, 30), &FONT_S, "RESTART", MI_NOTE);   /* (usb.c: at the next start) */
#if BOARD_SMK37
                if ((i == MI_LAYOUT || i == MI_SRATE) && replug_pending())
                    cv_text(xv + 8, y + MESH_SEL(25, 30), &FONT_S, "RE-PLUG", MI_NOTE);   /* (main.c: a moment after the knob) */
                else if (mi_guided(i)) {        /* (STEREO PAIR and MODE's lock: their guides were set, never drawn) */
#if SMK_MESH_BUILD
                    uint16_t gc = vc == C_BLACK ? C_BLACK : TE_G4;
                    int32_t gx = 236 - mi_guide_w(i);   /* (right-aligned; the value went Medium if it would meet them) */
                    cv_text(gx, y + 12, &FONT_S, mi_guide(i, 0), gc);
                    cv_text(gx, y + 27, &FONT_S, mi_guide(i, 1), gc);
#else
                    uint16_t gc = vc == C_HI ? C_GRAY : C_DIM;
                    cv_text(xv + 8, y + 16, &FONT_S, mi_guide(i, 0), gc);   /* (y + 30: a fourth row's second line
                                                         * inside the screen; at y + 34 it ran off the bottom) */
                    cv_text(xv + 8, y + 30, &FONT_S, mi_guide(i, 1), gc);
#endif
                }
#endif
#if FELUCCA_CDC
                if (i == MI_SERIAL && usb_serial != usb_cdc_now())
                    cv_text(xv + 8, y + MESH_SEL(25, 30), &FONT_S, "RESTART", MI_NOTE);   /* (usb.c: at the next start) */
#endif
#if SMK_UAC_IN_PROBE
                if (i == MI_VTRL || i == MI_VTRR) {
#if SMK_MESH_BUILD
                    mtr_lit = (uint8_t)cur;
#endif
                    mtr_draw(xv + 10 > 130 ? xv + 10 : 130, y + MESH_SEL(14, 20), i == MI_VTRR);
                }
#endif
                if (i == MI_CPU1 && !mi_cpu1_have())
                    cv_text(xv + 8, y + MESH_SEL(25, 30), &FONT_S, "NOT RUNNING", MI_NOTE);   /* (cpu1.c: ABOUT says 1 CORE) */
            }
#if BOARD_SMK37
            if (MS_FIRST[sec + 1u] - MS_FIRST[sec] <= 3u) {   /* (a fourth row: no room for the help) */
                char h[24] = "K2 SECTION  K5-K8 SET";       /* the knobs as KNOB LAYOUT has them */
                h[1] = knob_digit(EN_SELECT), h[13] = knob_digit(EN_K1), h[16] = knob_digit(EN_K4);
                cv_text(4, MI_Y0 + 3 * MI_DY + 6, &FONT_S, h, C_DIM);
                cv_text(4, MI_Y0 + 3 * MI_DY + 22, &FONT_S, "OCT+ OK   OCT- CLOSE", C_DIM);
            }
#else
            if (MS_FIRST[sec + 1u] - MS_FIRST[sec] <= 3u) {   /* (SYSTEM has four rows with 2ND CORE: its fourth
                                                               * row, ABOUT, takes the help's place) */
                cv_text(4, MI_Y0 + 3 * MI_DY + 6, &FONT_S, "SELECT SECTION  KNOB SETS", C_DIM);
                cv_text(4, MI_Y0 + 3 * MI_DY + 22, &FONT_S, "OCT+ OK   OCT- CLOSE", C_DIM);   /* (rows .. 218) */
            }
#endif
        }
        cv_oy = 0;
        cv_blit(0, H_HEAD + 1 + pass * 124u);
    }
}

UI_SMALL static void enc_drop(void)                             /* knob turns nobody takes */
{
    uint32_t k;
    for (k = 0; k < NE; k++)
        panel_enc(k);
}

UI_SMALL static void menu_close(void)
{
    if (song.playing || transport_req)
        settings_later = 1;                            /* (a flash write stops the audio: once stopped) */
    else
        settings_save();                               /* palette / panel table, if changed */
    ui.menu = 0;
    ui.force = 1;
    go_home();
}

/* item i: a knob turned s (> 0 right, < 0 left), or 0: OCT+ (steps round, toggles, or opens) */
UI_SMALL static void mi_set(uint32_t i, int32_t s)
{
    switch (i) {
    case MI_COLOR: {                                   /* both ways round; OCT+ the next. 2.7: your theme after MONO
                                                        * (the palette number stays the last built-in one: an older
                                                        * SLOOP shows that) */
        uint32_t n = NPALETTES + (theme_valid ? 1u : 0u), at = theme_shown() ? NPALETTES : settings.palette % NPALETTES;
        at = (at + (s < 0 ? n - 1u : 1u)) % n;
        theme_on = (uint8_t)(at == NPALETTES);
        if (!theme_on)
            settings.palette = at;
        palette_set(settings.palette);
        ui.force = 1;
        break;
    }
    case MI_ACCEL:                                     /* (2.7) right ON, left OFF; OCT+ toggles (ui_input.c accel) */
        knob_accel_off = (uint8_t)(s > 0 ? 0u : s < 0 ? 1u : !knob_accel_off);
        break;
    case MI_ADV:                                       /* (2.7.1) right ON, left OFF; OCT+ toggles (ui_input.c seq_entry) */
        step_adv_off = (uint8_t)(s > 0 ? 0u : s < 0 ? 1u : !step_adv_off);
        break;
    case MI_DPREV:                                     /* (2.7.1) right ON, left OFF; OCT+ toggles (ui_studio.c drum_hear) */
        drum_preview = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !drum_preview);
        break;
    case MI_ZOOM:
    case MI_LOWCUT: {                                  /* right ON, left OFF; OCT+ toggles */
        uint32_t *v = i == MI_LOWCUT ? &settings.lowcut : &settings.zoom;
        *v = s > 0 ? 1u : s < 0 ? 0u : !*v;
        fx_lowcut = (uint8_t)(settings.lowcut != 0);
        break;
    }
    case MI_USB:                                       /* right FULL, left MASTER */
        usb_full = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !usb_full);
        break;
#if FELUCCA_CDC
    case MI_SERIAL:
        usb_serial = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !usb_serial);
        break;
#endif
    case MI_RATE:                                      /* (2.7 beta) AUTO 44.1 48: the knob steps (stops at the ends),
                                                        * OCT+ round; at the next start (usb.c usb_rate_mode) */
        if (s > 0 && usb_rate < 2u)
            usb_rate++;
        else if (s < 0 && usb_rate > 0u)
            usb_rate--;
        else if (!s)
            usb_rate = (uint8_t)((usb_rate + 1u) % 3u);
        break;
    case MI_FRESO:                                     /* (2.7.2) 0 (OFF/clean) .. 10, stops at the ends; OCT+ steps round */
        if (s > 0 && flt_reso < 10u)
            flt_reso++;
        else if (s < 0 && flt_reso > 0u)
            flt_reso--;
        else if (!s)
            flt_reso = (uint8_t)((flt_reso >= 10u ? 0u : flt_reso + 1u));
        break;
    case MI_CPU1:                                      /* right ON, left OFF; at once (the next block renders so) */
        cpu1_off = (uint8_t)(s > 0 ? 0u : s < 0 ? 1u : !cpu1_off);
        cpu1_units = cpu1_off ? 0 : -1;
        if (!cpu1_off && !cpu1_on())                   /* 2.7: core 1 starts only at power-on */
            ui_message("ON AT NEXT POWER-ON");
        break;
    case MI_NOTES:
        lights_notes = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !lights_notes);
        break;
#if BOARD_SMK37
    case MI_TRS:                                       /* right ON, left OFF; OCT+ toggles (ON tries the UART again) */
        smo_on(s > 0 ? 1u : s < 0 ? 0u : !trs_out);
        break;
    case MI_BUP:                                       /* 0 (OFF), 1, 2, 3, 4, 5, 7, 12 (stops at the ends); OCT+ steps round */
        bend_up = (uint8_t)bend_step(bend_up, s);
        break;
    case MI_BDN:
        bend_dn = (uint8_t)bend_step(bend_dn, s);
        break;
    case MI_SFX:                                       /* SLICER PUNCH PUNCH HQ, the knob stops at the ends, OCT+
                                                        * round; at once (fx.c: the memory shared out again) */
        stem_fx = (uint8_t)(s > 0 ? (stem_fx + 1u < SFX_N ? stem_fx + 1u : stem_fx) : s < 0 ? (stem_fx ? stem_fx - 1u : 0u)
                                  : (stem_fx + 1u) % SFX_N);
        break;
    case MI_LAYOUT:                                    /* the layouts this build makes (ul_offered), the knob steps
                                                        * (stops at the ends), OCT+ round; main.c re-plugs USB once
                                                        * it settles */
#if SMK_MESH_BUILD
    {                                                  /* (Mesh: STEREO, WET/DRY/FX, WET/DRY/SYN, AUTO, CUSTOM; AUTO and
                                                        * CUSTOM one USB layout, PER UNIT's: between them no re-plug) */
        uint32_t k = mesh_ulay();
        mesh_ulay_set(s > 0 ? (k < 4u ? k + 1u : k) : s < 0 ? (k ? k - 1u : 0u) : (k + 1u) % 5u);
    }
#else
        usb_layout = (uint8_t)ul_step(usb_layout, s);
#endif
        break;
    case MI_PFADE:                                     /* 0 .. 15, the knob stops at the ends; OCT+ back to 0 */
        song.g[G_FXFADE] = (int16_t)(s ? clamp(song.g[G_FXFADE] + s, 0, 15) : 0);
        break;
    case MI_XFADE: {                                   /* 1.5, 2.9, 5.8 ms (stops at the ends); OCT+ round */
        static const uint8_t ORD[TPX_N] = {TPX_64, TPX_128, TPX_256};
        uint32_t k = tp_xfl == TPX_64 ? 0u : tp_xfl == TPX_128 ? 1u : 2u;
        k = s > 0 ? (k < 2u ? k + 1u : k) : s < 0 ? (k ? k - 1u : 0u) : (k + 1u) % TPX_N;
        tp_xfl = ORD[k];
        break;
    }
    case MI_CURVE:                                     /* right LINEAR, left EQUAL; OCT+ toggles */
        tp_lin = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !tp_lin);
        break;
    case MI_SLVL: {                                    /* -18 / -12 / -6 dB (the ends stop); OCT+ back to -18 */
        int32_t v = s ? (int32_t)(stem_lv % STLV_N) + (s > 0 ? 1 : -1) : 0;
        stem_lv = (uint8_t)(v < 0 ? 0 : v > (int32_t)STLV_N - 1 ? (int32_t)STLV_N - 1 : v);
        break;
    }
    case MI_RTRIP:                                     /* right ON, left OFF; OCT+ toggles */
        br_trip = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !br_trip);
        break;
    case MI_RVAR: {                                    /* 0 .. 10 (the ends stop); OCT+ back to 0 */
        int32_t v = s ? (int32_t)br_var + s : 0;
        br_var = (uint8_t)(v < 0 ? 0 : v > 10 ? 10 : v);
        break;
    }
#if SMK_UAC_IN_PROBE
    case MI_VCARR: {                                   /* AUTO .. EXT R (stops at the ends); OCT+ back to AUTO. EXT L / R
                                                        * set that channel to CARRIER (the other one off it: OFF); the
                                                        * saws take any channel off CARRIER (OFF: no synth in the voice) */
        uint32_t v = mi_carr_now();
        v = s > 0 ? (v < 4u ? v + 1u : v) : s < 0 ? (v ? v - 1u : 0u) : 0u;
        if (v <= 2u) {
            voc_saws = (uint8_t)v;
            if (voc_inl % VR_N == VR_CARR)
                voc_inl = VR_OFF;
            if (voc_inr % VR_N == VR_CARR)
                voc_inr = VR_OFF;
        } else {
            uint8_t *on = v == 3u ? &voc_inl : &voc_inr, *off = v == 3u ? &voc_inr : &voc_inl;
            *on = VR_CARR;
            if (*off % VR_N == VR_CARR)
                *off = VR_OFF;
        }
        break;
    }
    case MI_VEATT:                                     /* 3 .. 30 ms (stops at the ends); OCT+ back to 3 ms */
    case MI_VEREL: {                                   /* 8 .. 100 ms (stops at the ends); OCT+ back to 8 ms */
        uint8_t *x = i == MI_VEATT ? &voc_eatt : &voc_erel;
        uint32_t m = i == MI_VEATT ? VOC_EATT_N : VOC_EREL_N, v = *x % m;
        *x = (uint8_t)(s > 0 ? (v + 1u < m ? v + 1u : v) : s < 0 ? (v ? v - 1u : 0u) : 0u);
        break;
    }
    case MI_VSETUP:                                    /* FULL .. VOC ALONE (stops at the ends); OCT+ back to FULL; at
                                                        * once (fx.c voc_setup_block: the tracks off after their release,
                                                        * the vocoder faded and restarted at its rate) */
        voc_setup = (uint8_t)(s > 0 ? (voc_setup + 1u < VSU_N ? voc_setup + 1u : voc_setup)
                                    : s < 0 ? (voc_setup ? voc_setup - 1u : 0u) : VSU_FULL);
        break;
#if SMK_MESH_BUILD
    case MI_VINL:                                      /* VOICE > BOTH, > VOC, > HARM, MS, LINE, CARRIER, OFF (stops at
                                                        * the ends); OCT+ back to VOICE > BOTH. Paired: IN 2 turns IN 1
                                                        * (the order: mesh_id.h MESH_RT_ORD) */
    case MI_VINR: {
        uint8_t *x = i == MI_VINL || mesh_fl(MF_INPAIR) ? &voc_inl : &voc_inr;
        uint32_t r = *x % VR_N, k = 0;
        while (k + 1u < MESH_RT_N && MESH_RT_ORD[k] != r)
            k++;
        k = s > 0 ? (k + 1u < MESH_RT_N ? k + 1u : k) : s < 0 ? (k ? k - 1u : 0u) : 0u;
        *x = MESH_RT_ORD[k];
        if (mesh_fl(MF_INPAIR))
            voc_inr = voc_inl;
        break;
    }
    case MI_PAIR1:                                     /* CUSTOM's source (stops at the ends; OCT+ round); outside CUSTOM
                                                        * a turn makes it CUSTOM, from what the pairs carry now */
    case MI_PAIR2:
    case MI_PAIR3: {
        uint32_t p = i - MI_PAIR1, v = (uint32_t)mesh_pair_now(p);
        mesh_pair_put(p, s > 0 ? (v + 1u < PS_N ? v + 1u : v) : s < 0 ? (v ? v - 1u : 0u) : (v + 1u) % PS_N);
        break;
    }
    case MI_VPAIR:                                     /* right ON, left OFF; OCT+ toggles */
        mesh_fl_set(MF_INPAIR, (int16_t)(s > 0 ? 1 : s < 0 ? 0 : !mesh_fl(MF_INPAIR)));
        if (mesh_fl(MF_INPAIR))
            voc_inr = voc_inl;
        break;
#else
    case MI_VINL:                                      /* TRACK 3, CARRIER, T1, T2, HARMONY, OFF (stops at the ends);
                                                        * OCT+ back to TRACK 3 */
    case MI_VINR: {
#if SMK_HARM_BUILD
        static const uint8_t ORD[VR_N] = {VR_T3, VR_CARR, VR_T1, VR_T2, VR_HARM, VR_OFF};
#else
        static const uint8_t ORD[VR_N] = {VR_T3, VR_CARR, VR_T1, VR_T2, VR_OFF};
#endif
        uint8_t *x = i == MI_VINL ? &voc_inl : &voc_inr;
        uint32_t r = *x % VR_N, k = 0;
        while (k + 1u < VR_N && ORD[k] != r)
            k++;
        k = s > 0 ? (k + 1u < VR_N ? k + 1u : k) : s < 0 ? (k ? k - 1u : 0u) : 0u;
        *x = ORD[k];
        break;
    }
#endif
    case MI_VTRL:                                      /* -18 .. +6 dB in 1 (stops at the ends); OCT+ back to 0 dB */
    case MI_VTRR: {
        int32_t v = s ? (int32_t)(voc_trim[i == MI_VTRR] % VOC_TRIM_N) + s : (int32_t)VOC_TRIM_0;
        voc_trim[i == MI_VTRR] = (uint8_t)(v < 0 ? 0 : v > (int32_t)VOC_TRIM_N - 1 ? (int32_t)VOC_TRIM_N - 1 : v);
        break;
    }
    case MI_VFHQ:                                      /* right HQ, left OFF; OCT+ toggles */
        voc_fullhq = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !voc_fullhq);
        break;
    case MI_VBRM:                                      /* right FOLLOW, left FIXED; OCT+ toggles */
        voc_brmode = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !voc_brmode);
        break;
#if SMK_HARM_BUILD
    case MI_HON:                                       /* right ON, left OFF; OCT+ toggles (fx.c: T1's notes released,
                                                        * the harmoniser started afresh) */
        hm_set(s > 0 ? 1u : s < 0 ? 0u : !hm_on);
        if (hm_want)
            fb_set(4u);                                /* (on: the FADER BANK screen on E, HARM, when the menu closes) */
        break;
    case MI_HINT:                                      /* right SCALE, left FIXED; OCT+ toggles */
        hm_int = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !hm_int);
        break;
    case MI_HNOTE:                                     /* (a readout) */
        break;
#endif
#if SMK_CEM
    case MI_FSLOPE:                                    /* right 12 DB, left 24 DB; OCT+ toggles */
        cem_slope = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !cem_slope);
        break;
    case MI_FWARM: {                                   /* 0 .. 100 in 2 (stops at the ends); OCT+ back to 36 */
        int32_t v = s ? (int32_t)cem_warm + s * 2 : (int32_t)CEM_WARM_DEF;
        cem_warm = (uint8_t)(v < 0 ? 0 : v > 100 ? 100 : v);
        break;
    }
    case MI_FDRIFT: {                                  /* 0 (OFF) .. 100 in 5; OCT+ back to 50 */
        int32_t v = s ? (int32_t)cem_drift + s * 5 : (int32_t)CEM_DRIFT_DEF;
        cem_drift = (uint8_t)(v < 0 ? 0 : v > 100 ? 100 : v);
        break;
    }
    case MI_TF1: case MI_TF2: case MI_TF3: case MI_TF4: {   /* right SVF -> CEM -> LADDER (the ends stop); OCT+ SVF */
        uint32_t k = i - MI_TF1;
        int32_t v = s ? (int32_t)cem_tt[k] + s : 0;
        cem_tt[k] = (uint8_t)(v < 0 ? 0 : v > (int32_t)TFT_N - 1 ? (int32_t)TFT_N - 1 : v);
        break;
    }
#endif
    case MI_PC1: case MI_PC2: case MI_PC3: {           /* right up, left down: OFF, 1 .. 5, AUTO (the ends stop);
                                                        * OCT+ back to AUTO */
        uint32_t k = i - MI_PC1;
        int32_t v = s ? (int32_t)hm_pcap[k] + s : (int32_t)HM_PCAP_AUTO;
        hm_pcap[k] = (uint8_t)(v < 0 ? 0 : v > (int32_t)HM_PCAP_AUTO ? HM_PCAP_AUTO : v);
        break;
    }
#if SMK_HARM_BUILD
    case MI_LMONO:                                     /* right ON, left OFF; OCT+ toggles */
        hm_lmono = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !hm_lmono);
        break;
    case MI_LT0: case MI_LT1: case MI_LT2: case MI_LT3: {   /* right ON, left OFF; OCT+ toggles */
        uint32_t b = 1u << (i - MI_LT0);
        hm_thin = (uint8_t)(s > 0 ? hm_thin | b : s < 0 ? hm_thin & ~b : hm_thin ^ b);
        break;
    }
    case MI_LR0: case MI_LR1: case MI_LR2: case MI_LR3: {   /* right 22K, left 44.1K; OCT+ toggles */
        uint32_t b = 1u << (i - MI_LR0);
        hm_lrate = (uint8_t)(s > 0 ? hm_lrate | b : s < 0 ? hm_lrate & ~b : hm_lrate ^ b);
        break;
    }
#endif
    case MI_VGDEL: {                                   /* 0 .. 50 ms in 5 (stops at the ends); OCT+ back to 0 */
        int32_t v = s ? (int32_t)(voc_gdel % 11u) + s : 0;
        voc_gdel = (uint8_t)(v < 0 ? 0 : v > 10 ? 10 : v);
        break;
    }
    case MI_VCUT:                                      /* 0 .. 127, 4 a step; OCT+ back (open, no resonance) */
    case MI_VRES: {
        uint8_t *x = i == MI_VCUT ? &voc_cut : &voc_res;
        int32_t v = s ? (int32_t)*x + 4 * s : (i == MI_VCUT ? 127 : 0);
        *x = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
        break;
    }
    case MI_VVM:                                       /* AUTO, VOICED, UNVOICED (stops at the ends); OCT+ round */
        voc_vmode = (uint8_t)(s > 0 ? (voc_vmode + 1u < VV_N ? voc_vmode + 1u : voc_vmode)
                                    : s < 0 ? (voc_vmode ? voc_vmode - 1u : 0u) : (voc_vmode + 1u) % VV_N);
        break;
    case MI_VPINK:                                     /* right PINK, left WHITE; OCT+ toggles */
        voc_pink = (uint8_t)(s > 0 ? (voc_pink + 1u < VOC_NOISE_N ? voc_pink + 1u : voc_pink)   /* WHITE, PINK, SOFT */
                             : s < 0 ? (voc_pink ? voc_pink - 1u : 0u) : (voc_pink + 1u) % VOC_NOISE_N);
        break;
    case MI_VMWA:                                      /* VIBRATO, BRIDGE TILT, NOISE BLEND (stops at the ends); OCT+ round */
        voc_mwa = (uint8_t)(s > 0 ? (voc_mwa + 1u < VOC_MWA_N ? voc_mwa + 1u : voc_mwa)
                                  : s < 0 ? (voc_mwa ? voc_mwa - 1u : 0u) : (voc_mwa + 1u) % VOC_MWA_N);
        break;
    case MI_VAGC:                                      /* OFF, PEAKS, LIGHT, FULL (stops at the ends); OCT+ OFF */
        voc_agc = (uint8_t)(s > 0 ? (voc_agc + 1u < VOC_AGC_N ? voc_agc + 1u : voc_agc)
                                  : s < 0 ? (voc_agc ? voc_agc - 1u : 0u) : 0u);
        break;
    case MI_VBR:                                       /* OFF, -48 .. 0 dB in 3 dB (stops at the ends); OCT+ round */
        voc_bridge = (uint8_t)(s > 0 ? (voc_bridge + 1u < VOC_BR_N ? voc_bridge + 1u : voc_bridge)
                                     : s < 0 ? (voc_bridge ? voc_bridge - 1u : 0u) : (voc_bridge + 1u) % VOC_BR_N);
        break;
    case MI_VTHR:                                      /* -54 .. -24 dB in 6 dB steps (stops at the ends); OCT+ -42 */
#if SMK_MESH_BUILD                                     /* (Mesh: 1 dB steps, the knob accelerated) */
        voc_thr = (uint8_t)(s ? clamp((int32_t)voc_thr + accel(EN_PRESET, s, (int32_t)VOC_THR_N - 1), 0, (int32_t)VOC_THR_N - 1)
                              : (int32_t)VOC_THR_DEF);
#else
        voc_thr = (uint8_t)(s > 0 ? (voc_thr + 1u < VOC_THR_N ? voc_thr + 1u : voc_thr)
                                  : s < 0 ? (voc_thr ? voc_thr - 1u : 0u) : 2u);
#endif
        break;
    case MI_VTILT:                                     /* -3 .. +3 dB an octave (stops at the ends); OCT+ +1.0 */
        voc_tilt = (uint8_t)(s > 0 ? (voc_tilt + 1u < VOC_TILT_N ? voc_tilt + 1u : voc_tilt)
                                   : s < 0 ? (voc_tilt ? voc_tilt - 1u : 0u) : VOC_TILT_FLAT + 2u);
        break;
    case MI_VCOL:                                      /* 0 .. 100 % (stops at the ends); OCT+ 100 % */
        voc_colour = (uint8_t)(s > 0 ? (voc_colour + 1u < VOC_COLOUR_N ? voc_colour + 1u : voc_colour)
                                     : s < 0 ? (voc_colour ? voc_colour - 1u : 0u) : VOC_COLOUR_N - 1u);
        break;
    case MI_VBLEND:                                    /* right FILL, left SUM; OCT+ toggles */
        voc_blend = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !voc_blend);
        break;
    case MI_VNORM: {                                   /* FLAT, NORMAL, EMPHASIS (stops at the ends); OCT+ round */
        uint32_t r = voc_norm + voc_emsel;
        r = s > 0 ? (r < 2u ? r + 1u : 2u) : s < 0 ? (r ? r - 1u : 0u) : (r + 1u) % 3u;
        voc_norm = (uint8_t)(r != 0u), voc_emsel = (uint8_t)(r == 2u);
        break;
    }
    case MI_VMODE:                                     /* AUDIO, VOCODER (stops at the ends); OCT+ round; faded */
        if (hm_on)
            break;                                     /* (HARMONY on: the vocoder off, MODE AUDIO, locked) */
        voc_mode = (uint8_t)(s > 0 ? (voc_mode + 1u < VM_N ? voc_mode + 1u : voc_mode) : s < 0 ? (voc_mode ? voc_mode - 1u : 0u)
                                   : (voc_mode + 1u) % VM_N);
        break;
    case MI_VLVL:                                      /* -12 .. +18 dB (stops at the ends); OCT+ back to 0 dB */
        voc_level = (uint8_t)(s > 0 ? (voc_level + 1u < VOC_LEVEL_N ? voc_level + 1u : voc_level)
                                    : s < 0 ? (voc_level ? voc_level - 1u : 0u) : 4u);
        break;
    case MI_VDRY:                                      /* OFF, -30 .. 0 dB (stops at the ends); OCT+ round */
    case MI_VHF: {
        uint8_t *x = i == MI_VDRY ? &voc_dry : &voc_hf;
        *x = (uint8_t)(s > 0 ? (*x + 1u < VOC_MIX_N ? *x + 1u : *x) : s < 0 ? (*x ? *x - 1u : 0u) : (*x + 1u) % VOC_MIX_N);
        break;
    }
#endif
#if SMK_UAC_IN_PROBE && !SMK_UAC_PROBE
    case MI_UIN:                                       /* OFF, ON, TEST (stops at the ends); OCT+ round; at once */
        uin_mode = (uint8_t)(s > 0 ? (uin_mode < 2u ? uin_mode + 1u : 2u) : s < 0 ? (uin_mode ? uin_mode - 1u : 0u)
                                   : (uin_mode + 1u) % 3u);
        break;
#endif
    case MI_FRET:                                      /* right CARRY, left SLIP; OCT+ toggles */
        sq_carry = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !sq_carry);
        break;
    case MI_SRATE:                                     /* right 44.1, left 48; OCT+ toggles; re-plugged as LAYOUT */
        stem_rate = (uint8_t)(s > 0 ? (stem_rate < 3u ? stem_rate + 1u : 3u)   /* 48, 44.1, 48 / 16, 44.1 / 16 */
                             : s < 0 ? (stem_rate ? stem_rate - 1u : 0u) : (stem_rate + 1u) % 4u);
        break;
    case MI_SPAIR:                                     /* RET, DRUMS, T1, T2, T3 (stops at the ends); OCT+ back to RET;
                                                        * at once (the DAW's channel names: at the next plug) */
        smk_pair = (uint8_t)(s > 0 ? (smk_pair + 1u < SP_N ? smk_pair + 1u : smk_pair) : s < 0 ? (smk_pair ? smk_pair - 1u : 0u)
                                   : SP_RET);
        break;
    case MI_SFILT:                                     /* right LIGHT, left FULL; OCT+ toggles; at once */
        stem_light = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !stem_light);
        break;
    case MI_LIMIT:                                     /* right CLASSIC, left SOFT; OCT+ toggles */
        lim_classic = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !lim_classic);
        break;
    case MI_KLAY:                                      /* right SMK, left FM-1; OCT+ toggles. The rows' knobs move with it */
        knob_layout = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !knob_layout);
        knob_layout_apply();
        ui.force = 1;
        break;
    case MI_MODE:                                      /* right DAW, left SYNTH; OCT+ toggles (the menu stays up) */
        daw_set(s > 0 ? 1u : s < 0 ? 0u : !daw_on, 0);
        break;
    case MI_DCH:                                       /* 1..16 (stops at the ends); OCT+ steps round */
        daw_ch = (uint8_t)(s > 0 ? (daw_ch < 16u ? daw_ch + 1u : 16u) : s < 0 ? (daw_ch > 1u ? daw_ch - 1u : 1u)
                                 : daw_ch % 16u + 1u);
        break;
    case MI_LOCAL:                                     /* right ON, left OFF; OCT+ toggles */
        daw_local = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !daw_local);
        break;
    case MI_DMAP:                                      /* right USER, left DEFAULT; OCT+ toggles */
        daw_user = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !daw_user);
        break;
    case MI_KREL:                                      /* right RELATIVE, left ABSOLUTE; OCT+ toggles */
        daw_rel = (uint8_t)(s > 0 ? 1u : s < 0 ? 0u : !daw_rel);
        break;
    case MI_DEDIT:                                     /* OCT+: the map editor (DAW mode, CC MAP USER) */
        if (!s)
            daw_edit_open();
        break;
    case MI_DRESET:                                    /* OCT+ arms, OCT+ again within ~1.5 s: USER = DEFAULT */
        if (s)
            break;
        if (ui.arm != MI_ARM_RESET || !ui.arm_t) {
            ui.arm = MI_ARM_RESET;
            ui.arm_t = 90;
        } else {
            ui.arm = 0;
            daw_reset_user();
            ui_message("USER MAP RESET");
        }
        break;
    case MI_VEL:                                       /* DYNAMIC .. FIXED 127 (stops at the ends); OCT+ steps round */
        if (s > 0 && vel_mode + 1u < VEL_N)
            vel_mode++;
        else if (s < 0 && vel_mode > 0u)
            vel_mode--;
        else if (!s)
            vel_mode = (uint8_t)((vel_mode + 1u) % VEL_N);
        break;
#endif
    case MI_LIGHTS:
    case MI_KEYS: {                                    /* brighter / dimmer (stops at the ends); OCT+ steps round */
        uint8_t *v = i == MI_LIGHTS ? &lights_lvl : &lights_keys;
        uint32_t n = i == MI_LIGHTS ? LIGHTS_N : KEYS_N;
        if (s > 0 && *v + 1u < n)
            (*v)++;
        else if (s < 0 && *v > 0u)
            (*v)--;
        else if (!s)
            *v = (uint8_t)((*v + 1u) % n);
        if (i == MI_KEYS && lights_keys && !lights_lvl)
            lights_lvl = LIGHTS_LOW;                   /* keys lit need a level: the lowest */
        break;
    }
    case MI_LCLEAR:                                    /* (2.6) every learned CC: OCT+ */
        if (!s)
            ui_message(ml_clear_all() ? "LEARN CLEARED" : "NOTHING LEARNED");
        break;
    case MI_PANEL:                                     /* actions: OCT+ only */
        if (!s) {
            panel_setup();
            ui.force = 1;
        }
        break;
    case MI_ABOUT:
        if (!s) {
#if BOARD_SMK37
            cats_open(CATS_ABOUT);                     /* the cats, the build's name and version; then its page */
#else
            ui.menu = 2;
            ui.force = 1;
#endif
        }
        break;
#if BOARD_SMK37
    case MI_SAVER: {                                   /* right longer, left shorter (OFF first); OCT+ back to 5 MIN */
        int32_t v = s ? (int32_t)(cats_idle % CATS_IDLE_N) + s : (int32_t)CATS_IDLE_DEF;
        cats_idle = (uint8_t)(v < 0 ? 0 : v >= (int32_t)CATS_IDLE_N ? CATS_IDLE_N - 1u : (uint32_t)v);
        break;
    }
#endif
    default:
        break;
    }
}

/* menu: SELECT the section, KNOB 1..3 its settings, PRESETS the cursor, OCT+ ok, OCT- close (ABOUT -> the section) */
UI_SMALL static void menu_input(uint32_t pressed)
{
    int32_t s;
    uint32_t k, ok = (pressed >> panel.btn[B_OCTUP]) & 1u, back = (pressed >> panel.btn[B_OCTDN]) & 1u;
    uint32_t sel = ui.menu_sel % MI_NPOS, sec = mi_sec(sel), n = MS_FIRST[sec + 1u] - MS_FIRST[sec];
    if (back) {
        if (ui.menu == 2)
            ui.menu = 1, ui.force = 1;
        else
            menu_close();
        return;
    }
    if (ui.menu != 1) {
        enc_drop();
        return;
    }
    if ((s = panel_enc(EN_SELECT)) != 0) {             /* the section before / after (stops at the ends) */
        int32_t to = clamp((int32_t)sec + (s > 0 ? 1 : -1), 0, MS_COUNT - 1);
        if ((uint32_t)to != sec) {
            ui.menu_sel = MS_FIRST[to];
            ui.force = 1;
        }
        enc_drop();
        return;
    }
    if ((s = panel_enc(EN_PRESET)) != 0)               /* the cursor, round the section's rows */
        ui.menu_sel = (uint8_t)(MS_FIRST[sec] + (sel - MS_FIRST[sec] + (s > 0 ? 1u : n - 1u)) % n);
    for (k = 0; k < 4u; k++)
        if ((s = panel_enc(EN_K1 + k)) != 0 && k < n) {
            ui.menu_sel = (uint8_t)(MS_FIRST[sec] + k);   /* (the cursor follows the knob turned) */
            mi_set(MI_AT(MS_FIRST[sec] + k), s);
        }
    if (ok)
        mi_set(MI_AT(ui.menu_sel % MI_NPOS), 0);
    enc_drop();                                        /* swallow the rest while the menu is up */
}
