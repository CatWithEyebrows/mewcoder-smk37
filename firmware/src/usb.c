/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* (smk37-devtools harmoniser-spec.md §13w-5) the vocoder build: the USB stems' service and the audio in's receive in
 * RAM (.ram_hot; their two SIE helpers inlined): out of the flash and the cache the busy halves fight over, where their
 * time grew with the load (TIMER5 376 -> 618 us a half). Called through T5_FAR (RAM and the flash are beyond a call) */
#if BOARD_SMK37 && SMK_UAC_IN_PROBE && SMK_VOC_LEAN
#define T5HOT __attribute__((section(".ram_hot"), noinline, used, flatten))
static inline void *t5_far(void *p) { void *volatile q = p; return q; }
#define T5_FAR(fn) ((__typeof__(&fn))t5_far((void *)&fn))
#else
#define T5HOT
#define T5_FAR(fn) (fn)
#endif
/* USB full-speed device on USB0: a class-compliant USB-MIDI interface.
 * All SIE traffic happens in usb_poll(), called from the TIMER5 ISR at 2 kHz,
 * so INDEX is never shared and no USB IRQ is needed. MIDI in goes to a ring
 * the audio ISR drains; MIDI out comes from a ring the audio ISR fills.
 * SysEx F0 22 24 35 7D F7 (soft key) asks the main loop to enter UBOOT.
 * VID 0x1209 / PID 0x0001 is the pid.codes test id.
 * FELUCCA_CDC=1 adds a CDC-ACM serial function (IAD composite: EP2 notify,
 * EP3 bulk data) for the console in console.c.
 * FELUCCA_UAC=1 adds a USB audio input (UAC1, class compliant): the master
 * output as 16-bit stereo at 44.1 kHz on an isochronous asynchronous IN
 * endpoint (EP4), so a computer can record the FM-1 over the cable. audio.c
 * fills a ring (uac_render_start, uac_tap); uac_service sends one packet per
 * USB frame from the TIMER5 ISR, nested in the render too (main.c). The
 * update loader leaves both off: MIDI only.
 * SLOOP 2.5, after Felucca 1.1.5: FELUCCA_UAC_48K=1 (the default with FELUCCA_UAC) offers 48 kHz too, for
 * phones and apps that only take 48 kHz: the host picks the rate with SET_CUR (two discrete rates in the one alt
 * setting). The engines stay at 44.1 kHz; at 48 kHz uac_tap48 resamples (a polyphase FIR 160 / 147, uac_fir.h:
 * 12 taps a phase, Q15, Felucca's 24 x Q30 made smaller) into the ring. 44.1 kHz, the rate until a host asks
 * for another, sends the samples as before, bit for bit. */
#include "../hal/fm1_usb.h"   /* registers; relative, so the loader and the host tests find it too */
#ifndef FELUCCA_CDC
#define FELUCCA_CDC 0
#endif
#ifndef FELUCCA_UAC
#define FELUCCA_UAC 0
#endif
#ifndef FELUCCA_UAC_48K
#define FELUCCA_UAC_48K 1
#endif
#if !FELUCCA_UAC
#undef FELUCCA_UAC_48K
#define FELUCCA_UAC_48K 0
#endif
/* SMK-37, the stems' bring-up (smk37-port.yaml follow_up.stems first_tests): SMK_UAC_PROBE=1 describes the audio
 * input as 6 channels, 24 bit, 48 kHz only (packets up to 49 x 18 = 882 bytes) and sends test signals instead of
 * the music (uac6_probe_packet), to see that the chip sends such packets and the host's class driver takes them.
 * A test build only; 0 (the default) builds every package as before */
#ifndef SMK_UAC_PROBE
#define SMK_UAC_PROBE 0
#endif
/* SMK-37, the vocoder candidate's bring-up (smk37-devtools README, "Candidate"): SMK_UAC_IN_PROBE=1 adds audio FROM the
 * computer: a playback device, 2 ch 16 bit 48 kHz on EP2 OUT (UIN_EP: isochronous, adaptive: the host's clock), to the
 * headphones at -6 dB, resampled to the engines' rate with a servo on the ring's fill (uin_mix), or the vocoder's voice
 * (smk_vocoder.h, HOME > VOCODER). The console build only (FELUCCA_CDC=1); the console: `status`, uin_* voc_*.
 * With the stems probe too (SMK_UAC_PROBE=1, its test signals on the host's clock) the frames received go back out on
 * stems 4 and 5 (channels 3, 4) through a short ring: a bit-exact loopback (smk37-devtools uin_check.py). Without it
 * the USB audio input is SLOOP's as in any build (USB LAYOUT: stereo or the stems), each layout a device of its own
 * (serial ...-V*, -W*). Test builds only; 0 (the default) builds every package as before */
#ifndef SMK_UAC_IN_PROBE
#define SMK_UAC_IN_PROBE 0
#endif
#if SMK_UAC_IN_PROBE && !FELUCCA_CDC
#error "SMK_UAC_IN_PROBE: the console build (FELUCCA_CDC=1)"
#endif
#if SMK_UAC_IN_PROBE && !SMK_UAC_PROBE
/* uin_mode (smk_vocoder.h): HOME > USB > AUDIO IN (the owner's): 0 OFF, the audio received is ignored; 1 ON, track 3
 * is the audio track; 2 TEST, ON and, with a stems layout, the stems carry the probe's test signals and the playback
 * loopback (uac6_probe_packet) instead of the music. Live, not kept: OFF at start. (The playback device stays
 * described: taking it off the bus would be a re-plug, as USB LAYOUT) */
#define UIN_ON (uin_mode != 0u)
#define UIN_TEST (uin_mode == 2u)
#else
#define UIN_ON SMK_UAC_IN_PROBE
#define UIN_TEST SMK_UAC_PROBE
#endif
#define UIN_MAXF 49u                     /* the playback packets: 48 frames a ms from the host, one more allowed */
/* the playback stream's endpoint (OUT). EP4 OUT first: with a stems layout ~3 % of its packets were lost although
 * each was checked in time (2026-10-30: uin_ovr_short), STEREO none: EP4's two directions interfere while the stems'
 * large IN packets (up to 882 bytes) go out. EP2 OUT is free (the console's EP2 is IN, its notification) */
#define UIN_EP 2u
#define UIN_MAXP (UIN_MAXF * 4u)
/* SMK-37: the stems (smk37-port.yaml follow_up.stems). Menu USB > USB LAYOUT: STEREO (the master, as before), or 6
 * mono channels, 24 bit: DRUMS+RET (the drum groups + the shared FX return), SYNTHS+RET (the 3 synth tracks, the kit
 * as one stem, the return), ALL DRY (the synths, KICK, SNARE, HATS+PERC). fx.c makes the channels; at STEM RATE 48 KHZ
 * uac6_tap resamples them to 48 kHz (STEM FILTER: FULL 12 taps, LIGHT 8) into their own ring, at 44.1 KHZ they go in
 * as the engines make them; uac6_ring_packet sends 47..49 frames a packet (up to 882 bytes; 44.1: 43..46) as the
 * stereo stream does. Each layout and rate its own device (bcdDevice, serial). A new layout or rate: main.c takes the
 * keyboard off the bus and back (usb_unplug, usb_plug; ~1 s, the sound runs on) */
#if BOARD_SMK37 && FELUCCA_UAC_48K && !defined(FELUCCA_LOADER)
#define UAC6 1
#else
#define UAC6 0
#endif
#ifndef SMK_MESH_BUILD
#define SMK_MESH_BUILD 0                /* (core.h's default: the tests that include usb.c alone, uac6_test) */
#endif
#if SMK_UAC_PROBE && !UAC6
#error "SMK_UAC_PROBE: an SMK-37 build with the USB audio input at 48 kHz"
#endif
#if UAC6
enum { UL_STEREO, UL_DRUMS, UL_SYNTHS, UL_DRY, UL_N };
static uint8_t usb_layout;                      /* the menu's USB LAYOUT (project.c smkset), at the next start */
static uint8_t usb_layout_mode;                 /* this start's (main.c, before usb_start) */
#define uac6_on (SMK_UAC_PROBE || usb_layout_mode != UL_STEREO)
static int usb_layout_now(void) { return usb_layout_mode; }   /* (the menu: what this start presents) */
static uint8_t stem_rate;                       /* the menu's STEM RATE: bit 0 44.1 kHz (else 48), bit 1 16 bit (else 24;
                                                 * 2026-11-04: fits a single-TT hub's budget with AUDIO IN; project.c
                                                 * smkset) */
static uint8_t stem_rate_mode;                  /* this plug's (main.c; 0 with STEREO and in the probe) */
#define U6_441 (stem_rate_mode & 1u)            /* (this plug's stems at 44.1 kHz) */
#define U6_B16 ((stem_rate_mode >> 1) & 1u)     /* (.. in 16 bit) */
static uint8_t stem_light;                      /* the menu's STEM FILTER: 0 FULL (12 taps), 1 LIGHT (8 taps); live */
static uint8_t usb_replugging;                  /* main.c: off the bus for a re-plug (usb_retry waits for it) */
#else
#define uac6_on 0
#endif
enum { S_FADDR = 0, S_POWER = 1, S_INTRTX1 = 2, S_INTRTX2 = 3, S_INTRRX1 = 4, S_INTRRX2 = 5, S_INTRUSB = 6,
       S_INTRTX1E = 7, S_INTRTX2E = 8, S_INTRRX1E = 9, S_INTRRX2E = 10, S_INTRUSBE = 11, S_FRAME1 = 12,
       S_FRAME2 = 13, S_INDEX = 14,
       S_TXMAXP = 16, S_CSR0 = 17, S_TXCSR1 = 17, S_TXCSR2 = 18, S_RXMAXP = 19, S_RXCSR1 = 20, S_RXCSR2 = 21,
       S_COUNT0 = 22, S_RXCOUNT1 = 22, S_RXCOUNT2 = 23 };

static uint8_t ep0buf[64 + 4] __attribute__((aligned(4)));
static uint8_t ep1tx[64] __attribute__((aligned(4)));
static uint8_t ep1rx[64 + 4] __attribute__((aligned(4)));
#if FELUCCA_CDC
static uint8_t ep2tx[8] __attribute__((aligned(4)));
static uint8_t ep3tx[64] __attribute__((aligned(4)));
static uint8_t ep3rx[64 + 4] __attribute__((aligned(4)));
/* serial rings: in = host -> console (ISR writes), out = console -> host (ISR reads) */
#define CI_N 256u
#define CO_N 2048u
static uint8_t cdc_in[CI_N], cdc_out[CO_N];
static volatile uint32_t ci_w, ci_r, co_w, co_r;
static struct {
    uint8_t line[7];             /* line coding: just stored and echoed back */
    volatile uint8_t dtr;        /* host has the port open */
    uint8_t e0_rx;               /* SET_LINE_CODING data stage pending */
    uint8_t rx_pend;             /* EP3 OUT packet seen, not yet taken (the ring was full) */
    uint32_t rx_pkts, tx_pkts;
} cdc = {{0x00, 0xC2, 0x01, 0x00, 0, 0, 8}};   /* 115200 8N1 */
#endif

#if FELUCCA_UAC
/* USB audio input. The I2S clock is not locked to USB (about 44,117.6 Hz against the host's 44,100):
 * the endpoint is asynchronous, so each 1 ms packet carries what the ring holds, 44 or 45 frames
 * (the 44.1 pattern) and one more or one fewer while the ring's fill drifts out of its band.
 * The render writes HALF_FRAMES (128) frames every 2.9 ms; the fill measured when a render starts is
 * the low point of that saw tooth, and is kept in UA_LO..UA_HI. A frame waits in the ring for that fill
 * plus its place in the render: 80..256 frames, ~3.8 ms on average (256-frame halves and a 96..160
 * band: ~5.8 ms). Measured under load (65 % CPU): a 64..112 band started renders at
 * 48..119 with no glitch; one render was once seen 29 frames under the floor: a packet (46) must
 * still be in hand then. */
#define UA_N 512u                /* ring, frames (16-bit L | R << 16); a power of two */
#define UA_PRIME 104u            /* silence ahead of the first rendered frame */
#define UA_LO 80u                /* a render may start late: keep a packet and more in hand */
#define UA_HI 128u
#define UAC_RATE 44100u
#if FELUCCA_UAC_48K
/* 48 kHz: the same times in 48 kHz frames (x 160 / 147); a render of HALF_FRAMES gives 139..140 frames */
#define UA_PRIME48 113u
#define UA_LO48 87u
#define UA_HI48 139u
#define UA_REND48 ((HALF_FRAMES * 160u + 146u) / 147u)
#define UA_MAXF 49u              /* frames in the largest packet: 48 + 1 */
_Static_assert(UA_HI48 + UA_REND48 + UA_MAXF < UA_N, "the ring holds the band, a render and a packet (48 kHz)");
#else
#define UA_MAXF 46u              /* frames in the largest packet */
#endif
#define UAC_MAXP (UA_MAXF * 4u)
_Static_assert(UA_HI + HALF_FRAMES + UA_MAXF < UA_N, "the ring holds the band, a render and a packet");
static uint32_t ua_ring[UA_N];
static volatile uint32_t ua_w, ua_r;
static uint32_t ep4tx[UA_MAXF] __attribute__((aligned(4)));
static struct {
    volatile uint8_t alt;        /* streaming interface setting: 1 = the host records */
    volatile uint8_t r48;        /* the host's rate (SET_CUR): 1 = 48 kHz, 0 = 44.1 (bus reset) */
    uint8_t ring48;              /* the rate the ring was primed for (the render's; a change re-primes) */
    volatile uint8_t go;         /* the ring is primed: the consumer reads it (0: silence packets) */
    volatile uint8_t flowing;    /* the host takes our packets (it may set alt 1 well before it reads) */
    uint8_t queued;              /* a packet was queued since the stream (re)started */
    uint8_t feed;                /* this render feeds the ring (sampled when it starts) */
    uint8_t wait;                /* polls the queued packet has waited */
    uint8_t e0_rx;               /* SET_CUR sampling frequency: data stage pending */
    volatile uint32_t fill_min;  /* ring fill when the last render started */
    uint32_t acc;                /* 44.1 frames per ms: 0.1 frame steps */
    uint32_t last;               /* the last frame sent, repeated on an underrun */
    uint32_t starts, pkts, frames;               /* frames in packets sent from the ring */
    uint32_t underruns, overruns, missed;        /* glitches: ring empty (repeat), ring full (drop), no packet ready */
    uint32_t stalls;                             /* the host stopped reading for > 20 ms (alt still 1) */
    uint32_t adj_up, adj_down;                   /* packets one frame longer / shorter than the pattern */
    uint32_t fill_lo, fill_hi;                   /* range of fill_min since the stream started */
    uint32_t rate_sets;                          /* SET_CUR sampling frequency requests */
#if UAC6
    volatile uint8_t recentre;                   /* the render found the ring full: the next packet moves the reader
                                                  * to the band's middle (harmoniser-spec.md §13d; the reader is the
                                                  * ISR's, so the render only asks) */
    uint16_t fr_arm;                             /* the SIE frame the last packet was queued in (§13k) */
    uint32_t recentres;                          /* .. times it did */
    uint32_t skips;                              /* frames a queued packet sat through untaken (§13k: the host did not
                                                  * ask, or the answer missed the frame) */
    volatile uint32_t skip_pend;                 /* .. those not yet made up for (uac6_ring_packet) */
    uint32_t skip_drops;                         /* frames dropped for them (2026-11-21) */
#endif
} uac;
#if SMK_UAC_IN_PROBE
/* the frames received (16-bit L | R << 16), the host's 48 kHz: written by uin_rx (TIMER5); read by the loopback
 * (uac6_probe_packet, TIMER5) and the monitor (uin_mix, the audio ISR), each with its own index */
