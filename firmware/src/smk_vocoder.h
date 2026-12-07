/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SMK_CEM
#define SMK_CEM 0                        /* (engines.c: smk_cem.h in the vocoder builds; the tests without it) */
#endif
/* SMK-37 audio track and vocoder (SMK_UAC_IN_PROBE builds: the vocoder candidate, smk37-devtools README "Candidate"
 * and vocoder-harmoniser-reference.md). The owner's design (2026-10-30): while HOME > USB > AUDIO IN is on, track 3 is
 * the AUDIO TRACK (SLOOP keeps four: two engine tracks, the audio track, the drums). Its sound, made in voice.c
 * track_render before the track's own chain (DIST, INSERT, SLICER, FILTER, LEVEL, PAN, the sends, the punch-ins, its
 * stem), is set by HOME > VOCODER > MODE:
 *   AUDIO    the computer's audio (usb.c, UIN_EP OUT), mono, dry: external audio in the mix with SLOOP's effects
 *   VOCODER  the vocoder, its carrier plain band-limited saws on track 3's notes (keys, sequencer, arp; voice.c
 *            voc_saw), through the track's ADSR and a resonant low-pass (HOME > CARRIER > CUTOFF, RESO; the track's
 *            ENV > FLT and LFO > FLT move it)
 * Track 3's engine has no part in it (2026-10-30, the owner's: an ENGINE carrier is gone): while AUDIO IN is on the
 * track shows AUDIO or VOCODER, not its engine, and its engine and presets cannot be changed (ui.c); its engine, sound
 * and values stay as they were for when AUDIO IN is off again.
 * A change of state (MODE, AUDIO IN) fades the track out and in again (~5 ms each way): no click.
 * The two cores (fx.c mix_block): the analysis (the voice's bank, its envelopes) runs on core 0 while core 1 renders
 * track 3 (the synthesis), a block apart: the synthesis takes the envelopes core 0 made the block before (0.7 ms, well
 * inside an envelope's ~3 ms attack). Core 1 renders track 3 with the drums (fx.c units_split): the vocoder whole on it
 * made core 0 wait for it a third of the time (2026-10-30, SYNTHS+RET, 18 voices shed a second).
 * The vocoder, after the Sennheiser VSM201:
 *   rate       the voice and the carrier down 2:1 to 22050 Hz (the VSM201's range is 100 Hz - 8 kHz), the output up
 *              2:1 again, through a half-band FIR (27 taps, 8 not zero; ~0.3 ms)
 *   analysis   the voice (mono, Q15, this block: voc_in, usb.c uin_block) through 20 band-passes at the VSM201's
 *              channel centres (smk_vocoder_tab.h, tools/gen_vocoder.py), 4th order (two sections: 12 dB an octave,
 *              a band's envelope stays its own), each full-wave rectified and smoothed (attack ~3 ms, release ~8 ms:
 *              the VSM201's 20 - 50 Hz channel low-passes)
 *   synthesis  the carrier through the same 20 band-passes (4th order: a bright carrier's strong fundamental stays
 *              out of the bands above it), each scaled by its band's envelope, summed; LEVEL the make-up gain
 *   HF         the VSM201's speech addition: the voice's own bands above 4 kHz (4560, 5570, 6780 Hz) added to the
 *              output, for the consonants (the owner chose it over the hiss generator, which was hissy and imprecise)
 *   DRY        the plain voice blended back (the VSM201's bypass)
 *   VOICE      the VSM201's voice mode detector (manual 3.5, 3.7): channel 19's envelope (5570 Hz) against a channel 0
 *              of its own, a low-pass below 1 kHz (two one-poles), compared: voiced while channel 0 is over twice
 *              channel 19 (hysteresis: unvoiced again under 1.4 x), unvoiced otherwise (a high sound alone, or none).
 *              AUTO: voiced, the saws into the synthesis bank; unvoiced, the internal noise instead (switched over
 *              ~3 ms: no click). VOICED / UNVOICED: the one always. The noise is level-matched to the saws (manual:
 *              "by means of a rectifier and modulator": the carrier's rectified level, ~50 Hz, times a noise with the
 *              rms a saw has over its mean), white or through the pink filter (CARRIER > NOISE)
 *   BRIDGE     the VSM201's silence bridging (manual 2.9, 3.7: pause filling, its sum control): the voice's level
 *              (rectified, unfiltered), in dB: 0 above THRESHOLD + 24 dB, rising to full as the voice falls to
 *              THRESHOLD (the log amplifier and inverter), full below it (the speech / pause detector: a pause); that
 *              value x BRIDGE added to every band's envelope (into the analysis low-passes): the saws play on through
 *              the pauses. With it on the detector no longer switches: the saws stay, the noise is added on unvoiced
 *              speech (manual 3.7)
 *   Both the detector and the pause value are worked out once a block (1.4 kHz) on core 0 with the analysis, handed
 *   over with the envelopes.
 * Fixed point: the band-passes Q30 coefficients on 64-bit products, rounded, their signals 4 bits above the input's
 * (a low, narrow band's recursion: truncation read 0.6 dB high at 145 Hz); the envelopes Q19. The track's scale: a
 * voice at full scale 2 x VOICE_FS (dsp.c); the voice (Q15) is put on it as one such voice. */
#include "smk_vocoder_tab.h"
/* the vocoder's loops in RAM (Mewcoder: the analysis, the synthesis, HQ's; the owner, 2026-11-21: planned after the
 * merge, done now). RAM and the flash are beyond a call: the callers go through VOC_FAR (as fx.c TAIL_FAR); flatten:
 * all they call inlined (build.py: .ram_hot calls only within itself). Mewcoder + Harmoniser: not (its RAM window is
 * full, and the vocoder is off while HARMONY is on) */
#if BOARD_SMK37 && SMK_VOC_LEAN && SMK_UAC_IN_PROBE && !SMK_HARM_BUILD
#define VOC_HOT __attribute__((section(".ram_hot"), noinline, used, flatten))
#define VOC_HQ_ATTR VOC_HOT
#define VOC_INL inline __attribute__((always_inline))   /* (what they call: never left a call out of RAM) */
static inline void *voc_far(void *p) { void *volatile q = p; return q; }
#define VOC_FAR(fn) ((__typeof__(&fn))voc_far((void *)&fn))
#else
#define VOC_HOT
#define VOC_HQ_ATTR __attribute__((noinline))
#define VOC_INL
#define VOC_FAR(fn) (fn)
#endif

#ifndef VOC_MAXN
#define VOC_MAXN 32u                     /* the largest block (CTL); even */
#endif
#define VOC_TRK 2u                       /* track 3: the audio track */
#if !SMK_UAC_PROBE
static uint8_t uin_mode;                 /* HOME > USB > AUDIO IN (usb.c): 0 OFF, 1 ON, 2 TEST; live, not kept */
#define VOC_AUDIO_ON (uin_mode != 0u)
#else
#define VOC_AUDIO_ON 0                   /* (the loopback probe: track 3 its engine; the input on the monitor) */
#endif
enum { VM_OFF, VM_SAW, VM_N };
static uint8_t voc_mode;                 /* MODE: VM_OFF (AUDIO: the dry audio), VM_SAW (VOCODER) */
static uint8_t voc_cut = 127;            /* CARRIER > CUTOFF, RESO: the saws' low-pass (0 .. 127, dsp.c tsvf_coef) */
static uint8_t voc_res;
/* SETUP and the input's routing (vocoder-ui-spec.md §7i-2, §7j; HOME > SETUP; kept: project.c vocset rsv[1], smkset
 * spare). SETUP: which tracks render beside the audio track (FULL: all, as before) and the synthesis' rate (HQ: 44.1
 * kHz, voc_process_hq, in every SETUP but FULL). IN L / IN R: where each USB channel goes; one layer for every user of
 * the input (track 3, the carrier, T1 / T2 as audio tracks; the harmoniser later): usb.c uin_block splits the two
 * channels into a buffer a destination (uin_dst), summed where both go to one (both TRACK 3: L + R averaged, as
 * before). All only while AUDIO IN is on */
enum { VSU_FULL, VSU_DRUMS, VSU_SYNTH, VSU_ALONE, VSU_N };   /* FULL, VOC + DRUMS, VOC + SYNTH, VOC ALONE */
#if SMK_MESH_BUILD
/* Mewcoder Mesh (mesh-audit.md §8.2, the owner 2026-12-03: each input routed on its own, every value valid): IN 1 / IN 2
 * VOICE > VOC (VR_T3: the vocoder's modulator), LINE (VR_T2: track 2 plays it through the LINE's filters), VOICE > HARM
 * (VR_HARM: the harmoniser's input), VOICE > BOTH (VR_VOX: whichever unit heads the chain, both in PARALLEL; mesh_vox),
 * CARRIER (the external carrier), OFF. VR_T1 is never offered (track 1 is the harmoniser's). The values the stored
 * routes had keep their meaning */
enum { VR_T3, VR_CARR, VR_T1, VR_T2, VR_OFF, VR_HARM, VR_VOX, VR_MSX, VR_N };   /* (VR_MSX, 2026-12-07: IN > MS, the
                                                           * input inside the MS voice, ms_voice.c ms_render) */
enum { UD_T3, UD_CARR, UD_T1, UD_T2, UD_HARM, UD_VOX, UD_MSX, UD_N };
#define MESH_RT_N 7u                     /* the routes as the menu steps them and the editor lists them (mesh_id.h NM_RT) */
static const uint8_t MESH_RT_ORD[MESH_RT_N] = {VR_VOX, VR_T3, VR_HARM, VR_MSX, VR_T2, VR_CARR, VR_OFF};
#elif SMK_HARM_BUILD
enum { VR_T3, VR_CARR, VR_T1, VR_T2, VR_OFF, VR_HARM, VR_N };   /* IN L / IN R: TRACK 3, CARRIER, T1, T2, OFF,
                                                               * HARMONY (2026-11-12, last: the stored values kept) */
enum { UD_T3, UD_CARR, UD_T1, UD_T2, UD_HARM, UD_N };         /* the destinations' buffers */
#else                                                          /* (Mewcoder: no HARMONY route; a save's 5 reads as
                                                                * TRACK 3, as Mewcoder v0.1 read it) */
