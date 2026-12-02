/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Serial console on the CDC-ACM function (FELUCCA_CDC=1): read-only
 * diagnostics. Runs in the main loop (cdc_task); usb_poll moves the bytes.
 * The baud rate is ignored. Nothing here writes memory or flash; `uboot`
 * does what the SysEx soft key does. */
#define CON_LINE 64u

static struct {
    char line[CON_LINE];
    uint32_t len;
    uint8_t dtr_seen, stalled;   /* stalled: the host stopped reading, drop the rest of this reply */
} con;
static uint32_t lowram_state(void);                  /* main.c: the SRAM below the RAM region, proved at boot */
static uint32_t stack_free_main(void), stack_free_sup(void), stack_sp(void);   /* main.c: core 0's stacks, painted at boot */

static void con_putc(char c)
{
    uint32_t t0 = fm1_ms;
    while (co_w - co_r >= CO_N) {                      /* full: wait for usb_poll, briefly */
        if (!cdc.dtr || con.stalled || fm1_ms - t0 > 20u) {
            con.stalled = 1;
            return;
        }
        fm1_wdt_feed();
    }
    cdc_out[co_w % CO_N] = (uint8_t)c;
    RING_PUBLISH();
    co_w++;
}

static void con_puts(const char *s)
{
    while (*s)
        con_putc(*s++);
}

static void con_hex(uint32_t v, uint32_t digits)
{
    while (digits--)
        con_putc("0123456789ABCDEF"[(v >> (digits * 4u)) & 15u]);
}

static void con_dec(int32_t v)
{
    char b[12];
    uint32_t n = 0, u = v < 0 ? (uint32_t)-v : (uint32_t)v;
    if (v < 0)
        con_putc('-');
    do
        b[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) != 0 && n < sizeof b);
    while (n)
        con_putc(b[--n]);
}

static void con_kv(const char *k, int32_t v)            /* "key value\r\n" */
{
    con_puts(k);
    con_putc(' ');
    con_dec(v);
    con_puts("\r\n");
}

static void con_kx(const char *k, uint32_t v)
{
    con_puts(k);
    con_puts(" 0x");
    con_hex(v, 8);
    con_puts("\r\n");
}

static uint32_t con_num(const char **p, int *ok)        /* decimal or 0x hex */
{
    const char *s = *p;
    uint32_t v = 0, base = 10, d, n = 0;
    while (*s == ' ')
        s++;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        s += 2, base = 16;
    for (;; s++, n++) {
        char c = *s;
        if (c >= '0' && c <= '9')
            d = (uint32_t)(c - '0');
        else if (base == 16 && c >= 'a' && c <= 'f')
            d = (uint32_t)(c - 'a' + 10);
        else if (base == 16 && c >= 'A' && c <= 'F')
            d = (uint32_t)(c - 'A' + 10);
        else
            break;
        v = v * base + d;
    }
    *ok = n > 0;
    *p = s;
    return v;
}

static int con_word(const char **p, const char *w)       /* match a whole word */
{
    const char *s = *p;
    while (*s == ' ')
        s++;
    while (*w && *s == *w)
        s++, w++;
    if (*w || (*s && *s != ' '))
        return 0;
    *p = s;
    return 1;
}

static void con_memr(const char *p)
{
    int ok, ok2;
    uint32_t a = con_num(&p, &ok), n = con_num(&p, &ok2), i;
    if (!ok) {
        con_puts("usage: memr ADDR [LEN<=256]\r\n");
        return;
    }
    if (!ok2 || !n)
        n = 64;
    if (n > 256u)
        n = 256;
    if (!fm1_mem_readable(a, n)) {
        con_puts("only RAM 01C00000-01C80000 and XIP 02000000-02100000\r\n");
        return;
    }
    for (i = 0; i < n; i++) {
        if (i % 16u == 0) {
            con_hex(a + i, 8);
            con_putc(':');
        }
        con_putc(' ');
        con_hex(fm1_peek8(a + i), 2);
        if (i % 16u == 15u || i + 1u == n)
            con_puts("\r\n");
    }
}