#define UIN_N 1024u                      /* a power of two: ~21 ms */
#define UIN_LB_T 96u                     /* the loopback's distance behind the writer, frames (2 ms) */
#define UIN_MON_T 384u                   /* the monitor's (8 ms), held by its servo: a render takes ~279 frames at once */
static uint8_t uin_rxb[UIN_MAXP + 4u] __attribute__((aligned(4)));   /* UIN_EP's DMA buffer */
static uint32_t uin_ring[UIN_N];
static volatile uint32_t uin_w;
static struct {
    volatile uint8_t alt;        /* the host plays (alt 1) */
    uint8_t e0_rx;               /* SET_CUR on the playback endpoint: its data stage (taken, ignored: 48 kHz only) */
    uint8_t lb_go, mon_go;
    uint32_t starts, pkts, frames, bad, ovr, derr, rate_sets;
    uint32_t lb_r, lb_last, lb_under, lb_resync;
    uint32_t mon_r, mon_frac, mon_step, mon_under, mon_resync;
    uint32_t mon_lo, mon_hi;     /* the monitor's fill (frames) since the stream started */
    int32_t mon_g, mon_ll, mon_lr;   /* (2026-11-13) a fade over a dropout: the gain (Q15, 32768 = through, exactly),
                                  * the last sample each side (after TRIM): running dry it fades to silence from there
                                  * (it cut to 0: a click), coming back it fades in (it started at full: a click) */
    uint16_t peak_l, peak_r;     /* |sample| since the console last read them */
    /* (2026-10-30, the stems layouts lost ~5 % of the packets, STEREO none: is the check late, or the hardware?)
     * the time between two checks of UIN_EP while the host plays (TIMER4 ticks), its longest, those over 1 ms; an
     * OverRun found after a short gap (< 0.75 ms: the check was in time, the packet was lost anyway) or a long one */
    uint32_t t_last, gap_max, gaps_over, ovr_short, ovr_long;
    uint32_t small;              /* packets under 47 frames (an endpoint whose FIFO cuts them short) */
} uin;
#endif
#if FELUCCA_UAC_48K
#include "uac_fir.h"
/* the resampler's input history: the last 16 frames, written twice so a window of UAC_FIR_N never wraps */
#define RS_H 16u
_Static_assert(RS_H >= UAC_FIR_N && (RS_H & (RS_H - 1u)) == 0, "the history holds a window");
static struct {
    int16_t l[2u * RS_H], r[2u * RS_H];   /* r right after l (the FIR loop reads both from one pointer) */
    uint32_t w;                  /* input frames written */
    uint32_t ph;                 /* the next output's phase, 0..159 */
} rs;
#endif
#endif

static struct {
    uint8_t up, config, pend_addr, has_pend_addr, e0_tx, e0_zlp;
    const uint8_t *e0_src;
    uint16_t e0_left;
    uint32_t resets, setups, rx_pkts, tx_pkts, sof_seen, timeouts, no_sof;
    uint32_t suspends, max_gap, retries, frame_stalls;   /* diagnostics: suspend events, longest run of polls without SOF */
    uint16_t frame, frame_same;  /* last SOF frame number and how long it has not moved (x 10 ms) */
    uint8_t detached;            /* usb_detach() was called: no retry */
    volatile uint8_t suspended;  /* bus idle > 3 ms (unplugged or host asleep): the UI hides "USB" */
    uint8_t last_setup[8];
    uint8_t sysex[16];
    uint8_t sx_len, sx_on;
    volatile uint8_t uboot_req;
    volatile uint8_t ota_req;    /* F0 22 24 35 7F F7: M-UPGRADE upgrade command (FELUCCA_OTA) */
    uint8_t rx_pend;             /* EP1 OUT packet seen, not yet taken (the MIDI ring was too full) */
    uint32_t rx_held, rx_bad;    /* packets held back (NAK) for room, malformed events ignored */
} usb;

#if FELUCCA_OTA
/* M-UPGRADE SysEx (ota.c): one received frame at a time (7-bit bytes between
 * F0 and F7; frames arriving while one is pending are dropped, the host
 * retries), and a TX ring of SysEx event packets sent before any MIDI. */
static uint8_t sx_frame[640];
static uint32_t sx_pos;
static volatile uint32_t sx_frame_len;
static volatile uint8_t sx_ready, sx_collect, sx_busy;
#define SXQ 64u
static uint32_t sx_out_q[SXQ];
static volatile uint32_t so_w, so_r;
#endif
/* Mewcoder Mesh: a second USB-MIDI port, the editor's (cable 1; mesh-ui-spec.md §9.6): a DAW keeps port 1 (notes,
 * clock, the CC map), the editor opens port 2 (SysEx only), so both run at once on Windows (one client a port). SysEx
 * is assembled from one cable at a time and its reply goes out on the cable it came from; cable 1's notes and clock
 * are ignored. FM-1 and the other builds: one port, byte-identical descriptors */
#if SMK_MESH_BUILD && FELUCCA_OTA && !defined(FELUCCA_LOADER)
#define SMK_MIDI2 1
static uint8_t sx_cab, sx_frame_cab, sx_tx_cab;         /* the cable assembling, the frame's, the replies' (<< 4 in a
                                                         * packet's byte 0) */
#else
#define SMK_MIDI2 0
#endif

/* MIDI rings: 4-byte USB-MIDI event packets */
#define MQ 64u
static uint32_t midi_in_q[MQ], midi_out_q[MQ];
static volatile uint32_t mi_w, mi_r, mo_w, mo_r;
static volatile uint8_t midi_in_lost;               /* (2.8.3) a note message did not fit: seq.c ends the MIDI notes held
                                                     * (a lost note-off must not leave a note stuck; after Melodee 1.5) */
static void midi_out_event(uint32_t pkt)            /* from the audio ISR */
{
#if BOARD_SMK37 && !defined(FELUCCA_LOADER)      /* (the update loader: no TRS) */
    smo_put(pkt);                                   /* SMK-37: the TRS jack too, with or without a computer */
#endif
    if (usb.config && mo_w - mo_r < MQ) {
        midi_out_q[mo_w % MQ] = pkt;
        RING_PUBLISH();
        mo_w++;
    }
}

/* ------------------------------------------------------- descriptors --- */
/* interfaces: 0 audio control, 1 MIDI streaming, 2 audio streaming (FELUCCA_UAC), then CDC's two.
 * bcdDevice: 3.00 MIDI, +0.01 CDC, +0.10 the audio input, +0.20 more with 48 kHz (2.5), +0.08 the audio
 * streaming interface first in the AC collection (2.7.2, UAC_BCD_AS) (hosts cache descriptors per version) */
#define UAC_BCD_AS (0x08 * FELUCCA_UAC)
#define CDC_IF (2 + FELUCCA_UAC + SMK_UAC_IN_PROBE)
#define UAC_AS_IF 2u
#define UIN_AS_IF 3u                     /* SMK_UAC_IN_PROBE: the playback stream's interface (CDC after it) */
#define CFG_LEN (101 + 74 * FELUCCA_CDC + 74 * FELUCCA_UAC + 3 * FELUCCA_UAC_48K + 74 * SMK_UAC_IN_PROBE + 32 * SMK_MIDI2)
#define MIDI2_BCD (0x40 * SMK_MIDI2)     /* (Mesh: + 0.40 with the editor's port, so the host reads the new descriptors) */
#define USB_NIF (2 + FELUCCA_UAC + 2 * FELUCCA_CDC + SMK_UAC_IN_PROBE)
#if FELUCCA_CDC
static const uint8_t DEV_DESC[18] = {18, 1, 0x00, 0x02, 0xEF, 0x02, 0x01, 64, 0x09, 0x12, 0x01, 0x00,
                                     0x01 + 0x10 * (FELUCCA_UAC + FELUCCA_UAC_48K) + UAC_BCD_AS + MIDI2_BCD, 0x03, 1, 2, 0,
                                     1};   /* misc/IAD */