enum { VR_T3, VR_CARR, VR_T1, VR_T2, VR_OFF, VR_N };
#define VR_HARM VR_N                                           /* (never a route) */
enum { UD_T3, UD_CARR, UD_T1, UD_T2, UD_N };
#define UD_HARM UD_N
#endif
/* a route's buffer (usb.c uin_block; UD_N: none) */
#if SMK_MESH_BUILD
#define VOC_UDST(r) ((r) == VR_HARM ? (uint32_t)UD_HARM : (r) == VR_VOX ? (uint32_t)UD_VOX : (r) == VR_MSX ? (uint32_t)UD_MSX : \
                     (r) == VR_OFF ? (uint32_t)UD_N : \
                     (uint32_t)(r))
#else
#define VOC_UDST(r) ((r) == VR_HARM ? (uint32_t)UD_HARM : (r) == VR_OFF ? (uint32_t)UD_N : (uint32_t)(r))
#endif
static uint8_t voc_setup, voc_inl, voc_inr;
static uint8_t hm_on;                    /* HOME > HARMONY: track 1 the harmoniser (smk_harm.h; kept, project.c vocset) */
static uint8_t voc_gdel;                 /* GATE DELAY (external carrier): 0 .. 10, x 5 ms */
/* SETUP > CARRIER (2026-11-11, the owner): the built-in saws, AUTO (one; two in VOC ALONE), 1 SAW, 2 SAWS (not in FULL:
 * it does not fit), or EXT L / EXT R (shown from IN L / IN R = CARRIER, set there by choosing it: ui_menu.c) */
enum { VCS_AUTO, VCS_ONE, VCS_TWO, VCS_N };
static uint8_t voc_saws;
#define VOC_PAIR (((voc_saws % VCS_N == VCS_AUTO && VOC_SETUP_ON == VSU_ALONE) ||                                 \
                   (voc_saws % VCS_N == VCS_TWO && VOC_SETUP_ON != VSU_FULL)) && !(voc_dbg & 2u))
static uint8_t voc_hq;                   /* the synthesis' rate now (latched at a reset, voc_state): 1 HQ */
static uint8_t voc_dbg;                  /* (console "setup dbg N": bit 0 no HQ, bit 1 no two saws, bit 2 two
                                          * saws in every SETUP; 0 at boot) */
static int16_t uin_dst[UD_N][VOC_MAXN];  /* this block's input a destination (usb.c uin_block); [UD_T3] is the voice */
#define voc_in (uin_dst[UD_T3])
#if SMK_MESH_BUILD
/* CHAIN (mesh-audit.md §9.4, the owner 2026-12-03): both units on, one feeds the other, one block (32 samples, 0.7 ms)
 * apart. VOC > HARM: track 3's output (the vocoder, after its LEVEL) into the harmoniser's input, track 3 not heard
 * itself; HARM > VOC: the harmoniser's output (track 1's lane, after its LEVEL) into the vocoder's voice, track 1 not
 * heard. A tap writes this block's buffer on whichever core mixes the track; mesh_chain (core 0, the next block's start,
 * before either core's units) adds it to the other unit's input. SRAM is not cached: both cores see the buffer as
 * written. PARALLEL, one unit or AUDIO IN off: no chain, nothing tapped */
enum { MCH_OFF, MCH_VH, MCH_HV };
static int16_t mesh_cb[2][VOC_MAXN] __attribute__((section(".pool")));   /* (.bss is full: the pool, zeroed at boot) */
static uint8_t mesh_cw, mesh_ch;         /* the buffer the taps write this block; this block's chain (MCH_*) */
static void mesh_chain(uint32_t n);      /* (ms_voice.c) */
/* MS > HARM (mesh-ui-spec.md §11, 2026-12-07): track 3's mix copies its MS voice (ms_dry, at the send) here; mesh_chain
 * adds the last block's to the harmoniser's input (one block late, as CHAIN's taps) */
static int16_t mesh_mh[2][VOC_MAXN] __attribute__((section(".pool")));   /* (zeroed in ms_init) */
static int32_t mh_glv;                   /* (MS > HARM's level, glided: fx.c track 3's mix) */
static int32_t ms_harmlv(void);          /* (ms_voice.c: MS > HARM, 0..127) */
static inline void mesh_htap(uint32_t i, int32_t x)   /* a sample of the MS voice at MS > HARM's level (as mesh_ctap) */
{
    int32_t v = clamp(x >> 4, -95998, 95998);
    mesh_mh[mesh_cw & 1u][i & (VOC_MAXN - 1u)] = (int16_t)clamp((v * 22370) >> 11, -32768, 32767);
}
/* the stems' pairs (§11.6): USB LAYOUT's fourth (usb.c UL_DRY, PER UNIT's descriptor) is AUTO or CUSTOM (mesh_pcust);
 * CUSTOM's pairs their sources; kept in Mesh's settings (mesh_store.c mset.rsv). fx.c mesh_outs builds them */
enum { PS_WET, PS_DRY, PS_FX, PS_VOC, PS_HARM, PS_MS, PS_LINE, PS_MSLN, PS_VH, PS_OFF, PS_N };   /* (a split pair, MS|LINE
                                                           * VOC|HARM: each side one, mono; IN 1 | IN 2 is DRY) */
static const char *const NM_PSRC[PS_N] = {"WET", "DRY", "FX", "VOC", "HARM", "MS", "LINE", "MS|LINE", "VOC|HARM", "OFF"};
static uint8_t mesh_pcust, mesh_pair[3] = {PS_VOC, PS_HARM, PS_MSLN};
static uint8_t mo_now[3] = {PS_VOC, PS_HARM, PS_MS};      /* what each pair carries now (fx.c mesh_outs: the menu, the editor) */
static inline void mesh_ctap(uint32_t i, int32_t x)   /* a sample of the head unit's output: the track's scale to int16
                                                       * (VOC_VS's inverse, as fx.c hm_in1) */
{
    int32_t v = clamp(x >> 4, -95998, 95998);
    mesh_cb[mesh_cw & 1u][i & (VOC_MAXN - 1u)] = (int16_t)clamp((v * 22370) >> 11, -32768, 32767);
}
/* bank A's MS LEVEL (ROADMAP item 14): the MS voice dry, taken before the vocoder (VOC on or off), mixed on track 3
 * after its LEVEL (VOC: the vocoded voice only) at its own level, glided; its own meter. Written by track 3's render
 * (voice.c), read by its mix (fx.c) on the same core, in turn (mix_part_run) */
static int32_t ms_dry[VOC_MAXN] __attribute__((section(".pool")));
static uint8_t ms_dry_ok;                /* (voice.c: ms_dry is this block's; fx.c mesh_outs clears it) */
static struct { int32_t glv, pk, vpk, mute; } msd __attribute__((section(".pool")));   /* (the glide; MS's and VOC's
                                          * peaks; HOME's MS lane MUTE: the glide to nothing, item 4) */
static int32_t ms_drylv(void);           /* (ms_voice.c: MS LEVEL, 0..127) */
static void ms_pins(void);
/* HOME's VOC and HARM lane MUTEs (bit 0 VOC, bit 1 HARM; mesh-ui-spec.md §11.7's level rule): what the lane outputs
 * fades (fx.c gain_next), its track still plays. Not the tracks' P_MUTE: that refuses notes (voice.c trk_note_on), so a
 * muted VOC lane stopped the carrier and the vocoder went silent (the owner's unit, 2026-12-07) */
static uint8_t mesh_lmute;
#define MESH_LMUTED(t) (((t) == &trk[VOC_TRK] && (mesh_lmute & 1u)) || ((t) == &trk[0] && (mesh_lmute & 2u)))
/* the filter slots (mesh_slots.h, ROADMAP item 8): msl_where bit a (MSA_*) while a slot is on place a (ms_pins, every
 * block), so the places' hooks cost a test while none is */
static uint8_t msl_where;
static int32_t ms_send(uint32_t rev);    /* (ms_voice.c, item 9: the dry MS voice's STG / REV SEND, 0..127) */
static void msl_carrier(int32_t *x, uint32_t n);
static void msl_input(uint32_t n);
static const int32_t *msl_mono(uint32_t a, int32_t *x, uint32_t n);
static const int32_t *msl_stereo(uint32_t a, int32_t *l, int32_t *r, uint32_t n, int q15);
static void msl_main(int post, int32_t *l, int32_t *r, int32_t *sd, uint32_t n);
#define MSW_CARR 1u                      /* (msl_where's bits: 1 << MSA_*, mesh_id.h) */
#define MSW_INPUT 2u
#define MSW_VOC 3u
#define MSW_HARM 4u
#define MSW_MAIN 5u
#endif
#define UIN_DST 1                        /* (usb.c: the destinations are here) */
/* SETUP > TRIM L / TRIM R (2026-11-11, the owner: "the input levels is the key"; the voice came in at -4 dBFS peaks):
 * each side's level before its route, -18 .. +6 dB in 1 dB steps (index 18: 0 dB, exact: x 4096 >> 12), saturated to
 * 16 bits; and its meter (uin_pk: |sample| after the trim, the largest since the menu last read it) */
#define VOC_TRIM_N 25u
#define VOC_TRIM_0 18u
static const uint16_t VOC_TRIM_Q12[VOC_TRIM_N] = {516, 579, 649, 728, 817, 917, 1029, 1154, 1295, 1453, 1631, 1830, 2053,
                                                  2303, 2584, 2900, 3254, 3651, 4096, 4596, 5157, 5786, 6492, 7284, 8173};
static uint8_t voc_trim[2] = {VOC_TRIM_0, VOC_TRIM_0};   /* L, R */
static uint16_t uin_pk[2];
#if SMK_MESH_BUILD                       /* Mesh: no SETUP (mesh-audit.md L1). Track 1 renders only as the harmoniser, track 2
                                          * only as the LINE, the drums never: VOC ALONE's skips, whatever the input */
#define VOC_SETUP_ON ((uint32_t)VSU_ALONE)
#else
#define VOC_SETUP_ON (VOC_AUDIO_ON ? voc_setup % VSU_N : (uint32_t)VSU_FULL)
#endif
#define VSU_UDR 8u                       /* (the drums' bit: fx.c U_DRUMS, asserted there) */
#define VSU_SKIP(s) ((s) == VSU_DRUMS ? 3u : (s) == VSU_SYNTH ? VSU_UDR : (s) == VSU_ALONE ? 3u | VSU_UDR : 0u)
#define VOC_ROUTE(r) (VOC_AUDIO_ON ? (r) % VR_N : (uint32_t)VR_T3)
/* track k (0, 1) plays an input: IN L or IN R goes to it, in every SETUP (the filter build, cem-filter-spec.md §6, the
 * owner's original requirement: routing an input to a track overrides its synth; SETUP decides only which of the other
 * tracks run). T1 not while HARMONY is on: it is the harmoniser, smk_harm.h */