#if FELUCCA_FLASH
static void con_flr(const char *p)                  /* flash read over SPI (no XIP decryption) */
{
    static uint8_t b[256];
    int ok, ok2;
    uint32_t a = con_num(&p, &ok), n = con_num(&p, &ok2), i;
#if BOARD_SMK37
    if (!ok || a < 0x9D000u || a >= 0x100000u) {
        con_puts("usage: flr OFFSET [LEN<=256]   (0x9D000..0xFFFFF)\r\n");
#else
    if (!ok || a < 0x93000u || a >= 0x100000u) {
        con_puts("usage: flr OFFSET [LEN<=256]   (0x93000..0xFFFFF)\r\n");
#endif
        return;
    }
    if (!ok2 || !n)
        n = 64;
    if (n > 256u)
        n = 256;
    if (a + n > 0x100000u)
        n = 0x100000u - a;
    if (!flash_ok || st_read(a, b, n)) {
        con_puts("flash not available\r\n");
        return;
    }
    for (i = 0; i < n; i++) {
        if (i % 16u == 0) {
            con_hex(a + i, 6);
            con_putc(':');
        }
        con_putc(' ');
        con_hex(b[i], 2);
        if (i % 16u == 15u || i + 1u == n)
            con_puts("\r\n");
    }
}
#endif

static void con_status(void)
{
    const engine_t *e = ENGINES[TSEL->eng_req % NENGINES];
    con_puts("felucca ");
    con_puts(FELUCCA_VERSION);
    con_puts("\r\n");
    con_kv("uptime_ms", (int32_t)fm1_ms);
    con_kv("cpu_pct", (int32_t)(song.cpu_q8 * 100u / 256u));
#if FELUCCA_CPU1
    con_kv("cpu1", (int32_t)cpu1_state);                 /* 1 did not start, 2 self-test failed, 3 running (cpu1.c) */
    con_kx("cpu1_trace", fm1_c1_trace);
    con_kv("cpu1_timeouts", (int32_t)cpu1_timeouts);
    con_kv("cpu1_gave_up", (int32_t)fm1_c1_gave_up);      /* (2.8.3) 1 a wrong job read, 2 one late, 3 barred till power-off */
    con_kv("cpu1_bad", (int32_t)fm1_c1_mb.bad);           /* jobs core 1 read wrong and refused (fm1_cpu1.h) */
    con_kx("cpu1_bad_fn", fm1_c1_mb.bad_fn);
    con_kv("cpu1_units", cpu1_units);                    /* the render units it gets: -1 its share, else a mask (fx.c) */
    con_kv("cpu1_busy_pct", (int32_t)(cpu1_busy_q8 * 100u / 256u));   /* its time in the render, of a half (fx.c) */
    con_kv("cpu1_wait_pct", (int32_t)(cpu1_wait_q8 * 100u / 256u));   /* core 0's time waiting for it */
    con_kv("cpu1_stack_free", (int32_t)cpu1_stack_free());   /* bytes of its stack the render never reached */
#endif
    con_kv("lowram", (int32_t)lowram_state());           /* the SRAM below the RAM region: 1 proved at boot, 2 not (main.c) */
    con_kv("stack_free", (int32_t)stack_free_main());    /* core 0's main stack (24 KB): bytes never reached since boot */
    con_kv("sstack_free", (int32_t)stack_free_sup());    /* its supervisor stack (8 KB) */
    con_kx("sp", stack_sp());                           /* where the main loop runs now: which of the two regions */
    con_kv("audio_max_us", (int32_t)felucca_dbg.max_us);
    con_kv("voices_shed", (int32_t)shed_count);
#if BOARD_SMK37
    con_kv("shed_t1", (int32_t)shed_trk[0]);            /* (each part's, harmoniser-spec.md §13t) */
    con_kv("shed_t2", (int32_t)shed_trk[1]);
    con_kv("shed_t3", (int32_t)shed_trk[2]);
    con_kv("fm6_ops_max", (int32_t)fm6_pr.ops_max);     /* (the probe, §13v-2: FM6's worst half since read; note-ons,
                                                         * full patch rebuilds since read) */
    con_kv("fm6_vox_max", (int32_t)fm6_pr.vox_max);
    con_kv("fm6_ons", (int32_t)fm6_pr.ons);
    con_kv("fm6_syncs", (int32_t)fm6_pr.syncs);
    fm6_pr.ops_max = fm6_pr.vox_max = fm6_pr.ons = fm6_pr.syncs = 0;
#endif
    con_kv("voices_given_up", (int32_t)voice_kills);
    con_kv("track", (int32_t)song.sel + 1);
    con_kv("batt_raw", song.batt_raw);
#if SMK_MESH_BUILD
    if (voc_trk_name(TSEL)) {                             /* (Mesh: the unit, not the track's stored SLOOP sound) */
        con_puts("engine ");
        con_puts(voc_trk_name(TSEL));
        con_puts("\r\npreset -\r\n");
    } else
#endif
    {
    con_puts("engine ");
    con_puts(e->name);
    con_puts("\r\n");
    con_puts("preset ");
    con_puts(TSEL->preset < e->npresets ? e->presets[TSEL->preset].name : "-");
    con_puts("\r\n");
    }
    con_kv("bpm", song.g[G_BPM]);
    con_kv("playing", song.playing);
    con_kv("boots", (int32_t)felucca_dbg.boots);
    con_kv("usb_resets", (int32_t)usb.resets);
    con_kv("usb_sof", (int32_t)usb.sof_seen);
    con_kv("usb_suspends", (int32_t)usb.suspends);
    con_kv("usb_retries", (int32_t)usb.retries);
    con_kv("usb_frame", (int32_t)usb.frame);
    con_kv("usb_frame_stalls", (int32_t)usb.frame_stalls);
    con_kv("usb_max_gap_polls", (int32_t)usb.max_gap);
    con_kv("midi_rx_pkts", (int32_t)usb.rx_pkts);
    con_kv("midi_tx_pkts", (int32_t)usb.tx_pkts);
#if UAC6
    con_kv("usb_layout", usb_layout_mode);               /* 0 STEREO, 1 DRUMS+RET, 2 SYNTHS+RET, 3 ALL DRY (usb.c) */
    con_kv("uac6_alt", uac.alt);                         /* the stems' stream (usb.c): 1 the host records */
    con_kv("stem_k", stem_k);                            /* of the 6 channels, those core 1 resamples (fx.c stem_balance) */
    con_kv("stem_rate", stem_rate_mode);                 /* this plug's STEM RATE: 0 48 kHz, 1 44.1 (usb.c) */
    con_kv("stem_light", stem_light);                    /* STEM FILTER: 0 FULL (12 taps), 1 LIGHT (8 taps) */
    con_kv("replug", replug_pending());                  /* main.c: 1 while a new layout or rate is being plugged */
    con_kv("stem_fx", stem_fx);                          /* 0 SLICER, 1 PUNCH, 2 PUNCH HQ (smk_tpunch.h) */
    con_kv("tp_xfade", tp_xfl);                          /* PUNCH > XFADE: 0 2.9 ms, 1 1.5 ms, 2 5.8 ms */
    con_kv("tp_linear", tp_lin);                         /* PUNCH > CURVE: 0 EQUAL, 1 LINEAR */
    con_kv("sq_held", sq_held);                          /* row 4 held: bit 0 FLIP, 1 LOOP BACK, 2 RAMP UP, 3 DOWN */
    con_kv("sq_mode", sq_mode);                          /* the step effect: 0 none, 1 FLIP, 2 LOOP BACK */
    con_kv("sq_ramp_bpm", (int32_t)sq_tempo_shown());    /* a RAMP's tempo now (0: none) */
    con_kv("sq_off0", sq_t[0].off);                      /* CARRY: track 1's offset, steps */
    con_kv("tp_on", tp_on);                              /* the stems' punch-ins set up (a stem layout and PUNCH / HQ) */
    con_kv("tp_rings", tp.n);
    con_kv("tp_ring_ms", tp.n ? (int32_t)(tp.cap * tp.s * 1000u / 44100u) : 0);   /* a ring's past */
    con_kv("tp_fx", tp.cur);                             /* the punch-in on the stems now (-1 none) */
    con_kv("stem_ch_us", (int32_t)(stem_tch / 24u));    /* a channel's resampling, a block, us (TIMER4: 24 a us) */
    con_kv("uac6_underruns", (int32_t)uac.underruns);
    con_kv("uac6_overruns", (int32_t)uac.overruns);
    con_kv("uac6_adj", (int32_t)(uac.adj_up - uac.adj_down));
    con_kv("uac6_fill_lo", (int32_t)uac.fill_lo);
    con_kv("uac6_fill_hi", (int32_t)uac.fill_hi);
    con_kv("uac6_flowing", uac.flowing);
    con_kv("uac6_pkts", (int32_t)uac.pkts);
    con_kv("uac6_frames", (int32_t)uac.frames);
    con_kv("uac6_missed", (int32_t)uac.missed);          /* IN tokens that found no packet queued */
    con_kv("uac6_stalls", (int32_t)uac.stalls);
    con_kv("uac6_recentres", (int32_t)uac.recentres);   /* the ring ran full: the reader moved back (§13d) */
    con_kv("uac6_skips", (int32_t)uac.skips);           /* frames a queued packet sat untaken (§13k) */
    con_kv("uac6_skip_drops", (int32_t)uac.skip_drops); /* frames dropped to make up for them (2026-11-21) */
    con_kv("uac6_rate_sets", (int32_t)uac.rate_sets);
#endif
#if SMK_UAC_IN_PROBE
    con_kv("uin_alt", uin.alt);                          /* the playback stream (usb.c): 1 the host plays */
    con_kv("uin_starts", (int32_t)uin.starts);
    con_kv("uin_pkts", (int32_t)uin.pkts);
    con_kv("uin_frames", (int32_t)uin.frames);
    con_kv("uin_bad", (int32_t)uin.bad);                 /* packets of a wrong size */
    con_kv("uin_small", (int32_t)uin.small);             /* packets under 47 frames (UIN_EP's FIFO cutting them?) */
    con_kv("uin_ep", UIN_EP);                            /* the playback endpoint */
    con_kv("uin_ovr", (int32_t)uin.ovr);                 /* OverRun: a packet came while one waited (lost) */
    con_kv("uin_derr", (int32_t)uin.derr);               /* DataError: CRC */
    con_kv("uin_gap_max_us", (int32_t)(uin.gap_max / FM1_TICKS_PER_US));   /* the longest time between two checks */
    con_kv("uin_gaps_over_1ms", (int32_t)uin.gaps_over);
    con_kv("uin_ovr_short", (int32_t)uin.ovr_short);     /* OverRuns after a check in time (< 0.75 ms): the hardware */
    con_kv("uin_ovr_long", (int32_t)uin.ovr_long);       /* .. after a late one: the timing */
    uin.gap_max = 0;
    con_kv("uin_rate_sets", (int32_t)uin.rate_sets);
    con_kv("uin_lb_under", (int32_t)uin.lb_under);       /* the loopback found the ring empty (a frame repeated) */
    con_kv("uin_lb_resync", (int32_t)uin.lb_resync);
    con_kv("uin_mon_step", (int32_t)uin.mon_step);       /* the monitor's step, Q16 (71330: 48000 / 44100) */
    con_kv("uin_mon_lo", uin.mon_lo == 0xFFFFFFFFu ? -1 : (int32_t)uin.mon_lo);   /* its fill, frames (target 384) */
    con_kv("uin_mon_hi", (int32_t)uin.mon_hi);
    con_kv("uin_mon_under", (int32_t)uin.mon_under);
    con_kv("uin_mon_resync", (int32_t)uin.mon_resync);
    con_kv("uin_on", UIN_ON);                            /* USB > AUDIO IN: the audio received is played (usb.c) */
    con_kv("uin_test", UIN_TEST);                        /* .. TEST: the stems carry the probe's test signals */
    con_kv("voc_mode", voc_mode);                        /* VOCODER > MODE: 0 AUDIO (dry), 1 VOCODER (smk_vocoder.h) */
    con_kv("voc_setup", voc_setup);                      /* SETUP: 0 FULL, 1 VOC + DRUMS, 2 VOC + SYNTH, 3 VOC ALONE */
    con_kv("voc_hq", voc_hq);                            /* the synthesis at 44.1 kHz now */
    con_kv("voc_skip", voc_skip);                        /* the units off now (bit 0 T1, 1 T2, 3 the drums) */
    con_kv("voc_inl", voc_inl);                          /* IN L / IN R: 0 TRACK 3, 1 CARRIER, 2 T1, 3 T2, 4 OFF */
    con_kv("voc_inr", voc_inr);
    con_kv("voc_trim_l", (int32_t)(voc_trim[0] % VOC_TRIM_N) - (int32_t)VOC_TRIM_0);   /* INPUT > TRIM L, R (dB) */
    con_kv("voc_trim_r", (int32_t)(voc_trim[1] % VOC_TRIM_N) - (int32_t)VOC_TRIM_0);
    con_kv("voc_act_db10", voc_acg > 0 ? (((int32_t)voc_log2_q8((uint32_t)voc_acg) - 12 * 256) * 1541 >> 8) * 10 / 256 : -999);   /* (AUTOCONTROL's gain, dB x 10) */
    con_kv("voc_brmode", voc_brmode);                    /* ENVELOPE > BRIDGE MODE: 0 FIXED, 1 FOLLOW */
    con_kv("voc_follow_q15", 32767 - voc.bfa);           /* (FOLLOW: the bridge's gain now, Q15) */
    con_kv("voc_cur", voc_cur);                          /* the audio track's state: 0 engine, 1 AUDIO, 2 VOCODER */
    con_kv("voc_blocks", (int32_t)voc.blocks);           /* blocks vocoded since the last status */
    con_kv("voc_peak_in", voa.peak_in);                  /* the voice's |peak|, Q15, since the last status */
    con_kv("voc_peak_out", voc.peak_out);                /* the vocoded block's, the track's scale */
    voc.blocks = 0;
    con_kv("voc_ana_blocks", (int32_t)voa.blocks);       /* the analysis's blocks since the last status (core 0) .. */
    con_kv("voc_unvoiced", (int32_t)voa.uv_blocks);       /* .. of them unvoiced (the VSM201's detector) .. */
    con_kv("voc_pause", (int32_t)voa.pause_blocks);       /* .. and a pause (the speech / pause detector, THRESHOLD) */
    con_kv("voc_rest", (int32_t)voa.rest_blocks);         /* .. and the bands at rest (BRIDGE TONE > COLOUR 0) */
    con_kv("voc_tilt", (int32_t)voc_tilt - (int32_t)VOC_TILT_FLAT);   /* BRIDGE TONE: TILT, half dB an octave */
    con_kv("voc_colour", voc_colour * 10);               /* .. COLOUR % */
    con_kv("voc_blend", voc_blend);                      /* .. BLEND: 0 SUM, 1 FILL */
    con_kv("voc_agc", voc_agc);
    con_kv("voc_norm", voc_norm);                        /* BRIDGE TONE > NORMAL: 0 OFF (flat), 1 ON (the VSM201's) */                          /* SILENCE > AGC: 0 OFF, 1 PEAKS, 2 LIGHT, 3 FULL */
    con_kv("voc_emsel", voc_emsel);                      /* the vocoder page: VOCODER EMPHASIS (with NORMAL) */
    con_kv("vpg_byp", vpg.byp);                          /* .. BYPASS 0 OFF, 1 REPLACEMENT, 2 SPEECH */
    con_kv("vpg_brsel", vpg.brsel);                      /* .. BRIDGING, ADDITION: 0 OFF, 1 SUM, 2 INDIVIDUAL */
    con_kv("vpg_addsel", vpg.addsel);
    con_kv("vpg_actl", vpg.actl);                        /* .. AUTOCONTROL */
    con_kv("vpg_mute", (int32_t)vpg.mute);               /* .. the channels muted, bit per channel */
    con_kv("voc_agc_env", voc.agc_env);                  /* the carrier AGC: the summed carrier's level (mean |x|) */
    con_kv("voc_agc_g", voc.agc_g);                      /* .. its gain now, Q15 (32767: 1.0) */
    con_kv("voc_vmode", voc_vmode);                      /* CARRIER > VOICE: 0 AUTO, 1 VOICED, 2 UNVOICED */
    con_kv("voc_bridge", voc_bridge);                    /* SILENCE > BRIDGE: 0 OFF, 1..17 -48 .. 0 dB */
    voa.blocks = voa.uv_blocks = voa.pause_blocks = voa.rest_blocks = 0;
    voa.peak_in = voc.peak_out = 0;
    con_kv("uin_peak_l", uin.peak_l);                    /* |sample| since the last status */
    con_kv("uin_peak_r", uin.peak_r);
    uin.peak_l = uin.peak_r = 0;
    {   /* track 3's carrier voices now (2026-11-04: a sequenced note against a played one): per active voice
         * t3v = note | vel << 8 | gate << 16 | stage << 20, t3env its amplitude (Q15) */
        uint32_t i;
        for (i = 0; i < NVOICE; i++) {
            const voice_t *v = &trk[VOC_TRK].v[i];
            if (!v->active)
                continue;
            con_kv("t3v", (int32_t)(v->note | (uint32_t)v->vel << 8 | (uint32_t)v->gate << 16 | (uint32_t)v->stage << 20));
            con_kv("t3env", v->env_out);
        }
    }
#endif
#if FELUCCA_FLASH
    con_kv("flash", flash_ok);
#endif
}

static void con_dbg(void)
{
    const uint32_t *w = (const uint32_t *)&felucca_dbg;
    static const char *const NAMES[] = {"magic", "halves", "max_us", "nested", "in_audio", "late",
                                        "timer_irqs", "ui_frames", "last_us", "cpu_q8", "boots",
                                        "stage", "page", "home", "prev_stage", "prev_page",
                                        "prev_home", "prev_rst", "prev_frames"};
    uint32_t i;
    for (i = 0; i < sizeof NAMES / sizeof NAMES[0] && i < sizeof felucca_dbg / 4u; i++)
        con_kx(NAMES[i], w[i]);
}

#if SMK_TIMING
/* where an audio half's time goes (smk_timing.h), in us: each figure's worst, the worst half's split, the mean over
 * the halves past the shed line (85 %) and the mean over every half; then cleared */
static void con_timing(void)
{
    uint32_t i, n = tim.n_over, h = tim.halves;
    con_kv("halves", (int32_t)tim.halves);
    con_kv("over_85", (int32_t)n);
    con_puts("what max worst_half over_mean mean (us)\r\n");
    for (i = 0; i < TS_N; i++) {
        con_puts(TS_NAME[i]);
        con_putc(' ');
        con_dec((int32_t)(tim.max[i] / FM1_TICKS_PER_US));
        con_putc(' ');
        con_dec((int32_t)(tim.worst[i] / FM1_TICKS_PER_US));
        con_putc(' ');
        con_dec(n ? (int32_t)(tim.over[i] / n / FM1_TICKS_PER_US) : 0);
        con_putc(' ');
        con_dec(h ? (int32_t)(tim.sum[i] / h * 16u / FM1_TICKS_PER_US) : 0);
        con_puts("\r\n");
    }
    fm1_irq_off();
    memset(tim.max, 0, sizeof tim.max), memset(tim.worst, 0, sizeof tim.worst), memset(tim.over, 0, sizeof tim.over);
    memset(tim.sum, 0, sizeof tim.sum);
    tim.halves = tim.n_over = 0;
    fm1_irq_on();
}
#endif

static void con_crash(void)
{
    if (fm1_crash.magic != FM1_CRASH_MAGIC) {
        con_puts("no crash record\r\n");
        return;
    }
    con_kv("count", (int32_t)fm1_crash.count);
    con_kx("vec", fm1_crash.vec);
    con_kx("pc", fm1_crash.pc);
    con_kx("rets", fm1_crash.rets);
    con_kx("emu", fm1_crash.emu);
    con_kx("sp", fm1_crash.sp);
    con_kx("psr", fm1_crash.psr);
    con_kv("uptime_ms", (int32_t)fm1_crash.uptime_ms);
    con_kv("early", (int32_t)fm1_crash.early);
}

static void con_params(void)
{
    uint32_t i;
    for (i = 0; i < P_COUNT; i++) {
        con_dec((int32_t)i);
        con_putc('=');
        con_dec(TSEL->p[i]);
        con_puts(i % 8u == 7u || i + 1u == P_COUNT ? "\r\n" : " ");
    }
}

#if BOARD_SMK37
static void con_smk(void)                               /* the SMK-37 Pro inputs (smk_input.h) */
{
    uint32_t i;
    con_kv("adc_ok", (int32_t)fm1_in.adc_ok);
    con_kv("adc_miss", (int32_t)fm1_in.adc_miss);
    con_kv("frames", (int32_t)fm1_in.frames);
    con_puts("pad raw ");
    for (i = 0; i < SMK_NPAD; i++) { con_dec(fm1_in.pad_raw[i]); con_putc(' '); }
    con_puts("\r\npad base ");
    for (i = 0; i < SMK_NPAD; i++) { con_dec(fm1_in.pad_base[i]); con_putc(' '); }
    con_puts("\r\npad st ");
    for (i = 0; i < SMK_NPAD; i++) { con_dec(fm1_in.pad_st[i]); con_putc(' '); }
    con_puts("\r\nfader raw ");
    for (i = 0; i < 4u; i++) { con_dec(fm1_in.fad_raw[i]); con_putc(' '); }
    con_puts("\r\nfader ");
    for (i = 0; i < 4u; i++) { con_dec(fm1_in.fader[i]); con_putc(' '); }
    con_puts("\r\n");
    con_kv("wheel0", fm1_in.wheel[0]);
    con_kv("wheel1", fm1_in.wheel[1]);
    con_kv("bend", perf_bend);
    con_kv("modw", perf_modw);
    con_kv("pedal", fm1_in.pedal);
    con_kv("batt", fm1_in.batt);
    con_kx("buttons", fm1_in.buttons);
    con_kx("notes", fm1_in.notes);
    for (i = 0; i < FM1_NENC; i++) {
        con_puts("enc");
        con_dec((int32_t)i);
        con_putc('=');
        con_dec(fm1_in.enc_steps[i]);
        con_putc(i + 1u == FM1_NENC ? '\r' : ' ');
    }
    con_puts("\r\n");
}

/* what the firmware sends the pads: GRB words by hardware pad (0..7 top row, 8..15 bottom row) */
static void con_leds(void)
{
    uint32_t i;
    for (i = 0; i < SMK_NPAD; i++) {
        con_puts("pad");
        con_dec((int32_t)i);
        con_puts(" grb ");
        con_hex(padled_rgb[i], 6);
        con_puts(i % 4u == 3u ? "\r\n" : "  ");
    }
}

/* the pad LEDs' colour order: hardware pad 8 (bottom left) red, 9 green, 10 blue, 11 white, for 20 s */
static void con_padtest(void)
{
    uint32_t i;
    for (i = 0; i < SMK_NPAD; i++)
        padled_set(i, 0, 0, 0);
    padled_set(8, 40, 0, 0);
    padled_set(9, 0, 40, 0);
    padled_set(10, 0, 0, 40);
    padled_set(11, 40, 40, 40);
    padled_hold_until = fm1_ms + 20000u;
    con_puts("top row from the left: red green blue white\r\n");
}

/* one button LED alone for 8 s, to map them (bled 0..18) */
static void con_bled(const char *p)
{
    int ok;
    uint32_t n = con_num(&p, &ok);
    if (!ok || n >= SMK_NLED) {
        con_puts("usage: bled 0..18\r\n");
        return;
    }
    bled_id = (uint8_t)n;
    bled_hold_until = fm1_ms + 8000u;
    con_puts("on\r\n");
}
#endif

#ifdef SMK_HARM
/* the probe's cache commands (smk37-devtools harmoniser-spec.md §13v-1; the AC79 SDK's cache_way_config and
 * flush_all_dcache, cpu.a cache.c.o, read as LLVM IR): the data cache's ways 0-6 freed as RAM (0x1F28000, 28 KB), way 7
 * kept; the instruction cache untouched. CACHE_CON 0x1EEE008 (b14 idle, b8 / b9 on), 0x1EEE00C the data ways (three
 * 8-bit masks), 0x1EEE010 the instruction ways. Undone by a power cycle */
static void cache_console(const char *p)               /* (read-only since Build 1.7: the registers) */
{
    uint32_t con, dw, iw;
    (void)p;
    fm1_cache_regs(&con, &dw, &iw);
    con_puts("cache con ");
    con_hex(con, 8);
    con_puts(" dways ");
    con_hex(dw, 8);
    con_puts(" iways ");
    con_hex(iw, 8);
    con_putc(13);
    con_putc(10);
}
#endif
#ifdef SMK_HARM
/* the vocoder build: the harmoniser (smk_harm.h). "hprobe" (or "harm"): its state, the tracker's last period as Hz,
 * frames, voiced frames, the input's peak (as the probe printed them: the scratchpad's track.ps1 reads that part), then
 * the sung note, the voices' notes, the output's peak, REPEAT; the peaks cleared. "hprobe on|off" = HOME > HARMONY */
static void hp_console(const char *p)
{
    int on;
    if (con_word(&p, "probe")) {                        /* harm probe eq | vox | off (§13v-3; not kept) */
        hm_probe = (uint8_t)(con_word(&p, "eq") ? 1u : con_word(&p, "vox") ? 2u : 0u);
    }
    on = con_word(&p, "on") ? 1 : con_word(&p, "off") ? 0 : -1;
    uint32_t per = hm.per, f10 = per ? (uint32_t)(5512u * 2560u / per) : 0u, v;   /* deci-Hz at 5.5125 kHz (44100 / 8) */
    if (on >= 0)
        hm_set((uint32_t)on);
    con_puts("hprobe ");
    con_puts(hm_on ? "on" : "off");
    con_puts(" f0 ");
    con_dec((int32_t)(f10 / 10u));
    con_putc('.');
    con_dec((int32_t)(f10 % 10u));
    con_puts(" Hz frames ");
    con_dec((int32_t)hm.frames);
    con_puts(" voiced ");
    con_dec((int32_t)hm.voiced);
    con_puts(" peak ");
    con_dec(hm.pk_in);
    con_puts(" | sung ");
    con_dec(hm.tnote);
    con_puts(" notes");
    for (v = 0; v < 3u; v++) {
        con_putc(' ');
        con_dec(hm.note[v]);
    }
    con_puts(" ratio x1000");                         /* (each voice's, as it plays: (1 - dinc / 32768)) */
    for (v = 0; v < 3u; v++) {
        con_putc(' ');
        con_dec(1000 - hm.dinc[v] * 1000 / 32768);
    }
    con_puts(" pitch ");
    con_dec(hm_pitch);
    con_puts(" fb ");
    con_dec(hm_fb);
    con_puts(" wd ");
    con_dec(hm_wd);
    con_puts(" out ");
    con_dec(hm.pk_out);
    con_puts(hm.rep ? " repeat" : "");
    con_putc(13);
    con_putc(10);
    {   /* the HARMONY page's settings (2026-11-13: "nothing seems to give control": each one that can silence the
         * harmony or take it from the keys, on one line) */
        uint32_t v;
        con_puts("  page: sel T");
        con_dec((int32_t)song.sel + 1);
        con_puts(" ctl ");
        con_dec(hs.ctl);
        con_puts(" vsel ");
        con_dec(hs.vsel);
        con_puts(" byp ");
        con_dec(hs.byp);
        con_puts(" mute ");
        con_dec(hs.mute);
        con_puts(" inl ");
        con_dec(hs.inl);
        con_puts(" dry ");
        con_dec(hs.dry);
        con_puts(" fbl ");
        con_dec(hs.fbl);
        con_puts(" eq ");
        con_dec(hs.low);
        con_puts("/");
        con_dec(hs.high);
        con_puts(" | fn/lv/mic/on");
        for (v = 0; v < 3u; v++) {
            con_puts(" ");
            con_dec(hs.fn[v]);
            con_puts("/");
            con_dec(hs.lv[v]);
            con_puts("/");
            con_dec(hs.mic[v]);
            con_puts("/");
            con_dec(hm.on[v]);
        }
        con_puts(" | pads ");
        con_dec(hm_pad);
        con_puts(" voice-in ");
        con_dec(hm_send[0]);
        con_puts((hm_lrate & 15u) == 15u ? " rate 22K" : hm_lrate & 15u ? " rate mixed" : " rate 44.1");   /* (LANE
                                                         * RATE: §13x) */
        con_putc(13);
        con_putc(10);
        con_puts("  voices (§13n, cleared): steals ");      /* (a held voice taken, faded; notes that waited; let go
                                                         * waiting; now: released voices open, notes waiting) */
        con_dec((int32_t)hv.steals);
        con_puts(" waits ");
        con_dec((int32_t)hv.waits);
        con_puts(" drops ");
        con_dec((int32_t)hv.drops);
        con_puts(" | now hold/rel ");
        for (v = 0; v < 3u; v++) {
            con_dec(hv.hold[v]);
            con_puts(hm.note[v] && !hv.hold[v] ? "r " : " ");
        }
        con_puts("waiting ");
        con_dec(hv.wc);
        hv.steals = hv.waits = hv.drops = 0;
        con_putc(13);
        con_putc(10);
        con_puts("  lanes (§13v): thin ");                  /* (LANE THIN, LANE RATE as masks, bit k lane k; mono now;
                                                         * thinned voices per lane; thinned / back since read) */
        con_hex(hm_thin, 1);
        con_puts(" rate22 ");
        con_hex(hm_lrate, 1);
        con_puts(hm_lmono ? " mono-with-stems on" : " mono-with-stems off");
        con_puts(" now ");
        con_hex(hm_lmask, 1);
        con_puts(" | thinned");
        for (v = 0; v < HL_N; v++) {
            con_putc(' ');
            con_dec(hm_ln[v].th[0] + hm_ln[v].th[1] + hm_ln[v].th[2]);
        }
        con_puts(" | thins ");
        con_dec((int32_t)hv.thins);
        con_puts(" back ");
        con_dec((int32_t)hv.unthins);
        con_puts(" probe ");
        con_puts(hm_probe == 1u ? "eq-off" : hm_probe == 2u ? "vox-off" : "off");
        hv.thins = hv.unthins = 0;
        con_putc(13);
        con_putc(10);
        con_puts("  lanes in/out/write (int16 peaks), bank F:");   /* (§12: VOICE, T2, T3, DRUMS; cleared) */
        for (v = 0; v < 4u; v++) {
            con_puts(v == 0 ? " v " : v == 1 ? " t2 " : v == 2 ? " t3 " : " d ");
            con_dec(hm.lpi[v]);
            con_puts("/");
            con_dec(hm.lpo[v]);
            con_puts("/");
            con_dec(hm.lpf[v]);
            con_puts(" f");
            con_dec(hm_send[v]);
            if (hm_ln[v].quiet >= HM_QBLK)
                con_puts(" zz");                        /* (§13f: asleep, silent) */
            hm.lpi[v] = hm.lpo[v] = hm.lpf[v] = 0;
        }
        con_putc(13);
        con_putc(10);
    }
    hm.pk_in = hm.pk_out = 0;
}
#endif

static void con_exec(const char *p)
{
    if (con_word(&p, "help") || con_word(&p, "?"))
        con_puts("status  dbg  crash  params  memr ADDR [LEN]  flr OFF [LEN]  cpu1 units MASK|auto  uboot yes\r\n");
    else if (con_word(&p, "status"))
        con_status();
    else if (con_word(&p, "dbg"))
        con_dbg();
    else if (con_word(&p, "crash"))
        con_crash();
    else if (con_word(&p, "params"))
        con_params();
#if UAC6
    else if (con_word(&p, "dither")) {                   /* dither 0 | 1: the 16-bit stems' TPDF dither (usb.c, §13j's
                                                         * A/B; not saved, off at power-on) */
        int ok;
        uint32_t a = con_num(&p, &ok);
        if (ok)
            stem_dither = (uint8_t)(a != 0u);
        con_kv("stem_dither", stem_dither);
    }
#endif
#if SMK_TIMING
    else if (con_word(&p, "timing"))
        con_timing();
    else if (con_word(&p, "setup")) {                    /* setup N (0 FULL .. 3 VOC ALONE), setup in L R (0 TRACK 3,
                                                         * 1 CARRIER, 2 T1, 3 T2, 4 OFF): as HOME > SETUP, not saved */
        int ok, ok2;
        uint32_t a, b;
        if (con_word(&p, "dbg")) {
            if ((a = con_num(&p, &ok)), ok)
                voc_dbg = (uint8_t)(a & 7u);             /* (bit 0 no HQ, bit 1 no two saws, bit 2 two saws in
                                                         * every SETUP) */
            con_kv("voc_dbg", voc_dbg);
        } else if (con_word(&p, "in")) {
            a = con_num(&p, &ok), b = con_num(&p, &ok2);
            if (ok && ok2 && a < VR_N && b < VR_N)
                voc_inl = (uint8_t)a, voc_inr = (uint8_t)b;
        } else if ((a = con_num(&p, &ok)), ok && a < VSU_N) {
            voc_setup = (uint8_t)a;
        }
        con_kv("voc_setup", voc_setup);
        con_kv("voc_hq", voc_hq);
        con_kv("voc_skip", voc_skip);
        con_kv("voc_inl", voc_inl);
        con_kv("voc_inr", voc_inr);
    }
#endif
#if BOARD_SMK37
    else if (con_word(&p, "smk"))
        con_smk();
    else if (con_word(&p, "padtest"))
        con_padtest();
    else if (con_word(&p, "leds"))
        con_leds();
    else if (con_word(&p, "bled"))
        con_bled(p);
#endif
#ifdef SMK_HARM
    else if (con_word(&p, "hprobe") || con_word(&p, "harm"))
        hp_console(p);
    else if (con_word(&p, "cache"))
        cache_console(p);
#endif
    else if (con_word(&p, "memr"))
        con_memr(p);
#if FELUCCA_CPU1
    else if (con_word(&p, "cpu1")) {                     /* cpu1 units MASK | auto: the render units core 1 gets (fx.c
                                                         * units_split: bit k = synth part k, bit 3 = the drums), live */
        if (con_word(&p, "units")) {
            int ok;
            uint32_t v;
            if (con_word(&p, "auto"))
                cpu1_units = -1;
            else if ((v = con_num(&p, &ok)), ok && v <= 15u)
                cpu1_units = (int32_t)v;
            else {
                con_puts("usage: cpu1 units MASK(0-15)|auto\r\n");
                return;
            }
        }
        con_kv("cpu1_units", cpu1_units);
    }
#endif
#if FELUCCA_FLASH
    else if (con_word(&p, "flr"))
        con_flr(p);
#endif
    else if (con_word(&p, "uboot")) {
        if (con_word(&p, "yes")) {
            con_puts("entering UBOOT\r\n");
            usb.uboot_req = 1;                         /* main loop: same path as the SysEx key */
        } else {
            con_puts("type 'uboot yes'\r\n");
        }
    } else if (*p)
        con_puts("? (help)\r\n");
}

static void cdc_task(void)                              /* main loop */
{
    if (cdc.dtr && !con.dtr_seen) {
        con_puts("\r\nFelucca ");
        con_puts(FELUCCA_VERSION);
        con_puts(" console - 'help'\r\n> ");
    }
    con.dtr_seen = cdc.dtr;
    while (ci_r != ci_w) {
        char c;
        RING_PUBLISH();                                /* usb_poll (producer) can preempt us */
        c = (char)cdc_in[ci_r % CI_N];
        RING_PUBLISH();
        ci_r++;
        if (c == '\r' || c == '\n') {
            if (c == '\n' && con.len == 0)
                continue;                              /* the LF of a CR LF */
            con_puts("\r\n");
            con.line[con.len] = 0;
            con.stalled = 0;
            con_exec(con.line);
            con.len = 0;
            con_puts("> ");
        } else if (c == 0x7F || c == 0x08) {
            if (con.len) {
                con.len--;
                con_puts("\b \b");
            }
        } else if (c >= ' ' && c < 0x7F && con.len + 1u < CON_LINE) {
            con.line[con.len++] = c;
            con_putc(c);
        }
    }
}