static const uint8_t CFG_DESC[] = {
    9, 2, CFG_LEN & 0xFF, CFG_LEN >> 8, USB_NIF, 1, 0, 0x80, 50,
    8, 0x0B, 0, 2 + FELUCCA_UAC + SMK_UAC_IN_PROBE, 1, 1, 0, 0,   /* IAD: audio + MIDI (IF 0-1, 0-2; the probe 0-3) */
#else
#ifndef FELUCCA_USB_PID
#define FELUCCA_USB_PID 0x0001   /* the update loader is 0x0002 */
#endif
static const uint8_t DEV_DESC[18] = {18, 1, 0x10, 0x01, 0, 0, 0, 64, 0x09, 0x12, FELUCCA_USB_PID & 0xFF,
                                     FELUCCA_USB_PID >> 8, 0x00 + 0x10 * (FELUCCA_UAC + FELUCCA_UAC_48K) + UAC_BCD_AS + MIDI2_BCD, 0x03,
                                     1, 2, 0, 1};
static const uint8_t CFG_DESC[] = {
    9, 2, CFG_LEN & 0xFF, CFG_LEN >> 8, USB_NIF, 1, 0, 0x80, 50,
#endif
    9, 4, 0, 0, 0, 1, 1, 0, 0,
#if FELUCCA_UAC
    /* AC header 1.00, its collection: the audio streaming interface first, then the MIDI one (2.7.2, after
     * Felucca 1.5.1, #67). macOS up to 15 (the kernel's AppleUSBAudio, parseConfigurationDescriptor) drops the
     * MIDI streaming interface from the collection while it walks it with bInCollection's count: MIDI listed
     * first, the walk runs past the shortened list and gives up before the audio streaming interface, and no
     * audio input appears (MIDI still works). Listed last, MIDI is dropped at the end. The class spec gives the
     * order no meaning (Windows, Linux, macOS 26 take each listed interface on its own) */
#if SMK_UAC_IN_PROBE
    11, 0x24, 1, 0x00, 0x01, 53, 0, 3, UAC_AS_IF, UIN_AS_IF, 1,
#else
    10, 0x24, 1, 0x00, 0x01, 31, 0, 2, UAC_AS_IF, 1,
#endif
    12, 0x24, 2, 1, 0x03, 0x06, 0, 2, 0x03, 0x00, 0, 0, /* input terminal 1: line, 2 ch (L R) */
    9, 0x24, 3, 2, 0x01, 0x01, 0, 1, 0,                 /* output terminal 2: USB streaming, from 1 */
#if SMK_UAC_IN_PROBE
    12, 0x24, 2, 3, 0x01, 0x01, 0, 2, 0x03, 0x00, 0, 0, /* input terminal 3: USB streaming, 2 ch (L R) */
    9, 0x24, 3, 4, 0x01, 0x03, 0, 3, 0,                 /* output terminal 4: speaker, from 3 */
#endif
#else
    9, 0x24, 1, 0x00, 0x01, 9, 0, 1, 1,
#endif
    9, 4, 1, 0, 2, 1, 3, 0, 0,
    7, 0x24, 1, 0x00, 0x01, 0x41 + 32 * SMK_MIDI2, 0x00,
    6, 0x24, 2, 1, 1, 0,
    6, 0x24, 2, 2, 2, 0,
    9, 0x24, 3, 1, 3, 1, 2, 1, 0,
    9, 0x24, 3, 2, 4, 1, 1, 1, 0,
#if SMK_MIDI2
    6, 0x24, 2, 1, 5, 0,                                /* cable 1 (the editor's port): embedded IN jack 5, */
    6, 0x24, 2, 2, 6, 0,                                /* external IN 6, */
    9, 0x24, 3, 1, 7, 1, 6, 1, 0,                       /* embedded OUT 7 (from 6), */
    9, 0x24, 3, 2, 8, 1, 5, 1, 0,                       /* external OUT 8 (from 5) */
    9, 5, 0x01, 2, 64, 0, 0, 0, 0,
    6, 0x25, 1, 2, 1, 5,                                /* EP1 OUT: embedded IN jacks 1, 5 (cables 0, 1) */
    9, 5, 0x81, 2, 64, 0, 0, 0, 0,
    6, 0x25, 1, 2, 3, 7,                                /* EP1 IN: embedded OUT jacks 3, 7 */
#else
    9, 5, 0x01, 2, 64, 0, 0, 0, 0,
    5, 0x25, 1, 1, 1,
    9, 5, 0x81, 2, 64, 0, 0, 0, 0,
    5, 0x25, 1, 1, 3,
#endif
#if FELUCCA_UAC
    9, 4, UAC_AS_IF, 0, 0, 1, 2, 0, 0,                  /* IF2 audio streaming, alt 0: no bandwidth */
    9, 4, UAC_AS_IF, 1, 1, 1, 2, 0, 0,                  /* alt 1: the stream */
    7, 0x24, 1, 2, 1, 0x01, 0x00,                       /* AS general: terminal 2, delay 1, PCM */
#if FELUCCA_UAC_48K
    14, 0x24, 2, 1, 2, 2, 16, 2, 0x44, 0xAC, 0x00, 0x80, 0xBB, 0x00,   /* type I: 2 ch, 16 bit, 44100 / 48000 */
#else
    11, 0x24, 2, 1, 2, 2, 16, 1, UAC_RATE & 0xFF, (UAC_RATE >> 8) & 0xFF, UAC_RATE >> 16,
                                                        /* type I: 2 ch, 16 bit, one rate */
#endif
    9, 5, 0x84, 0x05, UAC_MAXP & 0xFF, UAC_MAXP >> 8, 1, 0, 0,   /* EP4 IN isochronous async, 1 ms */
    7, 0x25, 1, 0x01, 0, 0, 0,                          /* CS endpoint: sampling frequency control */
#if SMK_UAC_IN_PROBE
    9, 4, UIN_AS_IF, 0, 0, 1, 2, 0, 0,                  /* IF3 audio streaming (playback), alt 0: no bandwidth */
    9, 4, UIN_AS_IF, 1, 1, 1, 2, 0, 0,                  /* alt 1: the stream */
    7, 0x24, 1, 3, 1, 0x01, 0x00,                       /* AS general: terminal 3, delay 1, PCM */
    11, 0x24, 2, 1, 2, 2, 16, 1, 0x80, 0xBB, 0x00,      /* type I: 2 ch, 16 bit, 48000 */
    9, 5, UIN_EP, 0x09, UIN_MAXP & 0xFF, UIN_MAXP >> 8, 1, 0, 0,   /* UIN_EP OUT isochronous adaptive, 1 ms */
    7, 0x25, 1, 0x00, 0, 0, 0,                          /* CS endpoint: no controls */
#endif
#endif
#if FELUCCA_CDC
    8, 0x0B, CDC_IF, 2, 2, 2, 1, 0,                     /* IAD: CDC ACM (IF 2-3, 3-4) */
    9, 4, CDC_IF, 0, 1, 2, 2, 1, 0,                     /* communication */
    5, 0x24, 0x00, 0x10, 0x01,                          /* header 1.10 */
    5, 0x24, 0x01, 0x00, CDC_IF + 1,                    /* call management: the data IF */
    4, 0x24, 0x02, 0x02,                                /* ACM: line coding + state */
    5, 0x24, 0x06, CDC_IF, CDC_IF + 1,                  /* union */
    7, 5, 0x82, 3, 8, 0, 16,                            /* EP2 IN interrupt (never sent) */
    9, 4, CDC_IF + 1, 0, 2, 0x0A, 0, 0, 0,              /* data */
    7, 5, 0x03, 2, 64, 0, 0,                            /* EP3 OUT bulk */
    7, 5, 0x83, 2, 64, 0, 0,                            /* EP3 IN bulk */
#endif
};
typedef char cfg_len_ok[sizeof CFG_DESC == CFG_LEN ? 1 : -1];
#if FELUCCA_CDC
/* SLOOP 2.4, after Felucca 1.0.3 (#67): menu USB SERIAL. ON presents the serial console as before (the
 * descriptors above, byte for byte); OFF, the default, presents the device as a FELUCCA_CDC=0 build does: class 0,
 * no IAD, audio + MIDI only (the same bytes: tests/uac_test.c compares them). With the console, macOS 13-15 let
 * Apple's CDC composite driver take the device and the USB audio input never appears. The console is a developer
 * tool; the editor, the installer and the soft key use USB-MIDI. Read once, before usb_start (main.c: the settings
 * are loaded first), so the host sees one device from the start */
static uint8_t usb_cdc_on;
static const uint8_t DEV_DESC_PLAIN[18] = {18, 1, 0x10, 0x01, 0, 0, 0, 64, 0x09, 0x12, 0x01, 0x00,
                                           0x00 + 0x10 * (FELUCCA_UAC + FELUCCA_UAC_48K) + UAC_BCD_AS, 0x03, 1, 2, 0, 1};
#define CFG_PLAIN_LEN (CFG_LEN - 74)                    /* without the audio IAD (8) and the CDC block (66) */
static uint8_t cfg_plain[CFG_PLAIN_LEN];
static const uint8_t *cfg_plain_get(void)
{
    if (!cfg_plain[0]) {
        memcpy(cfg_plain, CFG_DESC, 9);
        cfg_plain[2] = CFG_PLAIN_LEN & 0xFF;
        cfg_plain[3] = CFG_PLAIN_LEN >> 8;
        cfg_plain[4] = USB_NIF - 2;
        memcpy(cfg_plain + 9, CFG_DESC + 17, CFG_PLAIN_LEN - 9);
    }
    return cfg_plain;
}
static int usb_cdc_now(void) { return usb_cdc_on; }   /* (the menu: what this start presents) */
#else
static int usb_cdc_now(void) { return 0; }
#endif
static const uint8_t STR0[4] = {4, 3, 0x09, 0x04};
static const uint8_t STR1[] = {42, 3, 'H', 0, 0xFC, 0, 'g', 0, 'e', 0, 'l', 0, 't', 0, 'o', 0, 'n', 0, ' ', 0, 'I', 0,
                               'n', 0, 's', 0, 't', 0, 'r', 0, 'u', 0, 'm', 0, 'e', 0, 'n', 0, 't', 0, 's', 0};
#ifdef FELUCCA_LOADER
static const uint8_t STR2[] = {30, 3, 'F', 0, 'e', 0, 'l', 0, 'u', 0, 'c', 0, 'c', 0, 'a', 0, ' ', 0, 'U', 0, 'p', 0,
                               'd', 0, 'a', 0, 't', 0, 'e', 0};
#elif SMK_MESH_BUILD
/* Mewcoder Mesh's own name (the owner, 2026-12-07): its ports were "Felucca" / "MIDIIN2 (Felucca)", the FM-1's name,
 * so Live and the editor could not tell the units apart; now "Mewcoder Mesh" / "MIDIIN2 (Mewcoder Mesh)" (sn_string's
 * "SMK37M-" makes it a new device on Windows, which keeps a device's first name) */
static const uint8_t STR2[] = {28, 3, 'M', 0, 'e', 0, 'w', 0, 'c', 0, 'o', 0, 'd', 0, 'e', 0, 'r', 0, ' ', 0, 'M', 0,
                               'e', 0, 's', 0, 'h', 0};
#else
static const uint8_t STR2[] = {16, 3, 'F', 0, 'e', 0, 'l', 0, 'u', 0, 'c', 0, 'c', 0, 'a', 0};
#endif

#if FELUCCA_UAC_48K
/* SLOOP 2.7 beta: menu AUDIO > USB RATE, for the hosts that record the stream badly (reports: Android phones,
 * distorted, while a computer records clean). main.c sets usb_rate_mode before usb_start; a change takes effect
 * at the next start, as USB SERIAL does (the host reads the descriptors when the FM-1 appears).
 *   0 AUTO  44.1 and 48 kHz, the host picks: the descriptors of 2.5 / 2.6 (2.7.2: with the AC collection's new
 *           order, bcdDevice x.28);
 *   1 44.1  44.1 kHz only: the descriptors of a FELUCCA_UAC_48K=0 build (SLOOP 2.4's) byte for byte: the format
 *           of one rate, packets of 46 frames at most, bcdDevice x.1x; the resampler never runs, the samples
 *           go out as rendered;
 *   2 48    48 kHz only (bcdDevice x.3x, a version of its own: hosts cache descriptors per version).
 * The copies are made from the descriptors above (CDC or not) when the host asks for them. */
static uint8_t usb_rate_mode;
static uint8_t dev_rate[18], cfg_rate[CFG_LEN];
static void rate_desc(const uint8_t **d, uint16_t *l, int cfg)
{
    const uint8_t *src = *d;
    uint32_t n = *l, off, k = 0;
    if (!usb_rate_mode || usb_rate_mode > 2u)
        return;
    if (!cfg) {
        memcpy(dev_rate, src, 18);
        dev_rate[12] = (uint8_t)(usb_rate_mode == 1u ? dev_rate[12] - 0x10u : dev_rate[12] + 0x10u);
        *d = dev_rate;
        return;
    }
    for (off = 0; off < n && src[off] >= 2u && off + src[off] <= n; off += src[off]) {
        const uint8_t *p = src + off;
        uint8_t *q = cfg_rate + k;
        if (p[0] == 14u && p[1] == 0x24u && p[2] == 2u && p[3] == 1u && p[7] == 2u) {   /* type I: one rate */
            memcpy(q, p, 11);
            q[0] = 11u;
            q[7] = 1u;
            if (usb_rate_mode == 2u)
                memcpy(q + 8, p + 11, 3);              /* 48000 */
            k += 11u;
            continue;
        }
        memcpy(q, p, p[0]);
        if (usb_rate_mode == 1u && p[0] == 9u && p[1] == 5u && p[2] == 0x84u) {   /* 46 frames at most */
            q[4] = (uint8_t)((46u * 4u) & 0xFFu);
            q[5] = (uint8_t)((46u * 4u) >> 8);
        }
        k += p[0];
    }
    cfg_rate[2] = (uint8_t)(k & 0xFFu);
    cfg_rate[3] = (uint8_t)(k >> 8);
    *d = cfg_rate;
    *l = (uint16_t)k;
}
static int usb_rate_now(void) { return usb_rate_mode; }   /* (the menu: what this start offers) */
#else
static void rate_desc(const uint8_t **d, uint16_t *l, int cfg) { (void)d, (void)l, (void)cfg; }
static int usb_rate_now(void) { return 0; }
#endif

/* SMK-37: a USB serial number (string 3), one per unit and USB layout: without one Windows keys the device to the port
 * it is in, so another port or another layout is a new device with new names and the user's renames are lost (the
 * owner's VB-Matrix lost its slots). "SMK37-" + the flash's unique ID folded to 12 hex digits (project.c reads it at
 * boot: fl_uid_ram) + "-" + the layout (ST stereo, S4 / S8 stereo with USB RATE 44.1 / 48 KHZ, DR / SY / AD the stems
 * layouts, P6 the stems probe): each set of descriptors its own stable device in any port, two units apart. The FM-1
 * build and the update loader: no serial, as before */
#define SMK_SN UAC6
#if SMK_SN
static uint8_t smk_uid[16];                     /* the flash's unique ID (project.c persist_boot) */
static uint8_t dev_sn[18], sn_str[2u + 2u * 22u];
static void sn_desc(const uint8_t **d)
{
    memcpy(dev_sn, *d, 18);
    dev_sn[16] = 3;                                     /* iSerialNumber */
    *d = dev_sn;
}
static int sn_string(const uint8_t **d, uint16_t *l)
{
    static const char HEX[] = "0123456789ABCDEF";
#if SMK_MESH_BUILD
    char s[23] = "SMK37M-";                             /* (Mesh: a device of its own, STR2) */
#else
    char s[23] = "SMK37-";
#endif
    uint8_t f[6] = {0};
    uint32_t i, n = SMK_MESH_BUILD ? 7u : 6u;
    for (i = 0; i < 16u; i++)
        f[i % 6u] ^= smk_uid[i];
    for (i = 0; i < 6u; i++)
        s[n++] = HEX[f[i] >> 4], s[n++] = HEX[f[i] & 15u];
    s[n++] = '-';
    {
        static const char TAG[UL_N + 12][3] = {"ST", "DR", "SY", "AD", "P6", "S4", "S8", "D4", "Y4", "A4",
                                               "D6", "Y6", "A6", "D1", "Y1", "A1"};   /* (16 bit: 48, 44.1) */   /* (the
                                                         * probe, then STEREO with USB RATE 44.1 / 48, then the stems
                                                         * at STEM RATE 44.1: descriptors of their own, so devices of
                                                         * their own; AUTO keeps ST) */
        uint32_t ti = SMK_UAC_PROBE ? UL_N : usb_layout_mode % UL_N;
        const char *t;
        if (ti == UL_STEREO && (usb_rate_mode == 1u || usb_rate_mode == 2u))
            ti = UL_N + usb_rate_mode;
        else if (ti != UL_STEREO && ti < UL_N && stem_rate_mode)
            ti = UL_N + 3u + 3u * (stem_rate_mode - 1u) + ti - 1u;   /* (44.1; 16 bit at 48, at 44.1) */
        t = TAG[ti];
#if SMK_UAC_IN_PROBE
        {   /* the playback input: other descriptors, so devices of their own (with the stems probe: PI) */
            static const char UTAG[UL_N + 12][3] = {"VS", "VD", "VY", "VA", "PI", "V4", "V8", "WD", "WY", "WA",
                                                    "XD", "XY", "XA", "ZD", "ZY", "ZA"};
            t = SMK_UAC_PROBE ? "PI" : UTAG[ti];
        }
#endif
        s[n++] = t[0];
        s[n++] = t[1];
    }
    for (i = 0; i < n; i++)
        sn_str[2u + 2u * i] = (uint8_t)s[i], sn_str[3u + 2u * i] = 0;
    sn_str[0] = (uint8_t)(2u + 2u * n);
    sn_str[1] = 3;
    *d = sn_str;
    *l = sn_str[0];
    return 1;
}
#endif

#if UAC6
/* the stems' descriptors, made from the ones above (CDC or not): the input terminal 6 channels with no spatial
 * positions, named by strings 4..9 (iChannelNames); the format 6 x 24 bit (3-byte subframes) at 48000 (STEM RATE 44.1:
 * 44100) only; EP4's size 882; bcdDevice x.4x DRUMS+RET, x.5x SYNTHS+RET, x.6x ALL DRY, x.7x the probe, x.8x .. x.Ax
 * the three at 44.1: a version each (hosts cache descriptors per version) */
#define U6_CH 6u
#define U6_MAXF 49u
#define U6_MAXP (U6_MAXF * U6_CH * 3u)
/* the largest packet this plug sends, which the host reserves on the bus whether it is used or not: 48 kHz 48 +-1
 * frames, 44.1 44 / 45 +-1 (so 46), 3 bytes a sample or 2 (16 bit). A single-TT hub budgets about 1000 bytes a frame
 * for full-speed isochronous: 24 bit at 48 (882) + AUDIO IN (196) does not fit, 16 bit (588 / 552) does */
#define U6_MAXP_NOW ((U6_441 ? 46u : 49u) * U6_CH * (U6_B16 ? 2u : 3u))
static uint8_t dev_u6[18], cfg_u6[CFG_LEN];
static void uac6_desc(const uint8_t **d, uint16_t *l, int cfg)
{
    const uint8_t *src = *d;
    uint32_t n = *l, off, k = 0, cur_if = 0;
    if (!cfg) {
        memcpy(dev_u6, src, 18);
        dev_u6[12] = (uint8_t)((dev_u6[12] & 0x0Fu) |
                               (SMK_UAC_PROBE ? 0x70u : (U6_441 ? 0x70u : 0x30u) + 0x10u * usb_layout_mode));
        dev_u6[12] ^= (uint8_t)(U6_B16 ? 0x08u : 0u);   /* (16 bit: a version of its own) */
#if SMK_UAC_IN_PROBE
        dev_u6[13] = 0x04;                              /* (the playback probe: a version of its own, 4.x) */
#endif
        *d = dev_u6;
        return;
    }
    for (off = 0; off < n && src[off] >= 2u && off + src[off] <= n; off += src[off]) {
        const uint8_t *p = src + off;
        uint8_t *q = cfg_u6 + k;
        if (p[1] == 4u)
            cur_if = p[2];                              /* (the format and terminal below: the recording stream's) */
        if ((p[0] == 14u || p[0] == 11u) && p[1] == 0x24u && p[2] == 2u && p[3] == 1u && cur_if == UAC_AS_IF) {
                                                        /* type I format */
            static const uint8_t F6[11] = {11, 0x24, 2, 1, U6_CH, 3, 24, 1, 48000u & 0xFF, (48000u >> 8) & 0xFF,
                                           48000u >> 16};
            memcpy(q, F6, 11);
            if (U6_B16)
                q[5] = 2, q[6] = 16;                    /* (2 bytes a subframe, 16 bit) */
            if (U6_441)
                q[8] = UAC_RATE & 0xFFu, q[9] = (UAC_RATE >> 8) & 0xFFu, q[10] = UAC_RATE >> 16;
            k += 11u;
            continue;
        }
        memcpy(q, p, p[0]);
        if (p[0] == 12u && p[1] == 0x24u && p[2] == 2u && p[3] == 1u) {   /* the input terminal (1: the music) */
            q[7] = U6_CH;
            q[8] = q[9] = 0;                                                /* wChannelConfig: none */
            q[10] = 4;                                                      /* iChannelNames: strings 4.. */
        }
        if (p[0] == 9u && p[1] == 5u && p[2] == 0x84u) {
            q[4] = (uint8_t)(U6_MAXP_NOW & 0xFFu);
            q[5] = (uint8_t)(U6_MAXP_NOW >> 8);
        }
        k += p[0];
    }
    cfg_u6[2] = (uint8_t)(k & 0xFFu);
    cfg_u6[3] = (uint8_t)(k >> 8);
    *d = cfg_u6;
    *l = (uint16_t)k;
}
/* the channel names of each layout (the probe: DRUMS+RET's), as USB string descriptors made when asked */
#if SMK_MESH_BUILD
static const char *const U6_NAMES[UL_N][U6_CH] = {     /* Mesh (item 11, fx.c mesh_outs): three stereo pairs */
    {"", "", "", "", "", ""},
    {"WET L", "WET R", "DRY L", "DRY R", "FX L", "FX R"},
    {"WET L", "WET R", "DRY L", "DRY R", "SYNTH L", "SYNTH R"},
    {"VOC L", "VOC R", "HARM L", "HARM R", "MS L", "MS R"}};
#else
static const char *const U6_NAMES[UL_N][U6_CH] = {
    {"", "", "", "", "", ""},
    {"KICK", "SNARE", "HATS", "PERC", "RET L", "RET R"},
    {"SYN 1", "SYN 2", "SYN 3", "DRUMS", "RET L", "RET R"},
    {"SYN 1", "SYN 2", "SYN 3", "KICK", "SNARE", "HATS+PERC"}};
#endif
#ifndef SMK_PAIR_STATE                                  /* (fx.c's STEREO PAIR; a host test of this file alone) */
#define SP_RET 0u
#define SP_DRUMS 1u
#define SP_T1 2u
#define SP_N 5u
static uint8_t smk_pair;
#define SMK_PAIR_STATE 1
#endif
static uint8_t u6_str[2u + 2u * 9u];
static int uac6_str(uint32_t i, const uint8_t **d, uint16_t *l)
{
    const char *s;
    uint32_t k = 0;
    if (i < 4u || i >= 4u + U6_CH)
        return 0;
    s = U6_NAMES[SMK_UAC_PROBE ? UL_DRUMS : usb_layout_mode % UL_N][i - 4u];
    if (!SMK_UAC_PROBE && !SMK_MESH_BUILD && usb_layout_mode % UL_N == UL_SYNTHS && smk_pair && smk_pair < SP_N) {   /* STEREO PAIR (fx.c) */
        static const char *const PL[SP_N][2] = {{"RET L", "RET R"}, {"DRUMS L", "DRUMS R"}, {"SYN 1 L", "SYN 1 R"},
                                                {"SYN 2 L", "SYN 2 R"}, {"SYN 3 L", "SYN 3 R"}};
        uint32_t slot = smk_pair == SP_DRUMS ? 3u : (uint32_t)smk_pair - SP_T1, ch = i - 4u;
        if (ch == slot)
            s = "RET";
        else if (ch >= 4u)
            s = PL[smk_pair][ch - 4u];
    }
    for (; *s && k < 9u; s++, k++)
        u6_str[2u + 2u * k] = (uint8_t)*s, u6_str[3u + 2u * k] = 0;
    u6_str[0] = (uint8_t)(2u + 2u * k);
    u6_str[1] = 3;
    *d = u6_str;
    *l = u6_str[0];
    return 1;
}
#endif

static int get_desc(uint32_t wvalue, const uint8_t **d, uint16_t *l)
{
    switch (wvalue >> 8) {
    case 1:
        *d = DEV_DESC;
        *l = sizeof DEV_DESC;
#if FELUCCA_CDC
        if (!usb_cdc_on)
            *d = DEV_DESC_PLAIN;
#endif
        rate_desc(d, l, 0);
#if UAC6
        if (uac6_on)
            uac6_desc(d, l, 0);
#endif
#if SMK_SN
        sn_desc(d);
#endif
        return 1;
    case 2:
        *d = CFG_DESC;
        *l = sizeof CFG_DESC;
#if FELUCCA_CDC
        if (!usb_cdc_on) {
            *d = cfg_plain_get();
            *l = CFG_PLAIN_LEN;
        }
#endif
        rate_desc(d, l, 1);
#if UAC6
        if (uac6_on)
            uac6_desc(d, l, 1);
#endif
        return 1;
    case 3:
        switch (wvalue & 0xFFu) {
        case 0:
            *d = STR0;
            *l = sizeof STR0;
            return 1;
        case 1:
            *d = STR1;
            *l = sizeof STR1;
            return 1;
        case 2:
            *d = STR2;
            *l = sizeof STR2;
            return 1;
#if SMK_SN
        case 3:
            return sn_string(d, l);
#endif
        default:
#if UAC6
            return uac6_on && uac6_str(wvalue & 0xFFu, d, l);
#else
            return 0;
#endif
        }
    default:
        return 0;
    }
}

/* ---------------------------------------------------------- the SIE --- */
static void sie_wr(uint32_t r, uint32_t v)
{
    uint32_t n = 20000;
    if (!fm1_usb_sie_on())
        return;
    fm1_usb_sie_wr_start(r, v);
    while (!fm1_usb_sie_done() && --n)
        ;
    if (n)
        usb.timeouts = 0;                               /* consecutive failures only */
    else if (++usb.timeouts > 50u)
        usb.up = 0;                                     /* SIE dead (no clock?): stop polling it */
}

static uint32_t sie_rd(uint32_t r)
{
    uint32_t n = 20000;
    if (!fm1_usb_sie_on())
        return 0;
    fm1_usb_sie_rd_start(r);
    while (!fm1_usb_sie_done())
        if (!--n) {
            if (++usb.timeouts > 50u)
                usb.up = 0;
            return 0;
        }
    usb.timeouts = 0;
    return fm1_usb_sie_data();
}

#if FELUCCA_UAC
static void uac_ep4_reset(void)                         /* drop a queued packet; isochronous mode */
{
    sie_wr(S_INDEX, 4);
    sie_wr(S_TXCSR1, 0x48);                             /* ClrDataTog + FlushFIFO (SDK usb_g_ep_config) */
    sie_wr(S_TXCSR2, 0);
    sie_wr(S_TXCSR1, 0);
    sie_wr(S_TXCSR2, 0x40);                             /* ISO */
}

#if SMK_UAC_IN_PROBE
static void uin_ep_reset(void)                          /* UIN_EP OUT: flush, isochronous; its DMA buffer */
{
#if UIN_EP == 4
    fm1_usb_ep4_rxbuf(uin_rxb);
#else
    fm1_usb_ep_rxbuf(UIN_EP, uin_rxb);
#endif
    fm1_usb_ep_enable(1u << UIN_EP);
    sie_wr(S_INDEX, UIN_EP);
    sie_wr(S_RXMAXP, 0xFF);
    sie_wr(S_RXCSR1, 0x90);                             /* ClrDataTog + FlushFIFO (as EP1 / EP3) */
    sie_wr(S_RXCSR2, 0x40);                             /* ISO */
}
static void uin_stream(uint32_t alt)                    /* SET_INTERFACE, configuration, bus reset */
{
    uin.lb_go = 0;
    uin.mon_go = 0;
    uin.lb_r = uin.mon_r = uin_w;                       /* (each starts once UIN_LB_T / UIN_MON_T frames are in) */
    uin.lb_last = 0;
    RING_PUBLISH();
    uin.alt = (uint8_t)alt;
    if (alt) {
        uin.starts++;
        uin.mon_lo = 0xFFFFFFFFu;
        uin.mon_hi = 0;
    }
}
#endif

static void uac_stream(uint32_t alt)                    /* SET_INTERFACE, configuration, bus reset */
{
    uac.go = 0;                                         /* the next render primes the ring again */
    uac.flowing = 0;                                    /* ... once the host has taken a packet */
    uac.queued = 0;
    uac.wait = 0;
    RING_PUBLISH();
    uac.alt = (uint8_t)alt;
    uac.acc = 0;
    uac.last = 0;
    if (alt) {                                          /* (the fill range of the last stream stays readable) */
        uac.starts++;
        uac.fill_lo = 0xFFFFFFFFu;
        uac.fill_hi = 0;
    }
}
#endif

#if FELUCCA_UAC
/* SET_CUR sampling frequency (any time: before or after SET_INTERFACE; a bus reset or a new configuration go
 * back to 44.1). 48 kHz when built with it and asked for (the nearer of the two), else 44.1. A change restarts
 * the stream: silence packets until the next render primes the ring at the new rate. */
static void uac_rate_set(uint32_t hz)
{
    uint8_t r48 = (uint8_t)(FELUCCA_UAC_48K && hz >= (UAC_RATE + 48000u) / 2u);
#if FELUCCA_UAC_48K
    if (usb_rate_mode == 1u || usb_rate_mode == 2u)
        r48 = (uint8_t)(usb_rate_mode == 2u);           /* (menu USB RATE: the one rate described) */
#endif
#if UAC6
    if (uac6_on)
        r48 = !U6_441;                                  /* the stems: the one rate described (a host may never send
                                                         * SET_CUR) */
#endif
    if (r48 == uac.r48)
        return;
    uac.go = 0;
    RING_PUBLISH();
    uac.r48 = r48;
    uac.acc = 0;
    uac.pkts = uac.frames = 0;
}
#endif

static void ep1_config(void)
{
    fm1_usb_ep_txbuf(1, ep1tx);
    fm1_usb_ep_rxbuf(1, ep1rx);
    sie_wr(S_INDEX, 1);
    sie_wr(S_TXMAXP, 0xFF);
    sie_wr(S_TXCSR1, 0x48);
    sie_wr(S_TXCSR2, 0);
    sie_wr(S_RXMAXP, 0xFF);
    sie_wr(S_RXCSR1, 0x90);
    sie_wr(S_RXCSR2, 0);
    sie_wr(S_INTRRX1E, 0x02);
    fm1_usb_ep_enable(1u << 1);
#if FELUCCA_CDC
    fm1_usb_ep_txbuf(2, ep2tx);
    sie_wr(S_INDEX, 2);
    sie_wr(S_TXMAXP, 0xFF);
    sie_wr(S_TXCSR1, 0x48);
    sie_wr(S_TXCSR2, 0);
    fm1_usb_ep_txbuf(3, ep3tx);
    fm1_usb_ep_rxbuf(3, ep3rx);
    sie_wr(S_INDEX, 3);
    sie_wr(S_TXMAXP, 0xFF);
    sie_wr(S_TXCSR1, 0x48);
    sie_wr(S_TXCSR2, 0);
    sie_wr(S_RXMAXP, 0xFF);
    sie_wr(S_RXCSR1, 0x90);
    sie_wr(S_RXCSR2, 0);
    sie_wr(S_INTRRX1E, 0x0A);
    fm1_usb_ep_enable((1u << 2) | (1u << 3));
    cdc.rx_pend = 1;                                    /* look once: a packet may already wait */
#endif
#if FELUCCA_UAC
    fm1_usb_ep4_txbuf(ep4tx);
    sie_wr(S_INDEX, 4);
    sie_wr(S_TXMAXP, 0xFF);
    uac_ep4_reset();
#if SMK_UAC_IN_PROBE
    uin_ep_reset();
    uin_stream(0);
#endif
    fm1_usb_ep_enable(1u << 4);
    uac_stream(0);
#endif
}

static void e0_chunk(void)
{
    uint32_t n = usb.e0_left > 64u ? 64u : usb.e0_left, i;
    int last;
    for (i = 0; i < n; i++)
        ep0buf[i] = usb.e0_src[i];
    fm1_usb_ep0_send(ep0buf, n);
    usb.e0_src += n;
    usb.e0_left = (uint16_t)(usb.e0_left - n);
    last = usb.e0_left == 0 && !(n == 64u && usb.e0_zlp);
    if (usb.e0_left == 0 && n == 64u)
        usb.e0_zlp = 0;
    sie_wr(S_INDEX, 0);
    sie_wr(S_CSR0, last ? 0x0A : 0x02);
    if (last)
        usb.e0_tx = 0;
}

static void e0_send(const uint8_t *p, uint16_t len, uint16_t wlen)
{
    if (len > wlen)
        len = wlen;
    usb.e0_src = p;
    usb.e0_left = len;
    usb.e0_zlp = (len < wlen) && (len % 64u == 0);
    usb.e0_tx = 1;
    sie_wr(S_INDEX, 0);
    sie_wr(S_CSR0, 0x40);
    e0_chunk();
}

static void ep0_service(void)
{
    static const uint8_t zero2[2];
    uint32_t csr, i;
    uint16_t wvalue, wlength;
    uint8_t *s = usb.last_setup;
    if (usb.has_pend_addr) {
        sie_wr(S_FADDR, usb.pend_addr);
        usb.has_pend_addr = 0;
    }
    sie_wr(S_INDEX, 0);
    csr = sie_rd(S_CSR0);
    if (csr & 0x04u) {                                  /* SentStall */
        sie_wr(S_CSR0, 0);
        usb.e0_tx = 0;
#if FELUCCA_CDC
        cdc.e0_rx = 0;
#endif
#if FELUCCA_UAC
        uac.e0_rx = 0;
#endif
#if SMK_UAC_IN_PROBE
        uin.e0_rx = 0;
#endif
        return;
    }
    if (csr & 0x10u) {                                  /* SetupEnd: the host abandoned the transfer */
        sie_wr(S_CSR0, 0x80);
        usb.e0_tx = 0;
#if FELUCCA_CDC
        cdc.e0_rx = 0;                                  /* else the next SETUP is taken as line coding */
#endif
#if FELUCCA_UAC
        uac.e0_rx = 0;
#endif
#if SMK_UAC_IN_PROBE
        uin.e0_rx = 0;
#endif
    }
    if (usb.e0_tx) {
        if (!(csr & 0x02u))
            e0_chunk();
        return;
    }
    if (!(csr & 0x01u))
        return;
    fm1_usb_rx_sync();
#if FELUCCA_CDC
    if (cdc.e0_rx) {                                    /* SET_LINE_CODING data stage */
        uint32_t n = sie_rd(S_COUNT0);
        for (i = 0; i < 7u && i < n; i++)
            cdc.line[i] = ep0buf[i];
        cdc.e0_rx = 0;
        goto ack;
    }
#endif
#if FELUCCA_UAC
    if (uac.e0_rx) {                                    /* SET_CUR sampling frequency: 3 bytes, Hz */
        uac.rate_sets++;
        if (sie_rd(S_COUNT0) >= 3u)
            uac_rate_set(ep0buf[0] | (uint32_t)ep0buf[1] << 8 | (uint32_t)ep0buf[2] << 16);
        uac.e0_rx = 0;
        goto ack;
    }
#endif
#if SMK_UAC_IN_PROBE
    if (uin.e0_rx) {                                    /* SET_CUR on the playback endpoint: 48 kHz only */
        uin.rate_sets++;
        uin.e0_rx = 0;
        goto ack;
    }
#endif
    for (i = 0; i < 8u; i++)
        s[i] = ep0buf[i];
    usb.setups++;
    wvalue = (uint16_t)(s[2] | s[3] << 8);
    wlength = (uint16_t)(s[6] | s[7] << 8);
    switch ((uint32_t)s[0] << 8 | s[1]) {
    case 0x0005:                                        /* SET_ADDRESS */
        usb.pend_addr = s[2] & 0x7Fu;
        usb.has_pend_addr = 1;
        goto ack;
    case 0x8006: {                                      /* GET_DESCRIPTOR */
        const uint8_t *d;
        uint16_t l;
        if (get_desc(wvalue, &d, &l)) {
            if (!wlength)
                goto ack;
            e0_send(d, l, wlength);
            return;
        }
        goto stall;
    }
    case 0x0009:                                        /* SET_CONFIGURATION: 0 or 1 only */
        if (s[2] > 1u)
            goto stall;
        usb.config = s[2];
        if (usb.config == 1u)
            ep1_config();
        else
            sie_wr(S_INTRRX1E, 0);
#if SMK_UAC_IN_PROBE
        if (usb.config != 1u)
            uin_stream(0);
#endif
#if FELUCCA_UAC
        if (usb.config != 1u)
            uac_stream(0);
        uac_rate_set(UAC_RATE);                         /* a new configuration starts at 44.1 */
#endif
        goto ack;
    case 0x8008:
        e0_send(&usb.config, 1, wlength);
        return;
    case 0x8000:
    case 0x8100:
    case 0x8200:
        e0_send(zero2, 2, wlength);
        return;
    case 0x010B:                                        /* SET_INTERFACE: alt 0 (alt 1 for the audio stream) */
#if FELUCCA_UAC
        if (s[4] == UAC_AS_IF && wvalue <= 1u && usb.config) {
            uac_ep4_reset();
            uac_stream(wvalue);
            goto ack;
        }
#endif
#if SMK_UAC_IN_PROBE
        if (s[4] == UIN_AS_IF && wvalue <= 1u && usb.config) {
            uin_ep_reset();
            uin_stream(wvalue);
            goto ack;
        }
#endif
        if (wvalue == 0)
            goto ack;
        goto stall;
    case 0x810A:
#if FELUCCA_UAC
        if (s[4] == UAC_AS_IF) {
            static uint8_t alt;
            alt = uac.alt;
            e0_send(&alt, 1, wlength);
            return;
        }
#endif
#if SMK_UAC_IN_PROBE
        if (s[4] == UIN_AS_IF) {
            static uint8_t alt_in;
            alt_in = uin.alt;
            e0_send(&alt_in, 1, wlength);
            return;
        }
#endif
        e0_send(zero2, 1, wlength);
        return;
    case 0x0201: {                                      /* CLEAR_FEATURE(ENDPOINT_HALT): data toggle reset */
#if FELUCCA_CDC
        uint32_t ep = s[4] & 0x0Fu, last = usb_cdc_on ? 3u : 1u;   /* (USB SERIAL OFF: EP2 / EP3 are not described) */
#else
        uint32_t ep = s[4] & 0x0Fu, last = 1u;
#endif
#if FELUCCA_UAC
        if (wvalue == 0 && (s[4] == 0x84u || (SMK_UAC_IN_PROBE && s[4] == UIN_EP)))
            goto ack;                                   /* isochronous: no halt, no toggle */
#endif
        if (wvalue != 0 || ep > last)
            goto stall;                                 /* not an endpoint we have */
        if (ep) {                                       /* (EP0 has no halt to clear) */
            sie_wr(S_INDEX, ep);
            if (s[4] & 0x80u)
                sie_wr(S_TXCSR1, 0x40);
            else
                sie_wr(S_RXCSR1, 0x80);
        }
        goto ack;
    }
#if FELUCCA_CDC
    case 0x2120:                                        /* SET_LINE_CODING: 7 bytes follow */
        if (wlength) {
            cdc.e0_rx = 1;
            sie_wr(S_INDEX, 0);
            sie_wr(S_CSR0, 0x40);                       /* ServicedRxPktRdy, no DataEnd yet */
            return;
        }
        goto ack;
    case 0xA121:                                        /* GET_LINE_CODING */
        e0_send(cdc.line, 7, wlength);
        return;
    case 0x2122:                                        /* SET_CONTROL_LINE_STATE */
        cdc.dtr = s[2] & 1u;
        goto ack;
    case 0x2123:                                        /* SEND_BREAK */
        goto ack;
#endif
#if FELUCCA_UAC
    case 0x2201:                                        /* SET_CUR, endpoint: sampling frequency */
#if SMK_UAC_IN_PROBE
        if (s[4] == UIN_EP && s[3] == 1u) {             /* the playback endpoint's: taken, 48 kHz stays */
            if (wlength) {
                uin.e0_rx = 1;
                sie_wr(S_INDEX, 0);
                sie_wr(S_CSR0, 0x40);
                return;
            }
            goto ack;
        }
#endif
        if (s[4] != 0x84u || s[3] != 1u)
            goto stall;
        if (wlength) {
            uac.e0_rx = 1;
            sie_wr(S_INDEX, 0);
            sie_wr(S_CSR0, 0x40);                       /* the 3 bytes follow */
            return;
        }
        goto ack;
    case 0xA281:                                        /* GET_CUR / MIN / MAX: the rate / the range */
    case 0xA282:
    case 0xA283: {
        static const uint8_t RATE[3] = {UAC_RATE & 0xFF, (UAC_RATE >> 8) & 0xFF, UAC_RATE >> 16};
#if FELUCCA_UAC_48K
        static const uint8_t RATE48[3] = {48000u & 0xFF, (48000u >> 8) & 0xFF, 48000u >> 16};
#endif
#if SMK_UAC_IN_PROBE
        if (s[4] == UIN_EP && s[3] == 1u) {             /* the playback endpoint: 48 kHz, CUR / MIN / MAX */
            e0_send(RATE48, 3, wlength);
            return;
        }
#endif
        if (s[4] != 0x84u || s[3] != 1u)
            goto stall;
#if FELUCCA_UAC_48K
        if (s[1] == 0x81u ? uac.r48 != 0u : s[1] == 0x83u ? usb_rate_mode != 1u : usb_rate_mode == 2u) {
                                                        /* CUR: the rate now; MAX 48 (44.1 in USB RATE 44.1);
                                                         * MIN 44.1 (48 in USB RATE 48) */
            e0_send(RATE48, 3, wlength);
            return;
        }
#endif
        e0_send(RATE, 3, wlength);
        return;
    }
#endif
    default:
        goto stall;
    }
ack:
    sie_wr(S_INDEX, 0);
    sie_wr(S_CSR0, 0x48);
    return;
stall:
    sie_wr(S_INDEX, 0);
    sie_wr(S_CSR0, 0x60);
}

/* SysEx assembly: only short commands matter here */
static void sysex_byte(uint8_t b)
{
    static const uint8_t UBOOT_KEY[6] = {0xF0, 0x22, 0x24, 0x35, 0x7D, 0xF7};
    if (b >= 0xF8u)
        return;                                        /* realtime may occur anywhere in SysEx */
    if ((b & 0x80u) && b != 0xF0u && b != 0xF7u) {
        usb.sx_on = 0;
#if FELUCCA_OTA
        sx_collect = 0;
#endif
        return;                                        /* another status aborts the unfinished frame */
    }
    if (b == 0xF0) {
        usb.sx_on = 1;
        usb.sx_len = 0;
#if FELUCCA_OTA
        sx_collect = !sx_ready;
        sx_pos = 0;
#endif
    }
    if (!usb.sx_on)
        return;
#if FELUCCA_OTA
    if (sx_collect && b != 0xF0 && b != 0xF7) {
        if (sx_pos < sizeof sx_frame)
            sx_frame[sx_pos++] = b;
        else
            sx_collect = 0;                             /* too long: not ours */
    }
#endif
    if (usb.sx_len < sizeof usb.sysex)
        usb.sysex[usb.sx_len++] = b;
    if (b == 0xF7) {
        uint32_t i, ok = usb.sx_len == 6u;
        for (i = 0; ok && i < 6u; i++)
            ok = usb.sysex[i] == UBOOT_KEY[i];
        if (ok)
            usb.uboot_req = 1;
#if FELUCCA_OTA
        else if (usb.sx_len == 6u && usb.sysex[1] == 0x22 && usb.sysex[2] == 0x24 && usb.sysex[3] == 0x35 &&
                 usb.sysex[4] == 0x7F)
            usb.ota_req = 1;
        else if (sx_collect && sx_pos) {
            sx_frame_len = sx_pos;
#if SMK_MIDI2
            sx_frame_cab = sx_cab;
#endif
            RING_PUBLISH();
            sx_ready = 1;                               /* main loop: ota_take() / ed_service() */
        }
        sx_collect = 0;
#endif
        usb.sx_on = 0;
    }
}

/* one USB-MIDI event packet: SysEx bytes to sysex_byte, channel voice messages and the clock /
 * transport realtime ones to the MIDI ring; a malformed packet (status not matching its CIN, a data
 * byte with bit 7) is ignored (after Felucca 1.0) */
static void midi_in_event(uint32_t pkt)
{
    uint32_t cin = pkt & 15u, st = (pkt >> 8) & 0xFFu;
#if SMK_MIDI2
    uint32_t cab = (pkt >> 4) & 15u;
    if (cab > 1u)
        return;                                        /* (no such cable) */
    if (cin >= 4u && cin <= 7u) {                      /* SysEx: one cable at a time; an F0 takes over (never stuck) */
        uint32_t k, nb = cin == 4u || cin == 7u ? 3u : cin == 6u ? 2u : 1u;
        if (st == 0xF0u)
            sx_cab = (uint8_t)cab;
        else if (usb.sx_on && cab != sx_cab)
            return;                                    /* the other port's, mid-frame: not ours */
        for (k = 0; k < nb; k++)
            sysex_byte((uint8_t)(pkt >> (8u * (k + 1u))));
        return;
    }
    if (cab) {                                         /* the editor's port: SysEx only */
        if (cin >= 8u)
            usb.rx_bad++;
        return;
    }
    if (st >= 0x80u && st < 0xF8u && sx_cab == 0u) {   /* (cable 0's status ends cable 0's SysEx only) */
#else
    if (cin >= 4u && cin <= 7u) {                      /* SysEx */
        uint32_t k, nb = cin == 4u || cin == 7u ? 3u : cin == 6u ? 2u : 1u;
        for (k = 0; k < nb; k++)
            sysex_byte((uint8_t)(pkt >> (8u * (k + 1u))));
        return;
    }
    if (st >= 0x80u && st < 0xF8u) {                   /* channel / system common also ends a SysEx */
#endif
        usb.sx_on = 0;
#if FELUCCA_OTA
        sx_collect = 0;
#endif
    }
    if (cin == 0xFu && (st == 0xF8u || st == 0xFAu || st == 0xFBu || st == 0xFCu)) {   /* clock, transport */
        if (mi_w - mi_r < MQ) {
            midi_in_q[mi_w % MQ] = 0xFu | st << 8;
            RING_PUBLISH();
            mi_w++;
        }
        return;
    }
    if (cin >= 8u && cin <= 0xEu && (st >> 4) == cin && !((pkt >> 16) & 0x80u) &&
        (cin == 0xCu || cin == 0xDu || !(pkt & 0x80000000u))) {
        if (mi_w - mi_r < MQ) {
            midi_in_q[mi_w % MQ] = pkt;
            RING_PUBLISH();
            mi_w++;
        } else if (cin == 8u || cin == 9u) {
            midi_in_lost = 1;
        }
        return;
    }
    if (cin >= 8u)
        usb.rx_bad++;
}

/* one EP1 OUT packet (<= 16 events) into the MIDI ring, or 0: fewer than 16 + 8 slots free, so the
 * packet stays (the host is NAKed) and is taken on a later poll: a burst from a DAW never drops a
 * note-off (0.9 dropped what did not fit: hanging notes), and 8 slots stay for the TRS input, which
 * shares the ring and cannot wait. The update loader never drains the ring: no back-pressure there.
 * (After Felucca 1.0.) */
#define EP1_ROOM (16u + 8u)
static int ep1_take(const uint8_t *b, uint32_t n)
{
    uint32_t i;
#ifndef FELUCCA_LOADER
    if (MQ - (mi_w - mi_r) < EP1_ROOM)
        return 0;
#endif
    for (i = 0; i + 3u < n; i += 4u)
        midi_in_event((uint32_t)b[i] | (uint32_t)b[i + 1] << 8 | (uint32_t)b[i + 2] << 16 | (uint32_t)b[i + 3] << 24);
    return 1;
}

static void ep1_rx(void)                                /* leaves the packet (NAK) while the ring is too full */
{
    uint32_t csr, n;
    sie_wr(S_INDEX, 1);
    csr = sie_rd(S_RXCSR1) | (sie_rd(S_RXCSR2) << 8);
    if (!(csr & 1u)) {
        usb.rx_pend = 0;
        return;
    }
    n = sie_rd(S_RXCOUNT1) | (sie_rd(S_RXCOUNT2) << 8);
    if (n > 64u)
        n = 64u;
    fm1_usb_rx_sync();
    if (!ep1_take(ep1rx, n)) {
        usb.rx_held++;
        return;                                         /* rx_pend stays: taken on a later poll */
    }
    usb.rx_pend = 0;
    usb.rx_pkts++;
    csr = (csr & ~0x164u) | 0x10u;
    sie_wr(S_RXCSR1, csr & 0xFFu);
    sie_wr(S_RXCSR2, csr >> 8);
}

#if FELUCCA_OTA
/* ---- SysEx frames for the main loop (ota.c / editor.c hooks; felucca.c and the
 * update loader supply ota_now_ms / ota_idle) ---- */
static uint32_t ota_now_ms(void);
static void ota_idle(void);

static int ota_wire_send(const uint8_t *p, uint32_t n)   /* F0..F7 -> USB-MIDI SysEx packets */
{
    uint32_t i = 0, t0 = ota_now_ms();
#if SMK_MIDI2
    uint32_t cab = (uint32_t)sx_tx_cab << 4;
    sx_busy = !cab;                                     /* (cable 1's SysEx shares packets with cable 0: ep1_tx) */
#else
    sx_busy = 1;
#endif
    while (i < n) {
        uint32_t k = n - i >= 3u ? 3u : n - i, pkt;
        uint32_t cin = k == 3u && i + 3u < n ? 4u : k == 3u ? 7u : 4u + k;   /* 4 continues; 5/6/7 end */
        pkt = cin | (uint32_t)p[i] << 8 | (k > 1u ? (uint32_t)p[i + 1] << 16 : 0u) |
              (k > 2u ? (uint32_t)p[i + 2] << 24 : 0u);
#if SMK_MIDI2
        pkt |= cab;
#endif
        while (so_w - so_r >= SXQ) {
            if (!*(volatile uint8_t *)&usb.config || ota_now_ms() - t0 > 200u) {
                sx_busy = 0;
                return -1;
            }
            ota_idle();
        }
        sx_out_q[so_w % SXQ] = pkt;
        RING_PUBLISH();
        so_w++;
        i += k;
    }
    sx_busy = 0;
    return 0;
}
static int ota_frame_get(const uint8_t **p, uint32_t *n)
{
    if (!sx_ready)
        return 0;
    RING_PUBLISH();                                     /* read the frame only after the flag */
    *p = sx_frame;
    *n = sx_frame_len;
#if SMK_MIDI2
    sx_tx_cab = sx_frame_cab;                           /* the reply: on the port the frame came from */
#endif
    return 1;
}
static void ota_frame_done(void)
{
    RING_PUBLISH();                                     /* done with the frame before the ISR may refill it */
    sx_ready = 0;
}
#endif

#if SMK_MIDI2
static uint32_t ep1_put(uint8_t *b, uint32_t n, uint32_t pkt)
{
    b[n] = (uint8_t)pkt;
    b[n + 1] = (uint8_t)(pkt >> 8);
    b[n + 2] = (uint8_t)(pkt >> 16);
    b[n + 3] = (uint8_t)(pkt >> 24);
    return n + 4u;
}
static uint32_t ep1_notes(uint8_t *b, uint32_t n)
{
    while (mo_r != mo_w && n < 64u) {
        uint32_t pkt;
        RING_PUBLISH();                                 /* the audio ISR (producer) can preempt us: */
        pkt = midi_out_q[mo_r % MQ];                    /* slot read strictly between the index checks */
        n = ep1_put(b, n, pkt);
        RING_PUBLISH();
        mo_r++;
    }
    return n;
}
/* one EP1 IN packet (64 bytes, 16 events). Cable 1's SysEx (the editor's) at the head shares the packet: cable 0's
 * notes and clock first, the SysEx in the rest (each event carries its cable, so two cables may interleave), so a long
 * editor reply never holds a note or a clock back by more than one packet (usb_poll, 2 kHz: 0.5 ms). Cable 0's SysEx
 * (the update) as before: first, never split by notes */
static uint32_t ep1_fill(uint8_t *b)
{
    uint32_t n = 0;
    if (so_r != so_w && (sx_out_q[so_r % SXQ] & 0xF0u)) {
        n = ep1_notes(b, 0);
        while (so_r != so_w && (sx_out_q[so_r % SXQ] & 0xF0u) && n < 64u) {
            n = ep1_put(b, n, sx_out_q[so_r % SXQ]);
            so_r++;
        }
        return n;
    }
    while (so_r != so_w && n < 64u) {
        n = ep1_put(b, n, sx_out_q[so_r % SXQ]);
        so_r++;
    }
    if (!sx_busy && so_r == so_w)
        n = ep1_notes(b, n);
    return n;
}
#endif

static void ep1_tx(void)
{
    uint32_t csr, n = 0;
#if FELUCCA_OTA
    if (mo_w == mo_r && so_w == so_r)
        return;
#else
    if (mo_w == mo_r)
        return;
#endif
    sie_wr(S_INDEX, 1);
    csr = sie_rd(S_TXCSR1);
    if (csr & 0x01u)
        return;                                         /* previous packet still pending */
    if (csr & 0x80u)
        sie_wr(S_TXCSR1, csr & ~0x80u);
#if SMK_MIDI2
    n = ep1_fill(ep1tx);
#else
#if FELUCCA_OTA
    while (so_r != so_w && n < 64u) {                   /* SysEx first, never split by notes */
        uint32_t pkt = sx_out_q[so_r % SXQ];
        ep1tx[n] = (uint8_t)pkt;
        ep1tx[n + 1] = (uint8_t)(pkt >> 8);
        ep1tx[n + 2] = (uint8_t)(pkt >> 16);
        ep1tx[n + 3] = (uint8_t)(pkt >> 24);
        n += 4u;
        so_r++;
    }
    while (!sx_busy && so_r == so_w && mo_r != mo_w && n < 64u) {
#else
    while (mo_r != mo_w && n < 64u) {
#endif
        uint32_t pkt;
        RING_PUBLISH();                                 /* the audio ISR (producer) can preempt us: */
        pkt = midi_out_q[mo_r % MQ];                    /* slot read strictly between the index checks */
        ep1tx[n] = (uint8_t)pkt;
        ep1tx[n + 1] = (uint8_t)(pkt >> 8);
        ep1tx[n + 2] = (uint8_t)(pkt >> 16);
        ep1tx[n + 3] = (uint8_t)(pkt >> 24);
        n += 4u;
        RING_PUBLISH();
        mo_r++;
    }
#endif
    if (!n)
        return;
    fm1_usb_ep_send(1, ep1tx, n);
    sie_wr(S_TXCSR1, sie_rd(S_TXCSR1) | 0x01u);
    usb.tx_pkts++;
}

#if FELUCCA_CDC
static void ep3_rx(void)                                /* leaves the packet (NAK) while the ring is full */
{
    uint32_t csr, n, i;
    sie_wr(S_INDEX, 3);
    csr = sie_rd(S_RXCSR1) | (sie_rd(S_RXCSR2) << 8);
    if (!(csr & 1u)) {
        cdc.rx_pend = 0;
        return;
    }
    n = sie_rd(S_RXCOUNT1) | (sie_rd(S_RXCOUNT2) << 8);
    if (n > 64u)
        n = 64u;
    if (CI_N - (ci_w - ci_r) < n)
        return;                                         /* rx_pend stays: retried next poll */
    cdc.rx_pend = 0;
    fm1_usb_rx_sync();
    for (i = 0; i < n; i++)
        cdc_in[(ci_w + i) % CI_N] = ep3rx[i];
    RING_PUBLISH();
    ci_w += n;
    cdc.rx_pkts++;
    csr = (csr & ~0x164u) | 0x10u;
    sie_wr(S_RXCSR1, csr & 0xFFu);
    sie_wr(S_RXCSR2, csr >> 8);
}

static void ep3_tx(void)                                /* <= 63 bytes per packet: never needs a ZLP */
{
    uint32_t csr, n = 0;
    if (co_w == co_r)
        return;
    sie_wr(S_INDEX, 3);
    csr = sie_rd(S_TXCSR1);
    if (csr & 0x01u)
        return;
    if (csr & 0x80u)
        sie_wr(S_TXCSR1, csr & ~0x80u);
    while (co_r != co_w && n < 63u)
        ep3tx[n++] = cdc_out[co_r++ % CO_N];
    fm1_usb_ep_send(3, ep3tx, n);
    sie_wr(S_TXCSR1, sie_rd(S_TXCSR1) | 0x01u);
    cdc.tx_pkts++;
}
#endif

#if FELUCCA_UAC
#if UAC6
/* the stems' ring: frames of 6 x 3 bytes, as the packets carry them (the stereo ring's indexes ua_w / ua_r; one of
 * the two rings runs), and the resampler's input history per channel (as rs: written twice, a window never wraps) */
#define U6_FB (U6_CH * 3u)
static uint8_t u6_ring[UA_N * U6_FB];
static struct {
    int32_t h[U6_CH][2u * RS_H];
    uint32_t w, ph;
} r6;
static uint8_t r6_taps_ok;                     /* (uac6_taps_init: the taps in RAM, made once) */
static void uac6_taps_init(void);
#endif
/* ---- the audio input: audio.c produces (render start, then each block), TIMER5 consumes ---- */
static __attribute__((noinline)) void uac_render_start(void)   /* audio ISR, before a half buffer renders */
{
    uint32_t fill;
#if SMK_UAC_PROBE
    uac.feed = 0;                                       /* (the probe: no ring, no music) */
#else
    uac.feed = uac.alt && usb.config && uac.flowing && !(uac6_on && UIN_TEST);   /* (TEST SIGNALS: the probe's
                                                         * packets, no music made for the stems) */
#endif
    if (!uac.feed) {
        uac.go = 0;                                     /* not read (yet / any more): prime when it is */
        return;
    }
    if (!uac.go || uac.ring48 != uac.r48) {             /* (re)start: silence ahead, then this render */
        uint32_t r = ua_r, i, prime = UA_PRIME;
        uac.go = 0;
#if FELUCCA_UAC_48K
        uac.ring48 = uac.r48;
        if (uac.ring48) {                               /* the resampler starts from silence */
            prime = UA_PRIME48;
            for (i = 0; i < 2u * RS_H; i++)
                rs.l[i] = rs.r[i] = 0;
            rs.w = rs.ph = 0;
        }
#endif
#if UAC6
        if (uac6_on) {                                  /* the stems: their ring, their resampler */
            if (!r6_taps_ok)
                uac6_taps_init();
            memset(&r6, 0, sizeof r6);
            for (i = 0; i < prime; i++)
                memset(u6_ring + ((r + i) & (UA_N - 1u)) * U6_FB, 0, U6_FB);
        } else
#endif
        for (i = 0; i < prime; i++)
            ua_ring[(r + i) & (UA_N - 1u)] = 0;
        RING_PUBLISH();
        ua_w = r + prime;
        uac.fill_min = prime;
        RING_PUBLISH();
        uac.go = 1;
        return;
    }
    fill = ua_w - ua_r;
    uac.fill_min = fill;
    if (fill < uac.fill_lo)
        uac.fill_lo = fill;
    if (fill > uac.fill_hi)
        uac.fill_hi = fill;
}

static inline int32_t uac_s16(int32_t v)
{
    return v > 32767 ? 32767 : v < -32768 ? -32768 : v;
}

#if FELUCCA_UAC_48K
/* 44.1 -> 48 kHz (x 160 / 147), one block: each input frame enters the history, then the 1 or 2 output
 * frames whose newest input it is: phase ph, the window of UAC_FIR_N frames ending at it, the taps of phase
 * ph (or of 159 - ph backwards: the prototype is symmetric), Q15 into 32-bit sums (the taps' absolute sum
 * stays under 2.0: no overflow) */
static __attribute__((noinline)) void uac_tap48(const int32_t *out, uint32_t n)
{
    uint32_t w = ua_w, i, j, k = 0, h = rs.w, ph = rs.ph;
    if (UA_N - (w - ua_r) < n + n / 8u + 2u) {         /* nobody reads: drop the block (<= n * 160 / 147 + 1) */
        uac.overruns++;
        return;
    }
    for (i = 0; i < n; i++) {
        uint32_t s = h & (RS_H - 1u);
        int16_t l = (int16_t)uac_s16(out[2u * i]), r = (int16_t)uac_s16(out[2u * i + 1u]);
        rs.l[s] = rs.l[s + RS_H] = l;
        rs.r[s] = rs.r[s + RS_H] = r;
        h++;
        s = (h - UAC_FIR_N) & (RS_H - 1u);              /* the window: oldest .. this frame */
        do {
            const int16_t *x = &rs.l[s];                /* R: x[2 * RS_H] */
            int32_t al = 1 << (UAC_FIR_Q - 1), ar = 1 << (UAC_FIR_Q - 1);
            if (ph < UAC_FIR_L / 2u) {
                const int16_t *c = UAC_FIR[ph];
                for (j = UAC_FIR_N; j; j--, x++) {
                    int32_t t = *c++;
                    al += t * x[0];
                    ar += t * x[2u * RS_H];
                }
            } else {
                const int16_t *c = &UAC_FIR[UAC_FIR_L - 1u - ph][UAC_FIR_N - 1u];
                for (j = UAC_FIR_N; j; j--, x++) {
                    int32_t t = *c--;
                    al += t * x[0];
                    ar += t * x[2u * RS_H];
                }
            }
            ua_ring[(w + k++) & (UA_N - 1u)] = (uint32_t)(uint16_t)uac_s16(al >> UAC_FIR_Q) |
                                               (uint32_t)(uint16_t)uac_s16(ar >> UAC_FIR_Q) << 16;
            ph += UAC_FIR_M;
        } while (ph < UAC_FIR_L);
        ph -= UAC_FIR_L;
    }
    rs.w = h;
    rs.ph = ph;
    RING_PUBLISH();
    ua_w = w + k;
}
#endif

#if UAC6
/* the stems, one block: the 6 channels of fx.c (mix units, 44.1 kHz) resampled to 48 kHz with the stereo stream's
 * filter (uac_fir.h; STEM FILTER = LIGHT: smk_uac_fir8.h, 8 taps, a third less work, -2.8 dB at 16 kHz), then x the
 * level m0 .. m1 over the block (Q12; fx.c: 4096, a fixed level) with the stereo output's full scale at -18 dBFS (x 32
 * / 4096 in 24 bit: 18 dB of headroom for the DAW's sum, no limiter; 6 dB clipped there, 12 sounded low until the
 * level stopped following MASTER), clamped at 24-bit full scale (the hard ceiling), into the ring. One 32-bit multiply
 * a tap: the taps in RAM, each phase forwards (r6_taps, r6_taps8), rounded to Q12 with each phase's sum kept at
 * exactly 4096 (unity: DC exact), the input halved and clamped at 2^18 (2^19 mix units, +24 dB: |sum| < 5270 x 2^18
 * < 2^31); the level once an output sample. The resolution: half a mix unit (half the stereo output's step). (On the
 * unit, the Q15 taps read from flash in two directions with two multiplies a tap cost ~38 us a channel a block, a
 * third of a core for the 6.) STEM RATE 44.1: no filter, each frame as it is made (the same level). The channels are
 * independent: fx.c gives some to core 1 and the rest to core 0 in the same block (stem_balance): uac6_room (core 0)
 * decides whether the block goes in at all, uac6_tap_ch fills channels c_lo .. c_hi - 1 of its frames (either core,
 * from the same state; nothing else is written), uac6_commit (core 0, once both are done) moves the state and the
 * ring on */
#include "smk_uac_fir8.h"
static int16_t r6_taps[UAC_FIR_L][UAC_FIR_N];          /* phase p's taps, oldest sample first, Q12 */
static int16_t r6_taps8[UAC_FIR_L][UAC_FIR8_N];        /* (STEM FILTER = LIGHT) */
/* a table's phases 0 .. L/2 - 1 (Q15) into all L phases forwards in RAM (Q12) */
static void uac6_taps_make(int16_t *dst, const int16_t *src, uint32_t n)
{
    uint32_t p, j, big;
    for (p = 0; p < UAC_FIR_L; p++) {
        int16_t *d = dst + p * n;
        int32_t sum = 0;
        big = 0;
        for (j = 0; j < n; j++) {
            int32_t t = p < UAC_FIR_L / 2u ? src[p * n + j] : src[(UAC_FIR_L - 1u - p) * n + n - 1u - j];
            d[j] = (int16_t)((t + 4) >> 3);
            sum += d[j];
            if ((d[j] < 0 ? -d[j] : d[j]) > (d[big] < 0 ? -d[big] : d[big]))
                big = j;
        }
        d[big] = (int16_t)(d[big] + 4096 - sum);        /* (unity: the rounding's remainder on the largest) */
    }
}
static void uac6_taps_init(void)                       /* (core 0, before the first stream: uac_render_start) */
{
    uac6_taps_make(&r6_taps[0][0], &UAC_FIR[0][0], UAC_FIR_N);
    uac6_taps_make(&r6_taps8[0][0], &UAC_FIR8[0][0], UAC_FIR8_N);
    r6_taps_ok = 1;
}
static int uac6_room(uint32_t n)
{
    if (!uac.feed)
        return 0;
    if (UA_N - (ua_w - ua_r) < n + n / 8u + 2u) {       /* nobody reads: drop the block */
        uac.overruns++;
        uac.recentre = 1;                               /* (and the reader recentres: room again from the next block, not
                                                         * a drop every block while the host runs slow) */
        return 0;
    }
    return 1;
}
/* (one filter, its tap count a constant once inlined) */
static inline __attribute__((always_inline)) void uac6_fir(const int32_t *const *ch, uint32_t n, int32_t m0, int32_t m1,
                                                           uint32_t c_lo, uint32_t c_hi, const int16_t *taps,
                                                           const uint32_t nt)
{
    uint32_t w = ua_w, i, j, c, k = 0, h = r6.w, ph = r6.ph;
    for (i = 0; i < n; i++) {
        uint32_t s = h & (RS_H - 1u);
        int32_t m = m0 + (((m1 - m0) * (int32_t)i) >> CTL_LOG2);
        for (c = c_lo; c < c_hi; c++) {
            int32_t x = ch[c][i] >> 1;
            r6.h[c][s] = r6.h[c][s + RS_H] = x > 262143 ? 262143 : x < -262144 ? -262144 : x;
        }
        h++;
        s = (h - nt) & (RS_H - 1u);                     /* the window: oldest .. this frame */
        do {
            uint8_t *f = u6_ring + ((w + k++) & (UA_N - 1u)) * U6_FB + 3u * c_lo;
            const int16_t *t = taps + ph * nt;
            for (c = c_lo; c < c_hi; c++, f += 3) {
                const int32_t *x = &r6.h[c][s];
                int32_t a = 2048, v;
                for (j = 0; j < nt; j++)
                    a += t[j] * x[j];
                {   /* (half mix units x m / 4096 x 128 x 2 / 4: 18 dB of headroom at m = 4096; STEM LEVEL's x 2 / x 4
                     * (fx.c): 64 bit, so a peak far over the ceiling clips there instead of wrapping) */
                    int64_t q = ((int64_t)(a >> 12) * m) >> 6;
                    v = q > 8388607 ? 8388607 : q < -8388608 ? -8388608 : (int32_t)q;
                }
                f[0] = (uint8_t)v, f[1] = (uint8_t)(v >> 8), f[2] = (uint8_t)(v >> 16);
            }
            ph += UAC_FIR_M;
        } while (ph < UAC_FIR_L);
        ph -= UAC_FIR_L;
    }
}
/* 16-bit stems' dither (harmoniser-spec.md §13j, off until the owner's A/B: the console's "dither 1"): TPDF, two 8-bit
 * uniforms (1 LSB of 16 bit each, in the 24-bit word) added before the packet keeps the top two bytes (uac_service);
 * a state a channel (a channel is on one core in a block: no shared state); a silent channel stays digital silence */
static uint8_t stem_dither;
static uint32_t r6_dsd[U6_CH] = {1u, 2u, 3u, 4u, 5u, 6u};
static __attribute__((noinline)) void uac6_tap_ch(const int32_t *const *ch, uint32_t n, int32_t m0, int32_t m1,
                                                  uint32_t c_lo, uint32_t c_hi)
{
    uint32_t w = ua_w, i, c;
    if (uac.ring48) {
        if (stem_light)
            uac6_fir(ch, n, m0, m1, c_lo, c_hi, &r6_taps8[0][0], UAC_FIR8_N);
        else
            uac6_fir(ch, n, m0, m1, c_lo, c_hi, &r6_taps[0][0], UAC_FIR_N);
        return;
    }
    uint32_t dith = stem_dither && U6_B16;
    uint32_t live = 0;                                  /* (the channels with sound this block: a silent one is zero
                                                         * frames without the scale, harmoniser-spec.md §13l-5) */
    for (c = c_lo; c < c_hi; c++) {
        int32_t o = 0;
        for (i = 0; i < n; i++)
            o |= ch[c][i];
        live |= (o != 0) << c;
    }
    for (i = 0; i < n; i++) {                           /* STEM RATE 44.1: a frame a sample, at the filter's level */
        int32_t m = m0 + (((m1 - m0) * (int32_t)i) >> CTL_LOG2);
        uint8_t *f = u6_ring + ((w + i) & (UA_N - 1u)) * U6_FB + 3u * c_lo;
        for (c = c_lo; c < c_hi; c++, f += 3) {
            int32_t x = ch[c][i] >> 1, v;
            if (!((live >> c) & 1u)) {
                f[0] = f[1] = f[2] = 0;
                continue;
            }
            x = x > 262143 ? 262143 : x < -262144 ? -262144 : x;
            v = (x * m) >> 6;
            if (dith) {                                 /* (§13j: TPDF, centred for the truncation) */
                uint32_t a = r6_dsd[c] * 1664525u + 1013904223u, b = a * 1664525u + 1013904223u;
                r6_dsd[c] = b;
                v += (int32_t)(a >> 24) + (int32_t)(b >> 24) - 255 + 128;
            }
            v = v > 8388607 ? 8388607 : v < -8388608 ? -8388608 : v;
            f[0] = (uint8_t)v, f[1] = (uint8_t)(v >> 8), f[2] = (uint8_t)(v >> 16);
        }
    }
}
static void uac6_commit(uint32_t n)                    /* the block's frames written: the state and the ring move on */
{
    uint32_t i, k = 0, ph = r6.ph;
    if (!uac.ring48) {                                  /* (44.1: a frame a sample) */
        r6.w += n;
        RING_PUBLISH();
        ua_w += n;
        return;
    }
    for (i = 0; i < n; i++) {
        do {
            k++;
            ph += UAC_FIR_M;
        } while (ph < UAC_FIR_L);
        ph -= UAC_FIR_L;
    }
    r6.w += n;
    r6.ph = ph;
    RING_PUBLISH();
    ua_w += k;
}
/* the whole block on one core (the host tests) */
static void uac6_tap(const int32_t *const *ch, uint32_t n, int32_t m0, int32_t m1)
{
    if (!uac6_room(n))
        return;
    uac6_tap_ch(ch, n, m0, m1, 0, U6_CH);
    uac6_commit(n);
}
#endif

static __attribute__((noinline)) void uac_tap(const int32_t *out, uint32_t n)   /* audio ISR: one block (Q15) */
{
    uint32_t w = ua_w, i;
    if (!uac.feed)
        return;
#if UAC6
    if (uac6_on)                                        /* (the stems: uac6_tap) */
        return;
#endif
#if FELUCCA_UAC_48K
    if (uac.ring48) {
        uac_tap48(out, n);
        return;
    }
#endif
    if (UA_N - (w - ua_r) < n) {                        /* nobody reads: drop the block */
        uac.overruns++;
        return;
    }
#if FELUCCA_UAC_TONE
    {   /* bench: triangles of period 100 frames instead of the music (L, R in antiphase): every
         * recorded frame must follow the one before, so a lost or repeated frame shows exactly */
        static uint32_t ph;
        for (i = 0; i < n; i++, ph = ph == 99u ? 0u : ph + 1u) {
            uint32_t q = ph < 50u ? ph : 100u - ph, q2 = ph < 50u ? 50u - ph : ph - 50u;
            ua_ring[(w + i) & (UA_N - 1u)] = (uint32_t)(uint16_t)(int16_t)((int32_t)q * 1000 - 25000) |
                                             (uint32_t)(uint16_t)(int16_t)((int32_t)q2 * 1000 - 25000) << 16;
        }
        (void)out;
    }
#else
    for (i = 0; i < n; i++)
        ua_ring[(w + i) & (UA_N - 1u)] = (uint32_t)(uint16_t)uac_s16(out[2u * i]) |
                                         (uint32_t)(uint16_t)uac_s16(out[2u * i + 1u]) << 16;
#endif
    RING_PUBLISH();
    ua_w = w + n;
}

/* the next packet into d: 44 / 45 frames (+-1 to hold the ring's fill), from the ring or, until it is
 * primed, silence. An empty ring repeats the last frame. Returns the frame count. */
static uint32_t uac_packet(uint32_t *d)
{
    uint32_t n = 44u, r, fill, k, i, lo = UA_LO, hi = UA_HI;
#if FELUCCA_UAC_48K
    if (uac.r48) {                                      /* 48 frames a ms, no pattern */
        n = 48u;
        lo = UA_LO48;
        hi = UA_HI48;
    } else
#endif
    {
        uac.acc += UAC_RATE % 1000u;
        if (uac.acc >= 1000u) {
            uac.acc -= 1000u;
            n++;
        }
    }
    if (!uac.go || uac.ring48 != uac.r48) {             /* not primed (at this rate) yet */
        for (i = 0; i < n; i++)
            d[i] = 0;
        return n;
    }
    if (uac.fill_min > hi) {
        n++;
        uac.adj_up++;
    } else if (uac.fill_min < lo) {
        n--;
        uac.adj_down++;
    }
    r = ua_r;
    fill = ua_w - r;
    RING_PUBLISH();                                     /* the slots after the index */
    k = fill < n ? fill : n;
    for (i = 0; i < k; i++)
        d[i] = ua_ring[(r + i) & (UA_N - 1u)];
    if (k < n) {
        uint32_t last = k ? d[k - 1u] : uac.last;
        uac.underruns++;
        for (; i < n; i++)
            d[i] = last;
    }
    uac.last = d[n - 1u];
    RING_PUBLISH();
    ua_r = r + k;
    uac.pkts++;
    uac.frames += n;
    return n;
}

#if UAC6
static uint8_t ep4tx6[U6_MAXP] __attribute__((aligned(4)));
static uint8_t u6_last[U6_FB];
/* the stems' next packet, as uac_packet: 48 frames (44.1: 44 / 45), +-1 to hold the ring's fill, from the ring or,
 * until it is primed, silence; an empty ring repeats the last frame. Returns the frame count */
static uint32_t uac6_ring_packet(uint8_t *d)
{
    uint32_t n = 48u, r, fill, k, i, lo = UA_LO48, hi = UA_HI48;
    if (!uac.r48) {
        n = 44u, lo = UA_LO, hi = UA_HI;
        uac.acc += UAC_RATE % 1000u;
        if (uac.acc >= 1000u) {
            uac.acc -= 1000u;
            n++;
        }
    }
    if (!uac.go || uac.ring48 != uac.r48) {             /* not primed (at this rate) yet */
        memset(d, 0, n * U6_FB);
        return n;
    }
    if (uac.fill_min > hi) {
        n++;
        uac.adj_up++;
    } else if (uac.fill_min < lo) {
        n--;
        uac.adj_down++;
    }
    r = ua_r;
    fill = ua_w - r;
    if (uac.skip_pend) {                                /* (2026-11-21) the host took one packet over several frames: the
                                                         * others' audio is a gap on its side already. Dropped here too, so
                                                         * the ring keeps its fill: kept, it grew by a packet a skip and the
                                                         * +-1 a packet could not take it back before the next skips; the
                                                         * ring ran full (a block dropped, a recentre) and then empty (an
                                                         * underrun): more clicks the longer it ran (the owner) */
        uint32_t lost = uac.skip_pend * n, room = fill > hi ? fill - hi : 0u;
        uac.skip_pend = 0;
        lost = lost < room ? lost : room;                /* (never under the band: what fills it stays) */
        r += lost, fill -= lost;
        uac.skip_drops += lost;
    }
    if (uac.recentre) {                                 /* the ring ran full: skip the oldest, back to the band's middle */
        uint32_t t = (lo + hi) / 2u;
        if (fill > t)
            r = ua_w - t, fill = t;
        uac.recentre = 0;
        uac.recentres++;
    }
    RING_PUBLISH();                                     /* the slots after the index */
    k = fill < n ? fill : n;
    for (i = 0; i < k; i++)
        memcpy(d + i * U6_FB, u6_ring + ((r + i) & (UA_N - 1u)) * U6_FB, U6_FB);
    if (k < n) {
        uac.underruns++;
        for (; i < n; i++)
            memcpy(d + i * U6_FB, k ? d + (k - 1u) * U6_FB : u6_last, U6_FB);
    }
    memcpy(u6_last, d + (n - 1u) * U6_FB, U6_FB);
    RING_PUBLISH();
    ua_r = r + k;
    uac.pkts++;
    uac.frames += n;
    return n;
}
#endif

#if SMK_UAC_PROBE || SMK_UAC_IN_PROBE
/* the probe's next packet: 48 frames, one of 49 and one of 47 every 50 packets (the largest packet, 882 bytes,
 * once a second at least twice; 48 a ms on average). Frame f, 24 bit, little endian, each channel its own:
 *   ch 0..4  triangles of 200, 160, 120, 100, 80 frames (240..600 Hz), +-2^20 (-18 dBFS), the low byte c + 1;
 *   ch 5     the frame counter, ((f & 0xFFFFF) << 3) - 2^22 (a ramp of ~22 s at half scale).
 * A lost, repeated or swapped frame or channel, or 16-bit samples, show in the recording (smk37-devtools
 * uac6_check.py) */
static uint32_t u6_f, u6_k;
#if SMK_UAC_IN_PROBE
/* the loopback's next frame received (TIMER5, as uin_rx): UIN_LB_T behind the writer; empty: the last again;
 * too far behind (the host paused, a jump): back to UIN_LB_T. Silence until the host plays */
static uint32_t uin_lb_frame(void)
{
    uint32_t w = uin_w, fill;
    if (!uin.alt)
        return 0;
    if (!uin.lb_go) {
        if (w - uin.lb_r < UIN_LB_T)                    /* (the first frames: wait for UIN_LB_T of them) */
            return 0;
        uin.lb_r = w - UIN_LB_T;
        uin.lb_go = 1;
    }
    fill = w - uin.lb_r;
    if (fill > UIN_N - UIN_MAXF) {
        uin.lb_r = w - UIN_LB_T;
        uin.lb_resync++;
    } else if (!fill) {
        uin.lb_under++;
        return uin.lb_last;
    }
    RING_PUBLISH();
    uin.lb_last = uin_ring[uin.lb_r++ & (UIN_N - 1u)];
    return uin.lb_last;
}
#endif
static uint32_t uac6_probe_packet(uint8_t *d)
{
    static const uint32_t P[5] = {200, 160, 120, 100, 80};
    uint32_t n = 48u, i, c;
    if (++u6_k == 50u)
        u6_k = 0;
    if (u6_k == 0u)
        n++;
    else if (u6_k == 25u)
        n--;
    for (i = 0; i < n; i++, u6_f++) {
#if SMK_UAC_IN_PROBE
        uint32_t in = uin_lb_frame();                   /* channel 3 L, 4 R: 16 bit as the top of 24 */
#endif
        for (c = 0; c < U6_CH; c++, d += 3) {
            int32_t v;
#if SMK_UAC_IN_PROBE
            if (c == 3u || c == 4u)
                v = (int32_t)(int16_t)(c == 3u ? in & 0xFFFFu : in >> 16) * 256;
            else
#endif
            if (c < 5u) {
                uint32_t ph = u6_f % P[c], t = ph < P[c] / 2u ? ph : P[c] - ph;   /* 0 .. P / 2 */
                v = (int32_t)((t << 22) / P[c]) - (1 << 20);
                v = (v & ~0xFF) | (int32_t)(c + 1u);
            } else {
                v = (int32_t)((u6_f & 0xFFFFFu) << 3) - (1 << 22);
            }
            d[0] = (uint8_t)v, d[1] = (uint8_t)(v >> 8), d[2] = (uint8_t)(v >> 16);
        }
    }
    uac.pkts++;
    uac.frames += n;
    return n;
}
#endif

#if SMK_UAC_IN_PROBE
/* TIMER5: a packet received on UIN_EP OUT (one a ms; polled at 2 kHz, so each is taken before the next; nested in the
 * render too, main.c): its frames into the ring, then the FIFO released (as ep3_rx). OverRun: a packet came while one
 * waited (lost) */
static void T5HOT uin_rx(void)
{
    uint32_t csr, n, i, w;
    uint32_t now, gap;
    if (!usb.up || !usb.config || !uin.alt) {
        uin.t_last = 0;
        return;
    }
    now = fm1_ticks();
    gap = uin.t_last ? now - uin.t_last : 0u;
    uin.t_last = now | 1u;
    if (gap > uin.gap_max)
        uin.gap_max = gap;
    if (gap > 1000u * FM1_TICKS_PER_US)
        uin.gaps_over++;
    sie_wr(S_INDEX, UIN_EP);
    csr = sie_rd(S_RXCSR1) | (sie_rd(S_RXCSR2) << 8);
    if (csr & 0x04u) {
        uin.ovr++;
        if (gap && gap < 750u * FM1_TICKS_PER_US)
            uin.ovr_short++;
        else
            uin.ovr_long++;
    }
    if (!(csr & 1u)) {
        if (csr & 0x04u)
            sie_wr(S_RXCSR1, csr & ~0x04u & 0xFFu);
        return;
    }
    if (csr & 0x08u)
        uin.derr++;                                     /* DataError: a CRC failed */
    n = sie_rd(S_RXCOUNT1) | (sie_rd(S_RXCOUNT2) << 8);
    if (n < 47u * 4u)
        uin.small++;
    if (n > UIN_MAXP || (n & 3u)) {
        uin.bad++;
        n = n > UIN_MAXP ? UIN_MAXP : n & ~3u;
    }
    fm1_usb_rx_sync();
    w = uin_w;
    for (i = 0; i < n / 4u; i++) {
        const uint8_t *b = uin_rxb + 4u * i;
        uint32_t f = (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
        int32_t l = (int16_t)(f & 0xFFFFu), r = (int16_t)(f >> 16);
        uint32_t al = (uint32_t)(l < 0 ? -l : l), ar = (uint32_t)(r < 0 ? -r : r);
        if (al > uin.peak_l)
            uin.peak_l = (uint16_t)(al > 0xFFFFu ? 0xFFFFu : al);
        if (ar > uin.peak_r)
            uin.peak_r = (uint16_t)(ar > 0xFFFFu ? 0xFFFFu : ar);
        uin_ring[(w + i) & (UIN_N - 1u)] = f;
    }
    RING_PUBLISH();
    uin_w = w + n / 4u;
    uin.pkts++;
    uin.frames += n / 4u;
    csr = (csr & ~0x164u) | 0x10u;
    sie_wr(S_RXCSR1, csr & 0xFFu);
    sie_wr(S_RXCSR2, csr >> 8);
}

/* the frames received, resampled from 48 kHz to the engines' rate (linear interpolation, a Q16 step): onto out at -6 dB
 * (stereo, Q15, the monitor) and / or into mono (Q15, the vocoder's voice; silence while there is none). A proportional
 * servo holds the ring's fill near UIN_MON_T: the step moves by 2 / 65536 a frame of error, at most +-1 % (on the unit
 * the codec's clock is ~0.3 % fast) */
#define UIN_STEP0 ((uint32_t)(((uint64_t)48000u << 16) / FS))
#ifndef UIN_DST                                         /* (a host test without the vocoder: one destination, unused) */
enum { UD_N = 1 };
static int16_t uin_dst[UD_N][32];
static const uint8_t voc_inl = 0, voc_inr = 0;
#define VOC_ROUTE(r) ((void)(r), 0u)
#define VOC_UDST(r) (r)
static const uint8_t voc_trim[2] = {18u, 18u};
static const uint16_t VOC_TRIM_Q12[19] = {[18] = 4096u};
#define VOC_TRIM_N 19u
static uint16_t uin_pk[2];
#endif
static uint8_t uin_rt_l, uin_rt_r;                      /* this block's destinations (smk_vocoder.h UD_*: UD_N none) */
#if SMK_MESH_BUILD
static uint16_t uin_apk;                                /* the input's peak since the arp last took it (mesh_arp.h GATE VOICE) */
/* a route change fades (ROADMAP item 22; the owner, 2026-12-06: clicks routing IN 1): the channel out of its old
 * destination (~1.5 ms), then into the new one (~1.5 ms); uin_block switches it once it is silent. Per channel: the
 * route it plays, its gain (Q15) and the gain it moves to; uin_ran: uin_take ran the samples (else: no input, at once) */
static uint8_t uin_cur[2] = {0xFFu, 0xFFu}, uin_ran;
static int32_t uin_rg[2] = {32768, 32768}, uin_rgt[2] = {32768, 32768};
#define UIN_RG_STEP 512                                 /* (64 samples each way: 1.45 ms at 44.1 kHz) */
#endif
static int32_t uin_tg_l = 4096, uin_tg_r = 4096;        /* this block's TRIM L / R (Q12; 4096: 0 dB, exact) */
static void uin_take(int32_t *out, int16_t *mono, uint32_t n)
{
    uint32_t i = 0, w = uin_w, fill, d, rl = uin_rt_l, rr = uin_rt_r, pl = uin_pk[0], pr = uin_pk[1];
    int32_t e, tl = uin_tg_l, tr = uin_tg_r;
    if (mono)                                           /* (the destinations no channel goes to: silent) */
        for (d = 0; d < UD_N; d++)
            if (d != rl && d != rr)
                memset(uin_dst[d], 0, n * sizeof uin_dst[d][0]);
    if (!uin.alt || !UIN_ON) {                          /* (AUDIO IN = OFF: received, not played) */
        uin.mon_go = 0;
        goto quiet;
    }
    fill = w - uin.mon_r;
    if (!uin.mon_go) {
        if (fill < UIN_MON_T)
            goto quiet;
        uin.mon_r = w - UIN_MON_T;
        uin.mon_frac = 0;
        uin.mon_go = 1;
        fill = UIN_MON_T;
    }
    if (fill > UIN_N - 2u * UIN_MAXF) {                 /* far behind: back to the target */
        uin.mon_r = w - UIN_MON_T;
        uin.mon_resync++;
        fill = UIN_MON_T;
    }
    if (fill < uin.mon_lo)
        uin.mon_lo = fill;
    if (fill > uin.mon_hi)
        uin.mon_hi = fill;
    e = (int32_t)fill - (int32_t)UIN_MON_T;
    e = e > 330 ? 330 : e < -330 ? -330 : e;
    uin.mon_step = (uint32_t)((int32_t)UIN_STEP0 + 2 * e);
    RING_PUBLISH();
    for (i = 0; i < n; i++) {
        uint32_t a, b;
        int32_t fr = (int32_t)(uin.mon_frac >> 1);      /* Q15 */
        if (w - uin.mon_r < 2u) {                       /* run dry: stop until the target is back, fading out */
            uin.mon_under++;
            uin.mon_go = 0;
            if (mono)
                for (; i < n; i++) {
                    int32_t g = uin.mon_g = uin.mon_g > 1024 ? uin.mon_g - 1024 : 0;   /* (~0.7 ms) */
                    int32_t vl = (uin.mon_ll * g) >> 15, vr = (uin.mon_lr * g) >> 15;
                    for (d = 0; d < UD_N; d++)
                        uin_dst[d][i] = 0;
                    if (rl == rr) {
                        if (rl < UD_N)
                            uin_dst[rl][i] = (int16_t)((vl + vr) >> 1);
                    } else {
                        if (rl < UD_N)
                            uin_dst[rl][i] = (int16_t)vl;
                        if (rr < UD_N)
                            uin_dst[rr][i] = (int16_t)vr;
                    }
                }
            uin.mon_g = 0;                              /* (the next start fades in) */
            if (mono)
                uin_pk[0] = (uint16_t)(pl > 32768u ? 32768u : pl), uin_pk[1] = (uint16_t)(pr > 32768u ? 32768u : pr);
            return;
        }
        a = uin_ring[uin.mon_r & (UIN_N - 1u)];
        b = uin_ring[(uin.mon_r + 1u) & (UIN_N - 1u)];
        {
            int32_t al = (int16_t)(a & 0xFFFFu), bl = (int16_t)(b & 0xFFFFu);
            int32_t ar = (int16_t)(a >> 16), br = (int16_t)(b >> 16);
            int32_t vl = al + (((bl - al) * fr) >> 15), vr = ar + (((br - ar) * fr) >> 15);
            if (out)
                out[2u * i] += vl >> 1, out[2u * i + 1u] += vr >> 1;
            if (mono) {                                 /* (smk_vocoder.h uin_dst: each channel to its destination;
                                                         * both to one: averaged, as before; the others cleared below) */
                uint32_t ml, mr;
                vl = (vl * tl) >> 12, vr = (vr * tr) >> 12;   /* (TRIM L / R; 0 dB: as it came) */
                vl = vl > 32767 ? 32767 : vl < -32768 ? -32768 : vl;
                vr = vr > 32767 ? 32767 : vr < -32768 ? -32768 : vr;
                if (uin.mon_g < 32768) {                /* (back after a dropout, or the start: fading in, ~1.5 ms;
                                                         * at 32768 nothing: as it came, exactly) */
                    uin.mon_g = uin.mon_g + 512 > 32768 ? 32768 : uin.mon_g + 512;
                    vl = (vl * uin.mon_g) >> 15, vr = (vr * uin.mon_g) >> 15;
                }
                uin.mon_ll = vl, uin.mon_lr = vr;
#if SMK_MESH_BUILD
                if (i < CTL)
                    uin_drn[0][i] = (int16_t)vl, uin_drn[1][i] = (int16_t)vr;   /* (item 11: DRY, after TRIM) */
#endif
                ml = (uint32_t)(vl < 0 ? -vl : vl), mr = (uint32_t)(vr < 0 ? -vr : vr);
                pl = ml > pl ? ml : pl, pr = mr > pr ? mr : pr;   /* (the meters) */
#if SMK_MESH_BUILD
                uin_apk = (uint16_t)(ml > uin_apk ? (ml > 32768u ? 32768u : ml) : uin_apk);
                uin_apk = (uint16_t)(mr > uin_apk ? (mr > 32768u ? 32768u : mr) : uin_apk);
                uin_ran = 1u;
                if ((uin_rg[0] & uin_rg[1] & uin_rgt[0] & uin_rgt[1]) != 32768) {   /* (a route changing: its fade,
                                                         * after the meters; at rest nothing, exactly as it came) */
                    uint32_t c;
                    for (c = 0; c < 2u; c++)
                        uin_rg[c] = uin_rg[c] < uin_rgt[c] ? (uin_rg[c] + UIN_RG_STEP > uin_rgt[c] ? uin_rgt[c] : uin_rg[c] + UIN_RG_STEP)
                                                           : (uin_rg[c] - UIN_RG_STEP < uin_rgt[c] ? uin_rgt[c] : uin_rg[c] - UIN_RG_STEP);
                    vl = (vl * uin_rg[0]) >> 15, vr = (vr * uin_rg[1]) >> 15;
                }
#endif
                if (rl == rr) {
                    if (rl < UD_N)
                        uin_dst[rl][i] = (int16_t)((vl + vr) >> 1);
                } else {
                    if (rl < UD_N)
                        uin_dst[rl][i] = (int16_t)vl;
                    if (rr < UD_N)
                        uin_dst[rr][i] = (int16_t)vr;
                }
            }
        }
        uin.mon_frac += uin.mon_step;
        uin.mon_r += uin.mon_frac >> 16;
        uin.mon_frac &= 0xFFFFu;
    }
    if (mono)
        uin_pk[0] = (uint16_t)(pl > 32768u ? 32768u : pl), uin_pk[1] = (uint16_t)(pr > 32768u ? 32768u : pr);
    return;
quiet:
    if (mono)
        for (; i < n; i++)
            for (d = 0; d < UD_N; d++)
                uin_dst[d][i] = 0;
}
static void uin_mix(int32_t *out, uint32_t n)           /* audio.c: the monitor (the loopback probe; the vocoder build
                                                         * plays the input on the audio track instead) */
{
#if SMK_UAC_PROBE
    uin_take(out, 0, n);
#else
    (void)out, (void)n;
#endif
}
#if SMK_MESH_BUILD
static void mesh_vox(uint32_t n);
#endif
static void uin_block(uint32_t n)                       /* fx.c mix_block: the input for this block, each channel to its
                                                         * destination (smk_vocoder.h IN L / IN R) */
{
#if SMK_MESH_BUILD
    {                                                   /* (item 22: a new route waits for the old one's fade out; both
                                                         * channels, as two inputs sharing a destination are averaged: one
                                                         * leaving would step the other 6 dB) */
        uint8_t want[2] = {(uint8_t)VOC_UDST(VOC_ROUTE(voc_inl)), (uint8_t)VOC_UDST(VOC_ROUTE(voc_inr))};
        uint32_t ch = want[0] != uin_cur[0] || want[1] != uin_cur[1];
        if (uin_cur[0] == 0xFFu || (ch && !uin_rg[0] && !uin_rg[1]))
            uin_cur[0] = want[0], uin_cur[1] = want[1], ch = 0;   /* (the first block, or silent: switch) */
        uin_rgt[0] = uin_rgt[1] = ch ? 0 : 32768;
        uin_rt_l = uin_cur[0], uin_rt_r = uin_cur[1];
    }
    uin_ran = 0u;
#else
    uin_rt_l = (uint8_t)VOC_UDST(VOC_ROUTE(voc_inl)), uin_rt_r = (uint8_t)VOC_UDST(VOC_ROUTE(voc_inr));
#endif
    uin_tg_l = VOC_TRIM_Q12[voc_trim[0] % VOC_TRIM_N], uin_tg_r = VOC_TRIM_Q12[voc_trim[1] % VOC_TRIM_N];
#if SMK_MESH_BUILD
    memset(uin_drn, 0, sizeof uin_drn);                 /* (item 11: DRY, silent where no input came) */
    uin_drok = 1u;
#endif
    uin_take(0, uin_dst[0], n);
#if SMK_MESH_BUILD
    if (!uin_ran)                                       /* (no input played: nothing to fade, the gains at their aims) */
        uin_rg[0] = uin_rgt[0], uin_rg[1] = uin_rgt[1];
    if (msl_where & (1u << MSW_INPUT))
        msl_input(n);                                   /* (a filter slot on INPUT: each routed input, before the units) */
    if (uin_rt_l == UD_VOX || uin_rt_r == UD_VOX)
        mesh_vox(n);                                    /* (VOICE > BOTH: to the unit heading the chain, ms_voice.c) */
#endif
}
#endif

/* TIMER5, 2 kHz, also nested in the render: the host takes one packet per 1 ms frame; queue the
 * next one as soon as the last has gone (TxPktRdy clear). Not paced on SOF-pending (see usb_poll).
 * The ring is fed only while the host reads: it often selects alt 1 long before its first IN token,
 * and a recorder may stop reading without going back to alt 0 (a packet waiting > 20 ms). */
static void T5HOT uac_service(void)
{
    uint32_t csr, n;
    if (!usb.up || !usb.config || !uac.alt)
        return;
    sie_wr(S_INDEX, 4);
    csr = sie_rd(S_TXCSR1);
    if (csr & 0x01u) {                                  /* still queued */
        if (uac.wait < 255u && ++uac.wait == 40u && uac.flowing) {
            uac.flowing = 0;
            uac.stalls++;
        }
        return;
    }
    if (uac.queued) {
        if (csr & 0x04u)
            uac.missed++;                               /* UnderRun: an IN token found nothing queued */
        uac.flowing = 1;
    }
#if UAC6
    if (uac6_on) {                                      /* (§13k: the frames a queued packet sat through) */
        uint16_t f = (uint16_t)(sie_rd(S_FRAME1) | (sie_rd(S_FRAME2) & 7u) << 8), d = (uint16_t)((f - uac.fr_arm) & 2047u);
        if (uac.queued && d >= 2u && d < 64u)
            uac.skips += d - 1u, uac.skip_pend += d - 1u;
        uac.fr_arm = f;
    }
#endif
    uac.queued = 1;
    uac.wait = 0;
#if UAC6
    if (uac6_on) {
#if SMK_UAC_PROBE
        n = uac6_probe_packet(ep4tx6);
#elif SMK_UAC_IN_PROBE
        n = UIN_TEST ? uac6_probe_packet(ep4tx6) : uac6_ring_packet(ep4tx6);   /* (AUDIO IN = TEST) */
#else
        n = uac6_ring_packet(ep4tx6);
#endif
        if (U6_B16) {                                   /* 16 bit: each sample's top two bytes, packed in place */
            uint32_t i;
            for (i = 0; i < n * U6_CH; i++)
                ep4tx6[2u * i] = ep4tx6[3u * i + 1u], ep4tx6[2u * i + 1u] = ep4tx6[3u * i + 2u];
        }
        fm1_usb_ep4_send(ep4tx6, n * U6_CH * (U6_B16 ? 2u : 3u));
        sie_wr(S_TXCSR1, 0x01);                         /* TxPktRdy (and UnderRun cleared) */
        return;
    }
#endif
    n = uac_packet(ep4tx);
    fm1_usb_ep4_send(ep4tx, n * 4u);
    sie_wr(S_TXCSR1, 0x01);                             /* TxPktRdy (and UnderRun cleared) */
}
#endif

static void usb_poll(void)                              /* TIMER5 ISR, 2 kHz */
{
    uint32_t iu, it, ir;
    if (!usb.up)
        return;
    if (fm1_usb_sof_take()) {                           /* SOF pending: not a reliable "host is there", */
                                                        /* it keeps firing with the cable out */
        usb.sof_seen++;
        usb.no_sof = 0;
    } else if (++usb.no_sof > usb.max_gap) {
        usb.max_gap = usb.no_sof;
    }
    if (usb.config) {                                   /* the frame number only advances with a real host */
        static uint32_t tick;
        if (++tick >= 20u) {                            /* every 20 polls = 10 ms */
            uint16_t f;
            tick = 0;
            f = (uint16_t)(sie_rd(S_FRAME1) | (sie_rd(S_FRAME2) & 7u) << 8);
            if (f != usb.frame) {
                usb.frame = f;
                usb.frame_same = 0;
                usb.suspended = 0;
            } else if (++usb.frame_same >= 10u && !usb.suspended) {   /* 100 ms frozen: unplugged / host asleep */
                usb.suspended = 1;
                usb.frame_stalls++;
            }
        }
    }
    iu = sie_rd(S_INTRUSB);
#ifdef FELUCCA_LOADER
    it = sie_rd(S_INTRTX1) | sie_rd(S_INTRTX2) << 8;    /* the update loader reads both */
    ir = sie_rd(S_INTRRX1) | sie_rd(S_INTRRX2) << 8;
#else
    it = sie_rd(S_INTRTX1);                             /* EP0..7 only: skipping INTR*2 saves */
    ir = sie_rd(S_INTRRX1);                             /* 2 SIE round trips per poll */
#endif
    if (iu & 0x01u) {                                   /* suspend: the bus went idle */
        usb.suspends++;
        usb.suspended = 1;
    }
    if (iu & 0x02u)                                     /* resume */
        usb.suspended = 0;
    if (iu & 0x04u) {                                   /* bus reset */
        usb.resets++;
        sie_wr(S_FADDR, 0);
        usb.config = 0;
        usb.suspended = 0;
        mo_r = mo_w;                                    /* nothing stale for the next host */
        usb.sx_on = 0;
#if FELUCCA_OTA
        so_r = so_w;
        sx_collect = 0;
#endif
        usb.e0_tx = 0;
        usb.has_pend_addr = 0;
        usb.rx_pend = 0;
#if FELUCCA_CDC
        cdc.dtr = 0;
        cdc.e0_rx = 0;
        cdc.rx_pend = 0;
#endif
#if FELUCCA_UAC
        uac.e0_rx = 0;
        uac_stream(0);
        uac_rate_set(UAC_RATE);
#endif
#if SMK_UAC_IN_PROBE
        uin.e0_rx = 0;
        uin_stream(0);
#endif
        fm1_usb_ep0_buf(ep0buf);
        sie_wr(S_INTRUSBE, 0x07);
        sie_wr(S_INTRTX1E, 0x01);
        sie_wr(S_INTRRX1E, 0);
    }
    if (it & 0x01u)
        ep0_service();
    if (ir & 0x02u)
        usb.rx_pend = 1;                                /* (the flag reads once: remember the packet) */
    if (usb.rx_pend)
        ep1_rx();
    if (usb.config)
        ep1_tx();
#if FELUCCA_CDC
    if (usb.config) {
        if (ir & 0x08u)
            cdc.rx_pend = 1;
        if (cdc.rx_pend)                                /* not every poll: 3 SIE round trips each */
            ep3_rx();
        if (cdc.dtr)
            ep3_tx();
    }
#endif
#if SMK_UAC_IN_PROBE
    T5_FAR(uin_rx)();                                   /* (before the stems' packet: its loopback reads the ring) */
#endif
#if FELUCCA_UAC
    T5_FAR(uac_service)();
#endif
}

static void usb_start(void)                             /* boot, or main-loop retry while usb.up == 0 */
{
    usb.timeouts = 0;
    fm1_usb_reset();                                    /* reset whatever the ROM left */
    fm1_delay_ms(25);
    fm1_usb_attach(ep0buf);
    sie_wr(S_POWER, 0x60);
    sie_wr(S_INTRUSBE, 0x07);                           /* suspend, resume, reset (polled) */
    sie_wr(S_INTRTX1E, 0x01);
    sie_wr(S_INTRTX2E, 0);
    sie_wr(S_INTRRX1E, 0);
    sie_wr(S_INTRRX2E, 0);
    fm1_usb_ep_enable(0x1Fu);
    usb.up = usb.timeouts < 3u;                         /* a dead SIE leaves USB off */
}

/* Powered on without a cable, the SIE does not answer and usb_start leaves
 * USB off: retry once a second from the main loop so a cable plugged in
 * later still enumerates. */
static void usb_retry(uint32_t now_ms)
{
    static uint32_t t;
    if (usb.up || usb.detached || now_ms - t < 1000u)
        return;
#if UAC6
    if (usb_replugging)
        return;                                         /* (main.c plugs it back) */
#endif
    t = now_ms;
    usb.retries++;
    usb_start();
}

static void usb_detach(void)
{
    usb.detached = 1;
    usb.up = 0;
    fm1_usb_off();
}
#if UAC6
/* SMK-37: a re-plug (main.c, the main loop): off the bus, as a cable pulled (the host forgets the device; the sound,
 * the sequencer and MIDI on DIN run on), then usb_plug as at power-on, with this plug's layout and rate */
static void usb_unplug(void)
{
    fm1_irq_off();
    usb_replugging = 1;
    usb.up = 0;                                         /* (usb_poll and uac_service stop at their first test) */
    usb.config = 0;
    uac_stream(0);
#if SMK_UAC_IN_PROBE
    uin_stream(0);
#endif
    fm1_irq_on();
    fm1_usb_off();
}
static void usb_plug(void)
{
    usb_start();
    usb_replugging = 0;
}
#endif