#if SMK_MESH_BUILD                       /* Mesh: track 2 is the LINE (an input routed LINE), track 1 never an input track */
#define VOC_TRK_IN(k) ((k) == 1u && (VOC_ROUTE(voc_inl) == VR_T2 || VOC_ROUTE(voc_inr) == VR_T2))
#elif SMK_CEM
#define VOC_TRK_IN(k) (!((k) == 0u && hm_on) && (VOC_ROUTE(voc_inl) == VR_T1 + (k) || VOC_ROUTE(voc_inr) == VR_T1 + (k)))
#else
#define VOC_TRK_IN(k) ((VSU_SKIP(VOC_SETUP_ON) >> (k) & 1u) && !((k) == 0u && hm_on) && \
                       (VOC_ROUTE(voc_inl) == VR_T1 + (k) || VOC_ROUTE(voc_inr) == VR_T1 + (k)))
#endif
#define VOC_EXT_CARR (VOC_ROUTE(voc_inl) == VR_CARR || VOC_ROUTE(voc_inr) == VR_CARR)
#if SMK_MESH_BUILD
/* which units a route reaches (ROADMAP item 16, input routing made plain): bit 0 the vocoder, 1 the harmoniser, 2 the
 * LINE; and which inputs a unit hears (bit 0 IN 1, bit 1 IN 2): HOME's lanes, the INPUT menu's guide */
static uint32_t mesh_dest(uint32_t r)
{
    r = VOC_ROUTE(r);
    return r == VR_VOX ? 3u : r == VR_T3 ? 1u : r == VR_HARM ? 2u : r == VR_T2 ? 4u : r == VR_MSX ? 8u : 0u;   /* (bit 3:
                                                           * the MS voice, IN > MS) */
}
static uint32_t mesh_unit_in(uint32_t u)
{
    uint32_t b = 1u << u;
    return ((mesh_dest(voc_inl) & b) ? 1u : 0u) | ((mesh_dest(voc_inr) & b) ? 2u : 0u);
}
#endif
/* the units the SETUP turns off (fx.c voc_setup_block): want at once (no new notes there: voice.c trk_note_on; their
 * notes released), skip once their release has had VOC_SKIP_WAIT blocks (~0.4 s); bit k track k, bit NPART the drums */
static uint8_t voc_skip, voc_skip_want, voc_skip_su;   /* (voc_skip_su: the SETUP's own part of voc_skip_want) */
static uint16_t voc_skip_wait;
#define VOC_SKIP_WAIT 550u
static int32_t voc_tin_g[2];             /* T1 / T2 playing an input: its fade (~5 ms), Q15 */
static int32_t voc_xgate, voc_xhold;     /* the external carrier's gate (Q15) and its GATE DELAY left (samples) */
static uint8_t voc_xheld;                /* (a track 3 note held this block: voice.c) */
enum { VV_AUTO, VV_VOICED, VV_UNVOICED, VV_N };
static uint8_t voc_vmode;                /* CARRIER > VOICE: the VSM201's VOICE MODE (AUTOMATIC, VOICED / UNVOICED ONLY) */
static uint8_t voc_pink;                 /* CARRIER > NOISE: WHITE, PINK (the PINK FILTER switch), SOFT (2026-11-03: a saw's
                                          * -6 dB an octave, a one-pole low-pass at ~200 Hz, back to white's rms) */
#define VOC_NOISE_N 3u
#define VOC_SOFT_A 30953                 /* (exp(-2 pi 200 / 22050), Q15) */
#define VOC_SOFT_G 194000                /* (sqrt((1 + a) / (1 - a)) = 5.92, Q15: the rms back to white's) */
static uint8_t voc_bridge;               /* SILENCE > BRIDGE: OFF, -48 .. 0 dB in 3 dB steps (voc_br_q15); the manual's
                                          * basic: off */
#define VOC_BR_N 18u
static int32_t voc_br_q15(uint32_t k)    /* BRIDGE k's gain, Q15: 0 dB, 3 dB less a step down (no table) */
{
    int32_t g = 32767;
    uint32_t j;
    if (!k)
        return 0;
    for (j = k; j < VOC_BR_N - 1u; j++)
        g = (int32_t)(((int64_t)g * 23198) >> 15);       /* -3 dB */
    return g;
}
#if SMK_MESH_BUILD                        /* SILENCE > THRESHOLD in 1 dB steps, -54 .. -24 dB (the owner, 2026-12-07: "large
                                          * jumps" in 6 dB) */
#define VOC_THR_N 31u
#define VOC_THR_DEF 12u                  /* (-42 dB) */
#define VOC_THR_DBV(t) (-54 + (int32_t)((t) % VOC_THR_N))
#else
#define VOC_THR_N 6u
#define VOC_THR_DEF 2u
static const int8_t VOC_THR_DB[VOC_THR_N] = {-54, -48, -42, -36, -30, -24};
#define VOC_THR_DBV(t) VOC_THR_DB[(t) % VOC_THR_N]
#endif
static uint8_t voc_thr = VOC_THR_DEF;    /* SILENCE > THRESHOLD: VOC_THR_DBV(); the speech / pause detector's */
/* BRIDGE TONE (the owner's, beyond the VSM201; smk37-devtools vocoder-ui-spec.md §7a): in a pause each band carries
 * the input's own envelope (COLOUR) and the bridge (BRIDGE, tilted per band: TILT), added (SUM) or the larger (FILL) */
static uint8_t voc_tilt = VOC_TILT_FLAT + 2u;   /* TILT: VOC_TILT_Q12[], -3 .. +3 dB an octave (default +1.0) */
static uint8_t voc_colour = 10;          /* COLOUR: 0 .. 10 (x 10 %): the envelopes in a pause; 0: the bands rest */
static uint8_t voc_blend;                /* BLEND: 0 SUM, 1 FILL */
static uint8_t voc_norm;                 /* NORMAL: 0 OFF (the default: the bands summed flat, as b0dde1c), 1 ON (the
                                          * VSM201's NORMAL weights, VOC_B0S: lows +4.7 dB, top -6 dB; vocoder-ui-spec.md
                                          * §7a: it took the presence the owner missed) */
#define VOC_COLOUR_N 11u
/* MOD WHEEL (VOCODER) (2026-11-06, the owner: the wheel's vibrato does not suit the carrier): 0 VIBRATO (the default, as
 * before), 1 BRIDGE TILT (wheel up: from TILT to +3 dB an octave), 2 NOISE BLEND (wheel up: from NOISE BLEND to the
 * carrier, no noise); while track 3 is selected, as the wheels act (voice.c sets voc_mw); kept (project.c rsv[0]) */
#define VOC_MWA_N 3u
static uint8_t voc_mwa;
static uint8_t voc_mw;                   /* (the wheel on the vocoder, 0 .. 127: 0 unless assigned and track 3 selected) */
#define VOC_REST_N 2205u                 /* COLOUR 0: the bands rest after 50 ms below THRESHOLD (44.1 kHz samples): ~6 of
                                          * the envelopes' release (~8 ms), each band then ~50 dB under where it began */
/* SILENCE > AGC: the carrier AGC's ceiling (mean |x|, the track's scale; vocoder-ui-spec.md §7a). OFF (the default,
 * 2026-11-01: at FULL the unit's summed carrier, the sequence and chords on track 3, sat at 25000 .. 45000 and the gain
 * at -4 .. -8.6 dB the whole time: chords could not stack or cut through), PEAKS (the hottest stacks only), LIGHT (~2 dB
 * on that playing), FULL (a saw voice at velocity ~85 passes, mean ~16000; one at full ~2.5 dB down, a chord to it) */
#define VOC_AGC_N 4u
static uint8_t voc_agc;
static const int32_t VOC_AGC_TQ[VOC_AGC_N] = {0, 48000, 32000, 18000};
#define VOC_BR_Q15 6300                  /* the bridging at full: the saws out at their own level (LEVEL 0 dB; every band
                                          * open at once: + 14.3 dB, measured, tests/smk_vocoder_test.c) */
#define VOC_PINK_Q15 11105               /* the pink filter's rms over white: 2.95 (Kellet's, at 22050 Hz): back to 1 */
static uint8_t voc_level = 4;            /* LEVEL: -12 .. +18 dB in 3 dB steps (default 0 dB: what the first listening
                                          * set at +16 .. 18 of the old scale) */
/* DRY and HF: OFF, -30 .. 0 dB in 3 dB steps (2026-11-11, the owner: "-18 is still pretty audible"; before: OFF, -18,
 * -12, -6, 0 dB, their values kept bit for bit: VOC_MIX_OLD maps a setting saved on that scale, project.c) */
#define VOC_MIX_N 12u
#define VOC_HF_DEF 7u                    /* (-12 dB, as before) */
static uint8_t voc_dry;                  /* DRY: OFF */
static uint8_t voc_hf = VOC_HF_DEF;      /* HF (speech addition) */
#define VOC_LEVEL_N 11u
static const int32_t VOC_LV_Q8[VOC_LEVEL_N] = {511, 722, 1020, 1441, 2035, 2875, 4061, 5737, 8104, 11447, 16170};
#if SMK_MESH_BUILD
/* Mesh: the vocoded voice +10 dB at every LEVEL (2026-12-07, ROADMAP next build item 2: host, the owner's 205 values,
 * a voice on IN 2 and one key, TRANSPOSE 0: the vocoded voice 16 dB under the voice in (-6 dB with a chord); on the unit
 * it needed +25 dB in Live). Now ~6 dB under it for one key, ~4 over for three; LEVEL adds up to +18 */
#define VOC_LV(i) ((VOC_LV_Q8[i] * 809) >> 8)
#else
#define VOC_LV(i) VOC_LV_Q8[i]
#endif
static const int32_t VOC_MIX_Q15[VOC_MIX_N] = {0, 1036, 1464, 2067, 2920, 4125, 5827, 8231, 11626, 16423, 23197, 32767};
static const uint8_t VOC_MIX_OLD[5] = {0, 5, 7, 9, 11};   /* (the old scale's OFF, -18, -12, -6, 0 dB on this one) */
#define VOC_VS(x) ((int32_t)(((int64_t)(x) * VOICE_FS) >> 14))   /* the voice (Q15) on the track's scale */
#define VOC_XMAX ((1 << 23) - 1)         /* the output's ceiling (-2^22 .. -3 x 2^20 read as the ROM's addresses
                                          * 0xFFC00000.., which the build's image check refuses: 2^23 is clear) */
#define VOC_HF0 17u                      /* the speech addition's first band (4560 Hz) */
/* the vocoder page (ui_vpage.c, vocoder-ui-spec.md §4-6): the VSM201's channel controls and selectors. The channels'
 * values are stored, saved and drawn; their DSP is the next build's. The selectors' defaults keep the sound as before
 * (BYPASS SPEECH with DRY OFF, BRIDGING SUM, ADDITION SUM). Positions 0 .. 100 as a pot's: EMPHASIS 50 = NORMAL's
 * (0 dB), 100 = +12 dB, 0 = OFF; ADDITION 100 = 0 dB, 50 = -12 dB (neutral), 0 = OFF; BRIDGING 0 .. 100 % */
#define VOC_CH 20u
#define VOC_PAIRS 10u                    /* (bridging: one control a pair, 1/2 .. 19/20) */
enum { VF_EMPH, VF_ADD, VF_BRG, VF_N };  /* a channel's function: the knob's and the bar lit */
enum { VB_OFF, VB_REPL, VB_SPEECH, VB_N };   /* BYPASS: off, REPLACEMENT (the carrier dry: the next build), SPEECH */
enum { VS_OFF, VS_SUM, VS_IND, VS_N };   /* BRIDGING, ADDITION: off, the SUM control, INDIVIDUAL (the next build: as SUM) */
typedef struct {
    uint32_t mute;                       /* bit per channel */
    uint8_t emph[VOC_CH], add[VOC_CH], brg[VOC_PAIRS], fn[VOC_CH];   /* (brg[n]: pair n (channels 2n+1/2n+2), on
                                                                     * channel n+1's knob: the VSM201's P1..P10) */
    uint8_t byp, brsel, addsel, actl, have, nzc;   /* BYPASS, BRIDGING, ADDITION, AUTOCONTROL; nzc: NOISE BLEND as the share
                                                   * taken off, 0 .. 100 (0: 100 %, as before; the byte spare before it) */
} vocpg_t;
static vocpg_t vpg = {0, {50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50},
                      {50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50},
                      {0}, {0}, VB_SPEECH, VS_SUM, VS_SUM, 0, 1, 0};
/* TILT and NOISE BLEND as the mod wheel moves them (MOD WHEEL (VOCODER)): the wheel down, the menu's */
static uint32_t voc_tilt_now(void)
{
    uint32_t tl = voc_tilt % VOC_TILT_N;
    return voc_mwa == 1u ? tl + (VOC_TILT_N - 1u - tl) * voc_mw / 127u : tl;
}
static uint32_t voc_nzc_now(void)
{
    uint32_t nz = vpg.nzc > 100u ? 100u : vpg.nzc;
    return voc_mwa == 2u ? nz + (100u - nz) * voc_mw / 127u : nz;
}
static uint8_t voc_emsel;                /* VOCODER EMPHASIS (with NORMAL): the channels' emphasis on NORMAL's weights */
/* the channels' gains from their positions (a pot's: the square): EMPHASIS Q12, 50 = 1.0 (4096), 100 = 4.0 (+12 dB),
 * 0 = OFF; ADDITION Q15, 100 = 1.0, 50 = 0.25 (-12 dB) */
static inline int32_t voc_emph_q12(uint32_t p) { return (int32_t)(p * p * 4096u / 2500u); }
static inline int32_t voc_add_q15(uint32_t p) { return (int32_t)(p * p * 32767u / 10000u); }
/* the synthesis bank's first sections' gains this block (voc_chan_block): NORMAL's weights (or none), times each
 * channel's EMPHASIS (VOCODER EMPHASIS) and 0 when muted; the constant tables themselves when nothing is applied (the
 * output as before, bit for bit) */
static int32_t voc_ga[VOC_CH];
static const int32_t *voc_bap = VOC_B0;
/* AUTOCONTROL (the VSM201's input AGC): the analysis's input gain, Q12, -12 .. +12 dB, towards the voice's level at
 * VOC_ACT; the analysis only (DRY is the voice as it came). 2026-11-11 (the owner: "out of control. boomy / peaky",
 * vocoder-ui-spec.md §7l): the level it reads through a high-pass (~150 Hz: breath, plosives and the room's low end do
 * not set it); down in ~3 ms as before, up slowly (~0.75 s) and only while the voice is within ~15 dB of the aim (a gap
 * between syllables no longer winds it up); the gain kept finer (Q20) so the slow rise still moves. Tuned on the owner's
 * recorded voice (host replay of the firmware's analysis), its level -6 .. +8.5 dB: the loud peaks (p90 of 100 ms) near
 * -10 dBFS, the manual's level, within 3 dB of each other; the gain moving 4 .. 16 dB a second (before: 120 .. 180, the
 * voice pushed to +5 .. +12 dBFS) */
#ifndef VOC_ACT
#define VOC_ACT 60000                    /* (the voice's mean |x| aimed at, high-passed, the analysis's scale: full 2^19) */
#endif
#ifndef VOC_ACT_UP
#define VOC_ACT_UP 1024                  /* (the rise: 1 / 1024 of the way a block, 1378 blocks a second: ~0.75 s) */
#endif
#ifndef VOC_ACT_WIN8
#define VOC_ACT_WIN8 45                  /* (rising only while the level x 45 / 8 (5.6: 15 dB) reaches the aim) */
#endif
#define VOC_ACT_HPK 2740                 /* (the level's high-pass: a one-pole at ~150 Hz, 22.05 kHz, Q16) */
#define VOC_ACG_LO 1029                  /* (-12 dB, Q12) */
#define VOC_ACG_HI 16306                 /* (+12 dB, Q12) */
static int32_t voc_acg = 4096, voc_acgq = 4096 << 8;   /* (Q12; Q20) */

#define VOC_HN 32u                       /* the half-band's history at 44.1 kHz (27 taps), a power of two */
#define VOC_ON 16u                       /* the decimated outputs' history (the interpolator's: 2 HB), a power of two */
_Static_assert(VOC_HN >= 4u * VOC_HB && VOC_ON >= 2u * VOC_HB && !(VOC_HN & (VOC_HN - 1u)) && !(VOC_ON & (VOC_ON - 1u)),
               "the half-band's rings: powers of two, each its span");
/* a band's two sections' state: x its input, y the first's output (the second's input: its history is y's, kept once), z
 * the second's; each the last two */
typedef struct { int32_t x1, x2, y1, y2, z1, z2; } voc_bq;
/* the smoother envelopes (the owner, 2026-11-20, from the listening set vocoder-listening B: the new default sound, every
 * SETUP): a second one-pole, ~60 Hz at 22.05 kHz, after each band's envelope: the full-wave rectifier's ripple on the
 * bands below 1 kHz halves (8-17 % -> 4-8 %, measured on a held low vowel), the words' attacks ~3 ms later */
#define VOC_ENV2_K 1111                  /* (Q16: 1 - exp(-2 pi 59.5 / 22050)) */
static struct {                          /* the analysis (core 0, fx.c mix_block): the voice */
    voc_bq a[VOC_NB];                    /* the bands */
    int32_t env[VOC_NB];                 /* the band envelopes, Q19 */
    int32_t env2[VOC_NB];                /* .. smoothed again (VOC_ENV2_K): what the synthesis gets */
    int32_t vh[VOC_HN];                  /* the last samples at 44.1 kHz (the decimator) */
    uint32_t hw;
    int32_t peak_in;
    int32_t lp1, lp2, env0, envs;        /* channel 0 (two one-poles, its envelope), the voice's level (unfiltered) */
    int32_t hpl, enva;                   /* AUTOCONTROL's level: the high-pass's low part, its envelope (only while on) */
    uint8_t voiced;                      /* the detector's state (hysteresis) */
    int32_t acg_now;                     /* AUTOCONTROL's gain as the last block ended (Q12): each block ramps from it */
    uint8_t rest, rest_zero;             /* the bands resting (SILENCE > ANALYSIS); voc_ab buffers still to clear */
    int32_t psm;                         /* BRIDGE MODE FOLLOW: the pause value, moved at the bands' times */
    uint32_t quiet;                      /* samples below THRESHOLD in a row */
    uint32_t blocks, uv_blocks, pause_blocks, rest_blocks;   /* (the console) */
} voa;
/* what the analysis hands the synthesis: each 22.05 kHz sample's envelopes (Q15) and speech addition; two, a block
 * apart (voc_aw: the one core 0 writes this block, set before core 1's job starts; core 1 reads the other) */
static struct {
    int32_t env[VOC_MAXN / 2u][VOC_NB];
    int32_t hf[VOC_MAXN / 2u];
    int32_t pause;                       /* the pause-filling value, Q15 (0 at strong speech, full in a pause) */
    uint8_t unvoiced, speech;            /* the detector; the speech / pause detector */
} voc_ab[2];
static uint8_t voc_aw;
static struct {                          /* the synthesis (track 3's core): the carrier */
    voc_bq b[VOC_NB];                    /* the bands */
    int32_t ch[VOC_HN];                  /* the carrier's last samples at 44.1 kHz (the decimator) */
    int32_t oh[VOC_ON];                  /* the vocoded samples at 22.05 kHz (the interpolator) */
    uint32_t hw, ow;                     /* samples written into ch, into oh */
    int32_t hh[VOC_ON];                  /* (HQ) the speech addition at 22.05 kHz, up 2:1 to the bank's 44.1 */
    uint32_t hhw;
    uint32_t blocks;                     /* (the console) */
    int32_t peak_out;
    int32_t cenv, uvg;                   /* the carrier's rectified level (the noise's), the noise's share (Q15) */
    int32_t agc_env, agc_g;              /* the carrier AGC: its level (mean |x|), its gain (Q15, 1.0 = 32767) */
    int32_t bk[VOC_NB], cf;              /* BRIDGE TONE as the last block ended: each band's bridge, COLOUR's factor (the
                                          * next block ramps from them: no zipper) */
    int32_t bfa, lsp, lgap;              /* BRIDGE MODE FOLLOW: the bridge's gain taken off (Q15, 0: BRIDGE's own), the
                                          * words' and the gaps' level (mean |x| a sample) */
    int32_t pk0, pk1, pk2;               /* the pink filter */
    int32_t sf;                          /* the SOFT noise's low-pass */
    uint32_t rnd;
} voc;
/* the audio track's state: 0 the engine (AUDIO IN off), 1 + MODE; the one playing (cur) and its fade (Q15) */
static uint8_t voc_cur;
static int32_t voc_xg = 32767;

/* one band-pass section of band k at 22.05 kHz, rounded; b0 its input gain (the host test: the analysis bank's response) */
static inline int32_t voc_sec(int32_t x, int32_t b0, int32_t *x1, int32_t *x2, int32_t *y1, int32_t *y2, uint32_t k)
{
    int64_t a = (int64_t)b0 * (x - *x2) + (int64_t)VOC_C1[k] * *y1 - (int64_t)VOC_A2[k] * *y2 + (1 << 29);
    int32_t y = (int32_t)(a >> 30);
    *x2 = *x1, *x1 = x, *y2 = *y1, *y1 = y;
    return y;
}
/* ENVELOPE > ATTACK, RELEASE (2026-11-11, the owner: "syllable edges are very sharp"): the 20 bands' envelopes only (the
 * detectors keep theirs); index 0 the VSM201-fast times as before (VOC_ENV_ATT / REL), bit for bit. One-pole Q16 a
 * 22.05 kHz sample: 1 - exp(-1 / (t x 22050)) */
#define VOC_EATT_N 6u
#define VOC_EREL_N 6u
static const uint16_t VOC_EATT_K[VOC_EATT_N] = {VOC_ENV_ATT, 592, 370, 247, 148, 99};   /* 3, 5, 8, 12, 20, 30 ms */
static const uint16_t VOC_EREL_K[VOC_EREL_N] = {VOC_ENV_REL, 198, 119, 74, 50, 30};     /* 8, 15, 25, 40, 60, 100 ms */
static uint8_t voc_eatt, voc_erel;
/* ENVELOPE > BRIDGE MODE (2026-11-11, the owner: "a rough, choppy edge to the syllables rather than a smooth pickup";
 * vocoder-ui-spec.md §7n): 0 FIXED (the default: as before, bit for bit), 1 FOLLOW: (a) the pause value moves at the
 * bands' own times (down at ATTACK into a word, up at RELEASE out of it: a crossfade with the bands, no hole), (b) the
 * bridge's level follows the words': its gain (voc.bfa) moves only in a gap, keeping the gaps at most VOC_FOLLOW_K x the
 * recent words' level (the vocoded output's |x|), BRIDGE the most it can be. Host-measured on a steady carrier and
 * 39 syllables: BRIDGE 0 dB, the gaps 11 dB above the words before, 8 below with it; the hole as a word starts 2.7 ->
 * 1.6 dB */
static uint8_t voc_brmode;
static uint8_t voc_fullhq = SMK_CEM;     /* HOME > QUALITY > FULL HQ (the owner, 2026-11-20): HQ in FULL as well; ON by
                                          * default since the filter build (A/B'd on the unit, cem-filter-spec.md §7);
                                          * kept (project.c, vocset.brmode bit 1; a save from before it: ON) */
#define VOC_FOLLOW_K 11585                /* the gaps at most -3 dB x the words' mean |x| (Q15; ~ -8 dB as heard) */
static inline int32_t voc_env_k(int32_t e, int32_t y, int32_t ka, int32_t kr)   /* voc_env with its times given */
{
    int32_t t = y < 0 ? -y : y, d;
    if (t > (1 << 23))
        t = 1 << 23;
    d = t - e;
    return e + (int32_t)(((int64_t)d * (d > 0 ? ka : kr)) >> 16);
}
static inline int32_t voc_env(int32_t e, int32_t y)      /* full-wave rectified (y Q19), one-pole: attack / release */
{
    int32_t t = y < 0 ? -y : y, d;
    if (t > (1 << 23))
        t = 1 << 23;
    d = t - e;
    return e + (int32_t)(((int64_t)d * (d > 0 ? VOC_ENV_ATT : VOC_ENV_REL)) >> 16);
}
/* a band's two sections (each as voc_sec; the second's input history the first's output history) */
static inline int32_t voc_band(int32_t x, int32_t b0a, int32_t b0b, int32_t c1, int32_t a2, voc_bq *s)
{
    int32_t y = (int32_t)(((int64_t)b0a * (x - s->x2) + (int64_t)c1 * s->y1 - (int64_t)a2 * s->y2 + (1 << 29)) >> 30);
    int32_t z = (int32_t)(((int64_t)b0b * (y - s->y2) + (int64_t)c1 * s->z1 - (int64_t)a2 * s->z2 + (1 << 29)) >> 30);
    s->x2 = s->x1, s->x1 = x, s->y2 = s->y1, s->y1 = y, s->z2 = s->z1, s->z1 = z;
    return z;
}
/* the half-band, 2:1 down: the sample 2 HB behind the next, filtered (h: a history, w the samples written; Q15 taps) */
static inline int32_t voc_dec(const int32_t *h, uint32_t w)
{
    uint32_t c = w - 2u * VOC_HB, j;
    int64_t a = (int64_t)h[c & (VOC_HN - 1u)] * 16384;
    for (j = 0; j < VOC_HB; j++)
        a += (int64_t)VOC_HBT[j] * (h[(c - 2u * j - 1u) & (VOC_HN - 1u)] + h[(c + 2u * j + 1u) & (VOC_HN - 1u)]);
    return (int32_t)((a + (1 << 14)) >> 15);
}

static void voc_reset(void)              /* the synthesis afresh (the state changed): no old ringing */
{
    memset(&voc, 0, sizeof voc);
    voc.rnd = 0x2545F491u;
    voc.agc_g = 32767;
    voc.cf = 32767;
}
static int32_t voc_log2_q8(uint32_t x)   /* log2 x, Q8 (x > 0); once a block: a loop, no clz */
{
    int32_t e = 0;
    while (x >= 512u)
        x >>= 1, e++;
    while (x < 256u)
        x <<= 1, e--;
    return (e + 8) * 256 + (int32_t)(x - 256u);
}
static void voc_ana_reset(void)          /* the analysis afresh (fx.c: as it starts) */
{
    memset(&voa, 0, sizeof voa);
    memset(voc_ab, 0, sizeof voc_ab);
    voa.acg_now = 4096;
}

/* core 0, before core 1's job (fx.c mix_block): the analysis writes the other buffer this block */
static void voc_ana_flip(void) { voc_aw ^= 1u; }
/* core 0, while core 1 renders: this block's voice (voc_in, n even) through the analysis bank into voc_ab[voc_aw] */
static void VOC_HOT voc_analyse(uint32_t n)
{
    uint32_t i, k, j = 0, mu = vpg.mute & ((1u << VOC_NB) - 1u);
    uint32_t afast = vpg.addsel != VS_IND && !(mu >> VOC_HF0), act = vpg.actl & 1u;   /* (SUM, none of its bands
                                                                 * muted: the speech addition as before) */
    int32_t pin = voa.peak_in, ag[VOC_NB], acg = act ? voc_acg : 4096;
    int32_t eka = VOC_EATT_K[voc_eatt % VOC_EATT_N], ekr = VOC_EREL_K[voc_erel % VOC_EREL_N];   /* (ENVELOPE) */
    int32_t ga = voa.acg_now, dga = (acg - ga) / (int32_t)(n >= 2u ? n / 2u : 1u);   /* (AUTOCONTROL ramped over the
                                                         * block from the last one's: 2026-11-11, a step a block popped) */
    uint32_t aon = act || ga != 4096;
    for (k = 0; k < VOC_NB; k++)                         /* the speech addition's gain a band: INDIVIDUAL each channel's, SUM
                                                          * the top bands; a muted channel none */
        ag[k] = (mu >> k) & 1u ? 0 : vpg.addsel == VS_IND ? voc_add_q15(vpg.add[k]) : k >= VOC_HF0 ? 32767 : 0;
    for (i = 0; i + 1u < n && i + 1u < VOC_MAXN; i += 2u, j++) {
        int32_t v, hf = 0;
        for (k = 0; k < 2u; k++) {
            int32_t x = voc_in[i + k], ax = x < 0 ? -x : x;
            if (ax > pin)
                pin = ax;
            voa.vh[voa.hw++ & (VOC_HN - 1u)] = x;
        }
        v = voc_dec(voa.vh, voa.hw) << 4;
        if (aon) {                                       /* AUTOCONTROL */
            int64_t g;
            ga += dga;
            g = ((int64_t)v * ga) >> 12;
            v = g > (1 << 23) ? 1 << 23 : g < -(1 << 23) ? -(1 << 23) : (int32_t)g;
            voa.hpl += (int32_t)(((int64_t)(v - voa.hpl) * VOC_ACT_HPK) >> 16);
            voa.enva = voc_env(voa.enva, v - voa.hpl);   /* (its level, above ~150 Hz) */
        }
        voa.lp1 += (int32_t)(((int64_t)(v - voa.lp1) * VOC_LF_K) >> 16);   /* channel 0: below 1 kHz */
        voa.lp2 += (int32_t)(((int64_t)(voa.lp1 - voa.lp2) * VOC_LF_K) >> 16);
        voa.env0 = voc_env(voa.env0, voa.lp2);
        voa.envs = voc_env(voa.envs, v);                 /* the voice's level, unfiltered */
        if (voa.rest)
            continue;                                    /* (a pause: the bands at rest, voc_ab cleared below) */
        for (k = 0; k < VOC_NB; k++) {
            int32_t ya = voc_band(v, VOC_B0[k], VOC_B0[k], VOC_C1[k], VOC_A2[k], &voa.a[k]);
            voa.env[k] = voc_env_k(voa.env[k], ya, eka, ekr);   /* (ya: Q19; ENVELOPE's times) */
            voa.env2[k] += (int32_t)(((int64_t)(voa.env[k] - voa.env2[k]) * VOC_ENV2_K) >> 16);
            voc_ab[voc_aw].env[j][k] = voa.env2[k] >> 4;   /* (Q15) */
            if (afast) {
                if (k >= VOC_HF0)
                    hf += ya;                            /* the speech addition: the voice's top bands */
            } else if (ag[k]) {
                hf += (int32_t)(((int64_t)ya * ag[k]) >> 15);   /* (INDIVIDUAL, or a top band muted) */
            }
        }
        voc_ab[voc_aw].hf[j] = hf;
    }
    voa.peak_in = pin;
    voa.acg_now = acg;
    if (act && voa.enva > 0 && n) {                      /* AUTOCONTROL: down in ~3 ms, up slowly and only near the aim */
        int64_t t = ((int64_t)VOC_ACT * acg) / voa.enva;
        int32_t gt = t < VOC_ACG_LO ? VOC_ACG_LO : t > VOC_ACG_HI ? VOC_ACG_HI : (int32_t)t;
        if (gt < acg)
            voc_acgq += ((gt << 8) - voc_acgq) / 4;
        else if ((int64_t)voa.enva * VOC_ACT_WIN8 >= (int64_t)VOC_ACT * 8)
            voc_acgq += ((gt << 8) - voc_acgq) / VOC_ACT_UP;
        voc_acg = voc_acgq >> 8;
    } else if (!act) {
        voc_acgq = 4096 << 8, voc_acg = 4096;            /* (off: from 1.0 when it comes on) */
        voa.hpl = voa.enva = 0;
    }
    {   /* the detector: channel 0 against channel 19 (twice to turn voiced, 1.4 x to stay) */
        int32_t e19 = voa.env[18];
        voa.voiced = (uint8_t)(voa.env0 > (voa.voiced ? e19 + e19 * 2 / 5 : 2 * e19) && voa.env0 > 0);
        voc_ab[voc_aw].unvoiced = (uint8_t)!voa.voiced;
    }
    {   /* the pause value: the level in dB (Q8; full scale 2^19), full below THRESHOLD, 0 from 24 dB above it */
        int32_t thr = VOC_THR_DBV(voc_thr) * 256, p;
        int32_t db = voa.envs > 0 ? ((voc_log2_q8((uint32_t)voa.envs) - 19 * 256) * 1541) >> 8 : -120 * 256;
        p = db <= thr ? 32767 : db >= thr + 24 * 256 ? 0 : (int32_t)(((int64_t)(thr + 24 * 256 - db) * 32767) / (24 * 256));
        if (voc_brmode) {                                /* FOLLOW: the pause value at the bands' times (no hole) */
            int32_t kk = (int32_t)(p < voa.psm ? eka : ekr) * (int32_t)(n / 2u);
            voa.psm += (int32_t)(((int64_t)(p - voa.psm) * (kk > 65535 ? 65535 : kk)) >> 16);
            p = voa.psm;
        } else {
            voa.psm = p;
        }
        voc_ab[voc_aw].pause = p;
        voc_ab[voc_aw].speech = (uint8_t)(db > thr);
    }
    if (voa.rest && voa.rest_zero) {                     /* resting: both hand-over buffers 0, one a block */
        memset(voc_ab[voc_aw].env, 0, sizeof voc_ab[voc_aw].env);
        memset(voc_ab[voc_aw].hf, 0, sizeof voc_ab[voc_aw].hf);
        voa.rest_zero--;
    }
    voa.rest_blocks += voa.rest;
    voa.quiet = voc_ab[voc_aw].speech || voc_colour ? 0u : voa.quiet + n > VOC_REST_N ? VOC_REST_N : voa.quiet + n;
    if (voa.rest && !voa.quiet) {
        voa.rest = 0;                                    /* speech (or COLOUR up): the bands run from the next block, from rest */
    } else if (!voa.rest && voa.quiet >= VOC_REST_N) {   /* a pause long enough: the bands rest, their state cleared */
        memset(voa.a, 0, sizeof voa.a);
        memset(voa.env, 0, sizeof voa.env);
        memset(voa.env2, 0, sizeof voa.env2);
        voa.lp1 = voa.lp2 = voa.env0 = 0;
        voa.rest = 1;
        voa.rest_zero = 2;
    }
    voa.blocks++;
    voa.uv_blocks += !voa.voiced;
    voa.pause_blocks += voc_ab[voc_aw].speech == 0u;
}

/* the synthesis bank's bands k .. k1 - 1 on the carrier sample c (the carrier's scale << 4), each times its envelope:
 * the analysis's, times cf (COLOUR in a pause, Q15), with the band's bridge bk[k] (TILT) added (SUM) or the larger of the
 * two (FILL); the first section carries the VSM201's NORMAL weights. mode (chosen a block, voc_process): VT_PLAIN no
 * bridge and COLOUR full (speech: the loop as it was before BRIDGE TONE), VT_SUM the bridge added, VT_ALL COLOUR and FILL
 * too: the bridge costs only where it is heard */
enum { VT_PLAIN, VT_SUM, VT_ALL };
static VOC_INL int64_t voc_bands(int32_t c, uint32_t k, uint32_t k1, const int32_t *env, const int32_t *bk, int32_t cf,
                         uint32_t mode, uint32_t fill)
{
    int64_t sum = 0;
    voc_bq *s = &voc.b[k];
    const int32_t *ba = voc_bap;                         /* (the first section's gain: voc_chan_block) */
    if (mode == VT_PLAIN) {
        for (; k < k1; k++, s++)
            sum += (int64_t)voc_band(c, ba[k], VOC_B0[k], VOC_C1[k], VOC_A2[k], s) * env[k];   /* Q15 */
    } else if (mode == VT_SUM) {
        for (; k < k1; k++, s++)
            sum += (int64_t)voc_band(c, ba[k], VOC_B0[k], VOC_C1[k], VOC_A2[k], s) * (env[k] + bk[k]);
    } else {
        for (; k < k1; k++, s++) {
            int32_t e = (env[k] * cf) >> 15;
            sum += (int64_t)voc_band(c, ba[k], VOC_B0[k], VOC_C1[k], VOC_A2[k], s) *
                   (fill ? (e > bk[k] ? e : bk[k]) : e + bk[k]);
        }
    }
    return sum;
}
/* one vocoded sample at 22.05 kHz from the carrier c (the track's scale), j the sample's place in the block (the
 * analysis's envelopes of the block before) */
static int32_t voc_tick(int32_t c, uint32_t j, const int32_t *bk, int32_t cf, uint32_t mode, uint32_t fill)
{
    const int32_t *env = voc_ab[voc_aw ^ 1u].env[j];
    int32_t o = (int32_t)(((voc_bands(c << 4, 0, VOC_NB, env, bk, cf, mode, fill) >> 19) *
                           VOC_LV(voc_level % VOC_LEVEL_N)) >> 8);
    if (voc_hf && vpg.addsel != VS_OFF)
        o += (int32_t)(((int64_t)VOC_VS(voc_ab[voc_aw ^ 1u].hf[j] >> 4) * VOC_MIX_Q15[voc_hf % VOC_MIX_N]) >> 15);
    return o;
}

/* the first sections' gains this block: NORMAL's weights (or none), each channel's EMPHASIS (VOCODER EMPHASIS), 0 muted.
 * Nothing applied: the constant table itself */
_Static_assert(VOC_CH == VOC_NB, "the page's channels are the bands");
static void voc_chan_block(uint32_t hq)
{
    const int32_t *ba = hq ? (voc_norm ? VOC_B0SH : VOC_B0H) : voc_norm ? VOC_B0S : VOC_B0;
    uint32_t k, mu = vpg.mute & ((1u << VOC_NB) - 1u), em = voc_norm && voc_emsel;
    if (!mu && !em) {
        voc_bap = ba;
        return;
    }
    for (k = 0; k < VOC_NB; k++) {
        int32_t g = (mu >> k) & 1u ? 0 : em ? voc_emph_q12(vpg.emph[k]) : 4096;
        voc_ga[k] = g == 4096 ? ba[k] : (int32_t)(((int64_t)ba[k] * g) >> 12);
    }
    voc_bap = voc_ga;
}


/* the carrier block b (the track's scale, n even) becomes the vocoded block, in place */
/* BRIDGE MODE FOLLOW, once a block after the synthesis: the words' level (the pause value near 0), the gaps' (near
 * full), and the bridge's gain moved in a gap only (down ~1.6 % a block while the gaps are too loud, back up ~0.4 %) */
static inline void voc_follow(uint32_t oa)       /* (oa: the block's sum of |x|, at most 2^23 x 32: a block's own
                                                     * scale, only the words' and the gaps' ratio counts: no division) */
{
    int32_t a, pz = voc_ab[voc_aw ^ 1u].pause;
    if (!voc_brmode) {
        voc.bfa = 0;
        return;
    }
    a = (int32_t)(oa >> 5);
    if (pz < 4096) {
        voc.lsp += (a - voc.lsp) >> 6;                   /* (~45 ms) */
    } else if (pz > 28672) {
        voc.lgap += (a - voc.lgap) >> 4;
        if ((int64_t)voc.lgap * 32768 > (int64_t)voc.lsp * VOC_FOLLOW_K)
            voc.bfa += (32767 - voc.bfa) >> 6;
        else
            voc.bfa -= voc.bfa >> 8;
        if (voc.bfa > 32255)
            voc.bfa = 32255;                             /* (at most -36 dB off) */
    }
}
static void VOC_HOT voc_process(int32_t *b, uint32_t n)
{
    uint32_t i, j;
    int32_t pout = voc.peak_out, dg = VOC_MIX_Q15[vpg.byp == VB_SPEECH ? voc_dry % VOC_MIX_N : 0u];
    int32_t dr = VOC_MIX_Q15[vpg.byp == VB_REPL ? voc_dry % VOC_MIX_N : 0u];   /* BYPASS REPLACEMENT: the carrier dry */
    uint32_t bmu = vpg.mute & ((1u << VOC_NB) - 1u), bind = vpg.brsel == VS_IND;
    uint32_t vm = voc_vmode % VV_N, br = vpg.brsel != VS_OFF && voc_bridge % VOC_BR_N != 0u;
    int32_t badd = br ? (int32_t)(((int64_t)voc_ab[voc_aw ^ 1u].pause * voc_br_q15(voc_bridge % VOC_BR_N) >> 15) *
                                  VOC_BR_Q15 >> 15) : 0;
    uint32_t oa = 0;                                     /* (FOLLOW: the vocoded output's sum of |x|) */
    if (voc_brmode)
        badd = (int32_t)(((int64_t)badd * (32767 - voc.bfa)) >> 15);
    int32_t bk[VOC_NB], dbk[VOC_NB], cf, dcf, ag, dag, m = (int32_t)(n / 2u);
    uint32_t fill = voc_blend & 1u, mode, ramp = 0, any = 0;
    int32_t uvt = vm == VV_UNVOICED ? 32767 : vm == VV_VOICED ? 0 :                 /* the noise's share wanted */
                  voc_ab[voc_aw ^ 1u].unvoiced && (!br || voc_ab[voc_aw ^ 1u].speech)
                      ? 32767 - (((int32_t)voc_nzc_now() * 20971) >> 6) : 0;   /* (AUTO: NOISE BLEND, x 327.67) */
    voc.blocks++;
    voc_chan_block(0);
    {   /* BRIDGE TONE: the bridge per band (TILT), the envelopes' share in a pause (COLOUR: full in speech), each
         * ramped over the block from where the last one ended (the pause value moves block by block: a step there is a
         * click, loudest where the carrier is strongest, the low bands a negative TILT lifts) */
        const uint16_t *tq = VOC_TILT_Q12[voc_tilt_now()];
        int32_t col = voc_colour >= VOC_COLOUR_N - 1u ? 32767 : (int32_t)voc_colour * 3277, to;
        if (m < 1)
            m = 1;
        for (j = 0; j < VOC_NB; j++) {
            to = (badd * (int32_t)tq[j]) >> 12;
            if ((bmu >> j) & 1u)
                to = 0;                                  /* (a muted channel: no bridge) */
            else if (bind)                               /* INDIVIDUAL: the pair's control (SUM above it) */
                to = (int32_t)(((int64_t)to * vpg.brg[(j / 2u) % VOC_PAIRS] * 32767 / 100) >> 15);
            bk[j] = voc.bk[j];
            dbk[j] = (to - bk[j]) / m;
            ramp |= (uint32_t)(dbk[j] != 0);
            any |= (uint32_t)(to | bk[j]);
            voc.bk[j] = to;
        }
        to = 32767 - (int32_t)(((int64_t)voc_ab[voc_aw ^ 1u].pause * (32767 - col)) >> 15);
        cf = voc.cf;
        dcf = (to - cf) / m;
        ramp |= (uint32_t)(dcf != 0);
        mode = cf < 32767 || to < 32767 || (fill && any) ? VT_ALL : any ? VT_SUM : VT_PLAIN;
        voc.cf = to;
    }
    {   /* the carrier AGC (the VSM201's, no control): the gain that keeps the summed carrier's level (agc_env, its mean
         * |x|) at most the ceiling (AGC), 1.0 under it; the gain follows it down in ~5 ms, back up in ~150 ms, ramped over the
         * block (no step) */
        int32_t ct = VOC_AGC_TQ[voc_agc % VOC_AGC_N];   /* (0: OFF, the gain back to 1.0 as from below the ceiling) */
        int32_t g = ct && voc.agc_env > ct ? (int32_t)(((int64_t)ct * 32767) / voc.agc_env) : 32767;
        ag = voc.agc_g;
        g = ag + (int32_t)(((int64_t)(g - ag) * (g < ag ? VOC_AGC_DN : VOC_AGC_UP) + (g > ag ? 65535 : 0)) >> 16);   /* (up:
                                                                 * rounded up, so it gets back to 1.0) */
        if (g > 32767)
            g = 32767;
        dag = n >= 2u ? (g - ag) / (int32_t)(n / 2u) : 0;
        voc.agc_g = g;
    }
    for (i = 0; i + 1u < n && i + 1u < VOC_MAXN; i += 2u) {
        int32_t o[2], d, k;
        int64_t a = 0;
        for (k = 0; k < 2; k++)
            voc.ch[voc.hw++ & (VOC_HN - 1u)] = b[i + (uint32_t)k];
        {   /* the replacement: the saws, the noise level-matched to them, switched (or, bridging, added) */
            int32_t c = voc_dec(voc.ch, voc.hw), ac = c < 0 ? -c : c, w, nz;
            voc.agc_env += (int32_t)(((int64_t)(ac - voc.agc_env) * VOC_AGC_LVL) >> 16);
            c = (int32_t)(((int64_t)c * ag) >> 15);              /* (the AGC, before the noise matched to it) */
            ag += dag;
            ac = c < 0 ? -c : c;
            voc.cenv += (int32_t)(((int64_t)(ac - voc.cenv) * VOC_CENV_K) >> 16);
            voc.uvg = voc.uvg < uvt ? (voc.uvg + 512 > uvt ? uvt : voc.uvg + 512)
                                    : (voc.uvg - 512 < uvt ? uvt : voc.uvg - 512);   /* ~3 ms */
            if (voc.uvg) {
                voc.rnd = voc.rnd * 1664525u + 1013904223u;
                w = (int32_t)voc.rnd >> 16;                      /* white, Q15 */
                if (voc_pink == 2u) {                            /* SOFT: -6 dB an octave over ~200 Hz, white's rms */
                    voc.sf = (int32_t)(((int64_t)voc.sf * VOC_SOFT_A) >> 15) + (int32_t)(((int64_t)w * (32768 - VOC_SOFT_A)) >> 15);
                    w = (int32_t)(((int64_t)voc.sf * VOC_SOFT_G) >> 15);
                } else if (voc_pink) {                           /* Kellet's economy pink, Q15 */
                    voc.pk0 = (int32_t)(((int64_t)voc.pk0 * 32690) >> 15) + ((w * 3245) >> 15);   /* (pk0 to ~1.4M) */
                    voc.pk1 = (int32_t)(((int64_t)voc.pk1 * 31556) >> 15) + ((w * 9716) >> 15);
                    voc.pk2 = (int32_t)(((int64_t)voc.pk2 * 18678) >> 15) + ((w * 34494) >> 15);
                    w = (int32_t)(((int64_t)(voc.pk0 + voc.pk1 + voc.pk2 + ((w * 6056) >> 15)) * VOC_PINK_Q15) >> 15);
                }
                nz = (int32_t)(((int64_t)w * voc.cenv) >> 14);  /* (uniform: rms 0.577; x 2: a saw's 1.155 its mean) */
                c = br && vm == VV_AUTO ? c + (int32_t)(((int64_t)nz * voc.uvg) >> 15)
                                        : c + (int32_t)(((int64_t)(nz - c) * voc.uvg) >> 15);
            }
            if (ramp) {                                  /* (only while the bridge or COLOUR moves) */
                for (j = 0; j < VOC_NB; j++)
                    bk[j] += dbk[j];
                cf += dcf;
            }
            d = voc_tick(c, i >> 1, bk, cf, mode, fill);
            oa += (uint32_t)(d < 0 ? -d : d);
        }
        voc.oh[voc.ow++ & (VOC_ON - 1u)] = d;
        /* 2:1 up: the even sample the one VOC_HB back, the odd one the half-band between it and the next */
        o[0] = voc.oh[(voc.ow - 1u - VOC_HB) & (VOC_ON - 1u)];
        for (j = 0; j < VOC_HB; j++)
            a += (int64_t)VOC_HBT[j] * (voc.oh[(voc.ow - 1u - VOC_HB - j) & (VOC_ON - 1u)] +
                                        voc.oh[(voc.ow - VOC_HB + j) & (VOC_ON - 1u)]);
        o[1] = (int32_t)((a + (1 << 13)) >> 14);         /* (x 2: the zeros between) */
        for (k = 0; k < 2; k++) {
            int32_t x = o[k];
            if (dg)
                x += (int32_t)(((int64_t)VOC_VS(voc_in[i + (uint32_t)k]) * dg) >> 15);   /* DRY */
            if (dr)
                x += (int32_t)(((int64_t)b[i + (uint32_t)k] * dr) >> 15);   /* REPLACEMENT (b: still the carrier) */
            x = x > VOC_XMAX ? VOC_XMAX : x < -VOC_XMAX ? -VOC_XMAX : x;
            if ((x < 0 ? -x : x) > pout)
                pout = x < 0 ? -x : x;
            b[i + (uint32_t)k] = x;
        }
    }
    voc.peak_out = pout;
    voc_follow(oa);
}

/* HQ (SETUP VOC + DRUMS, VOC + SYNTH, VOC ALONE: vocoder-ui-spec.md §7i-2): voc_process with the synthesis bank at
 * 44.1 kHz, no 2:1 down and up: the carrier straight in, every sample through the bank (VOC_B0H ..), its envelopes the
 * analysis's at 22.05 kHz, each held two samples (they move at ~50 Hz), the speech addition up 2:1 through the
 * half-band. The noise, the AGC's level, BRIDGE TONE's ramps a 44.1 kHz sample. The analysis is as it was */
static VOC_INL int64_t voc_bands_hq(int32_t c, const int32_t *env, const int32_t *bk, int32_t cf, uint32_t mode, uint32_t fill)
{
    int64_t sum = 0;
    voc_bq *s = &voc.b[0];
    const int32_t *ba = voc_bap;
    uint32_t k;
    if (mode == VT_PLAIN) {
        for (k = 0; k < VOC_NB; k++, s++)
            sum += (int64_t)voc_band(c, ba[k], VOC_B0H[k], VOC_C1H[k], VOC_A2H[k], s) * env[k];
    } else if (mode == VT_SUM) {
        for (k = 0; k < VOC_NB; k++, s++)
            sum += (int64_t)voc_band(c, ba[k], VOC_B0H[k], VOC_C1H[k], VOC_A2H[k], s) * (env[k] + bk[k]);
    } else {
        for (k = 0; k < VOC_NB; k++, s++) {
            int32_t e = (env[k] * cf) >> 15;
            sum += (int64_t)voc_band(c, ba[k], VOC_B0H[k], VOC_C1H[k], VOC_A2H[k], s) *
                   (fill ? (e > bk[k] ? e : bk[k]) : e + bk[k]);
        }
    }
    return sum;
}
static void VOC_HQ_ATTR voc_process_hq(int32_t *b, uint32_t n)   /* (out of the hot code: FULL's cache
                                                         * as before, 2026-11-11: inlined, FULL shed 0.7 / s, not 0.25) */
{
    uint32_t i, j;
    int32_t pout = voc.peak_out, dg = VOC_MIX_Q15[vpg.byp == VB_SPEECH ? voc_dry % VOC_MIX_N : 0u];
    int32_t dr = VOC_MIX_Q15[vpg.byp == VB_REPL ? voc_dry % VOC_MIX_N : 0u];   /* BYPASS REPLACEMENT: the carrier dry */
    uint32_t bmu = vpg.mute & ((1u << VOC_NB) - 1u), bind = vpg.brsel == VS_IND;
    uint32_t vm = voc_vmode % VV_N, br = vpg.brsel != VS_OFF && voc_bridge % VOC_BR_N != 0u;
    int32_t badd = br ? (int32_t)(((int64_t)voc_ab[voc_aw ^ 1u].pause * voc_br_q15(voc_bridge % VOC_BR_N) >> 15) *
                                  VOC_BR_Q15 >> 15) : 0;
    uint32_t oa = 0;                                     /* (FOLLOW: the vocoded output's sum of |x|) */
    if (voc_brmode)
        badd = (int32_t)(((int64_t)badd * (32767 - voc.bfa)) >> 15);
    int32_t bk[VOC_NB], dbk[VOC_NB], cf, dcf, ag, dag, m = (int32_t)n;
    uint32_t fill = voc_blend & 1u, mode, ramp = 0, any = 0;
    int32_t uvt = vm == VV_UNVOICED ? 32767 : vm == VV_VOICED ? 0 :                 /* the noise's share wanted */
                  voc_ab[voc_aw ^ 1u].unvoiced && (!br || voc_ab[voc_aw ^ 1u].speech)
                      ? 32767 - (((int32_t)voc_nzc_now() * 20971) >> 6) : 0;   /* (AUTO: NOISE BLEND, x 327.67) */
    voc.blocks++;
    voc_chan_block(1);
    {   /* BRIDGE TONE: the bridge per band (TILT), the envelopes' share in a pause (COLOUR: full in speech), each
         * ramped over the block from where the last one ended (the pause value moves block by block: a step there is a
         * click, loudest where the carrier is strongest, the low bands a negative TILT lifts) */
        const uint16_t *tq = VOC_TILT_Q12[voc_tilt_now()];
        int32_t col = voc_colour >= VOC_COLOUR_N - 1u ? 32767 : (int32_t)voc_colour * 3277, to;
        if (m < 1)
            m = 1;
        for (j = 0; j < VOC_NB; j++) {
            to = (badd * (int32_t)tq[j]) >> 12;
            if ((bmu >> j) & 1u)
                to = 0;                                  /* (a muted channel: no bridge) */
            else if (bind)                               /* INDIVIDUAL: the pair's control (SUM above it) */
                to = (int32_t)(((int64_t)to * vpg.brg[(j / 2u) % VOC_PAIRS] * 32767 / 100) >> 15);
            bk[j] = voc.bk[j];
            dbk[j] = (to - bk[j]) / m;
            ramp |= (uint32_t)(dbk[j] != 0);
            any |= (uint32_t)(to | bk[j]);
            voc.bk[j] = to;
        }
        to = 32767 - (int32_t)(((int64_t)voc_ab[voc_aw ^ 1u].pause * (32767 - col)) >> 15);
        cf = voc.cf;
        dcf = (to - cf) / m;
        ramp |= (uint32_t)(dcf != 0);
        mode = cf < 32767 || to < 32767 || (fill && any) ? VT_ALL : any ? VT_SUM : VT_PLAIN;
        voc.cf = to;
    }
    {   /* the carrier AGC (the VSM201's, no control): the gain that keeps the summed carrier's level (agc_env, its mean
         * |x|) at most the ceiling (AGC), 1.0 under it; the gain follows it down in ~5 ms, back up in ~150 ms, ramped over the
         * block (no step) */
        int32_t ct = VOC_AGC_TQ[voc_agc % VOC_AGC_N];   /* (0: OFF, the gain back to 1.0 as from below the ceiling) */
        int32_t g = ct && voc.agc_env > ct ? (int32_t)(((int64_t)ct * 32767) / voc.agc_env) : 32767;
        ag = voc.agc_g;
        g = ag + (int32_t)(((int64_t)(g - ag) * (g < ag ? VOC_AGC_DN : VOC_AGC_UP) + (g > ag ? 65535 : 0)) >> 16);   /* (up:
                                                                 * rounded up, so it gets back to 1.0) */
        if (g > 32767)
            g = 32767;
        dag = n ? (g - ag) / (int32_t)n : 0;
        voc.agc_g = g;
    }
    for (i = 0; i < n && i < VOC_MAXN; i++) {
        int32_t c = b[i], ac = c < 0 ? -c : c, w, nz, x, d;
        const int32_t *env = voc_ab[voc_aw ^ 1u].env[i >> 1];
        if (!(i & 1u))                                   /* the speech addition: a 22.05 kHz sample in, every other */
            voc.hh[voc.hhw++ & (VOC_ON - 1u)] = voc_ab[voc_aw ^ 1u].hf[i >> 1];
        voc.agc_env += (int32_t)(((int64_t)(ac - voc.agc_env) * VOC_AGC_LVLH) >> 16);
        c = (int32_t)(((int64_t)c * ag) >> 15);
        ag += dag;
        ac = c < 0 ? -c : c;
        voc.cenv += (int32_t)(((int64_t)(ac - voc.cenv) * VOC_CENV_KH) >> 16);
        voc.uvg = voc.uvg < uvt ? (voc.uvg + 256 > uvt ? uvt : voc.uvg + 256)
                                : (voc.uvg - 256 < uvt ? uvt : voc.uvg - 256);   /* ~3 ms */
        if (voc.uvg) {
            voc.rnd = voc.rnd * 1664525u + 1013904223u;
            w = (int32_t)voc.rnd >> 16;
            if (voc_pink == 2u) {
                voc.sf = (int32_t)(((int64_t)voc.sf * VOC_SOFT_AH) >> 15) + (int32_t)(((int64_t)w * (32768 - VOC_SOFT_AH)) >> 15);
                w = (int32_t)(((int64_t)voc.sf * VOC_SOFT_G) >> 15);
            } else if (voc_pink) {
                voc.pk0 = (int32_t)(((int64_t)voc.pk0 * 32690) >> 15) + ((w * 3245) >> 15);
                voc.pk1 = (int32_t)(((int64_t)voc.pk1 * 31556) >> 15) + ((w * 9716) >> 15);
                voc.pk2 = (int32_t)(((int64_t)voc.pk2 * 18678) >> 15) + ((w * 34494) >> 15);
                w = (int32_t)(((int64_t)(voc.pk0 + voc.pk1 + voc.pk2 + ((w * 6056) >> 15)) * VOC_PINK_Q15H) >> 15);
            }
            if (voc_pink != 1u)                          /* (WHITE, SOFT: the same power over twice the band at 44.1:
                                                          * x sqrt 2 to put each band's back; PINK's is in its low end) */
                w = (int32_t)(((int64_t)w * 46341) >> 15);
            nz = (int32_t)(((int64_t)w * voc.cenv) >> 14);
            c = br && vm == VV_AUTO ? c + (int32_t)(((int64_t)nz * voc.uvg) >> 15)
                                    : c + (int32_t)(((int64_t)(nz - c) * voc.uvg) >> 15);
        }
        if (ramp) {
            for (j = 0; j < VOC_NB; j++)
                bk[j] += dbk[j];
            cf += dcf;
        }
        d = (int32_t)(((voc_bands_hq(c << 4, env, bk, cf, mode, fill) >> 19) * VOC_LV(voc_level % VOC_LEVEL_N)) >> 8);
        if (voc_hf && vpg.addsel != VS_OFF) {           /* the speech addition, up 2:1 (the half-band, as the output's) */
            int64_t a = 0;
            int32_t hf;
            if (i & 1u) {
                for (j = 0; j < VOC_HB; j++)
                    a += (int64_t)VOC_HBT[j] * (voc.hh[(voc.hhw - 1u - VOC_HB - j) & (VOC_ON - 1u)] +
                                                voc.hh[(voc.hhw - VOC_HB + j) & (VOC_ON - 1u)]);
                hf = (int32_t)((a + (1 << 13)) >> 14);
            } else {
                hf = voc.hh[(voc.hhw - 1u - VOC_HB) & (VOC_ON - 1u)];
            }
            d += (int32_t)(((int64_t)VOC_VS(hf >> 4) * VOC_MIX_Q15[voc_hf % VOC_MIX_N]) >> 15);
        }
        oa += (uint32_t)(d < 0 ? -d : d);
        x = d;
        if (dg)
            x += (int32_t)(((int64_t)VOC_VS(voc_in[i]) * dg) >> 15);   /* DRY */
        if (dr)
            x += (int32_t)(((int64_t)b[i] * dr) >> 15);   /* REPLACEMENT (b: still the carrier) */
        x = x > VOC_XMAX ? VOC_XMAX : x < -VOC_XMAX ? -VOC_XMAX : x;
        if ((x < 0 ? -x : x) > pout)
            pout = x < 0 ? -x : x;
        b[i] = x;
    }
    voc.peak_out = pout;
    voc_follow(oa);
}

/* voice.c track_render, track 3, at its start: the state to render this block. A change fades the old state out first
 * (voc_fade), then switches (the vocoder starts afresh) and fades the new one in */
/* HQ: every SETUP but FULL, and only once the units it turns off have stopped (fx.c voc_setup_block: they come back only
 * once HQ is off): the two never run together (2026-11-11: FULL's units and HQ at once, the switch broke up) */
#if SMK_MESH_BUILD                        /* (Mesh: no SETUP; HQ is QUALITY > FULL HQ's, as the owner tested Mesh 2) */
#define VOC_HQ_SETUP voc_fullhq
#else
#define VOC_HQ_SETUP (VOC_SETUP_ON != VSU_FULL || voc_fullhq)
#endif
#define VOC_HQ_WANT(req) ((req) == 1u + VM_SAW && VOC_HQ_SETUP && !(voc_dbg & 1u) && \
                          !voc_skip_wait && \
                          !hm_on &&   /* (HARMONY: 22.05 kHz until HQ beside it is measured, harmoniser-spec.md §8) */ \
                          voc_skip == VSU_SKIP(VOC_SETUP_ON))
static uint32_t voc_state(void)
{
    uint32_t req = VOC_AUDIO_ON ? 1u + voc_mode % VM_N : 0u, hq = VOC_HQ_WANT(req);
    if ((req != voc_cur || hq != voc_hq) && voc_xg == 0) {   /* (the rate too: faded out, the bank afresh) */
        voc_cur = (uint8_t)req;
        voc_hq = (uint8_t)hq;
        voc_reset();
    }
    return voc_cur;
}
static void voc_dry_block(int32_t *out, uint32_t n)      /* MODE OFF: the voice itself */
{
    uint32_t i;
    for (i = 0; i < n && i < VOC_MAXN; i++)
        out[i] = VOC_VS(voc_in[i]);
}
/* .. at its end: the fade (~5 ms either way: 148 a sample of Q15); out of the way when settled */
static void voc_fade(int32_t *out, uint32_t n)
{
    uint32_t req = VOC_AUDIO_ON ? 1u + voc_mode % VM_N : 0u, i;
    int32_t tgt = req == voc_cur && VOC_HQ_WANT(req) == voc_hq ? 32767 : 0;
    if (voc_xg == tgt && tgt)
        return;
    for (i = 0; i < n; i++) {
        voc_xg = voc_xg < tgt ? (voc_xg + 148 > tgt ? tgt : voc_xg + 148) : (voc_xg - 148 < tgt ? tgt : voc_xg - 148);
        out[i] = (int32_t)(((int64_t)out[i] * voc_xg) >> 15);
    }
}
