/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* FELUCCA boot and main loop. Boot order: WDT first, boot-loop guard, fatal
 * vectors, guards; then LCD, input (TIMER5 IRQ, 10 kHz), audio (ALNK0 IRQ). */
#ifndef UI_SMALL                 /* (2.7) compiled for size: not the audio path (gfx.c UI_SMALL); the host tests: nothing */
#define UI_SMALL
#endif
extern uint32_t _data_start[], _data_end[], _data_load[], _bss_start[], _bss_end[];
extern uint32_t _pool_start[], _pool_end[], _rt_start[], _rt_end[], _rt_load[];
extern uint32_t _c1_start[], _c1_end[], _c1_load[];
#if RAM_HOT
extern uint32_t _rh_start[], _rh_end[], _rh_load[];
#endif
extern uint32_t _lr_start[], _lr_end[];

/* .lowram (app.ld): the SRAM between the second core's loop and the boot status words at 0x01C07F00, which no
 * FM-1 firmware had used before (Felucca's map keeps it for RAM-run debug, which SLOOP has no build for). It holds
 * the reverb lines, the second core's stacks and the render split's scratch (fx.c), so the split costs the RAM
 * region nothing. Proved once at boot: every word takes and gives back a pattern, then the region is zeroed as
 * .pool is. Console: lowram (1 proved, 2 a word failed: the build must not rely on this SRAM). */
static uint8_t lowram_ok;
UI_SMALL static uint8_t lowram_test(void)
{
    uint32_t *d, bad = 0;
    for (d = _lr_start; d < _lr_end; d++)
        *d = ~(uint32_t)(uintptr_t)d;
    for (d = _lr_start; d < _lr_end; d++)
        bad |= *d != ~(uint32_t)(uintptr_t)d;
    for (d = _lr_start; d < _lr_end; d++)
        *d = 0;
    return bad ? 2u : 1u;
}
UI_SMALL static uint32_t lowram_state(void) { return lowram_ok; }   /* console.c */

/* core 0's two stacks (app.ld: 24 KB from _ustack_lo, 8 KB from _sstack_lo), never measured before: painted at boot
 * with a mark up to 512 B below whichever of sp / ssp / usp sits in each region (the live frames), so the console
 * can say how deep each has gone since (stack_free, sstack_free: bytes above the guard band never reached) and which
 * region the main loop runs on (sp). What they say decides whether _guard0 may move up and the pool grow. */
extern char _ustack_top[];
#define STACK_MARK 0x4B4D5453u                  /* "STMK" */
UI_SMALL static void stack_paint(char *lo, char *top)
{
    uint32_t a = (uint32_t)(uintptr_t)lo, lim = (uint32_t)(uintptr_t)top, p[3], i, *d;
    p[0] = fm1_sp();                            /* (fm1_guard.h) */
    p[1] = fm1_ssp();
    p[2] = fm1_usp();
    for (i = 0; i < 3u; i++)
        if (p[i] >= a + 512u && p[i] < lim + 512u && p[i] - 512u < lim)
            lim = p[i] - 512u;
    for (d = (uint32_t *)lo; (uint32_t)(uintptr_t)d < lim; d++)
        *d = STACK_MARK;
}
UI_SMALL static uint32_t stack_free(const char *lo, const char *top)   /* bytes of marks still in place, from the guard band up */
{
    const uint32_t *d = (const uint32_t *)lo;
    while ((const char *)d < top && *d == STACK_MARK)
        d++;
    return (uint32_t)((const char *)d - lo);
}
UI_SMALL static uint32_t stack_free_main(void) { return stack_free(_ustack_lo, _ustack_top); }   /* console.c */
UI_SMALL static uint32_t stack_free_sup(void) { return stack_free(_sstack_lo, _sstack_top); }
UI_SMALL static uint32_t stack_sp(void) { return fm1_sp(); }


/* TIMER5 outranks ALNK0 (timer5_start): the scan keeps its pace while a half buffer renders. Nested in
 * the render it only scans and counts ms; the USB and UART polls wait for the first tick after the
 * render, so usb_poll never runs nested. The USB audio stream cannot wait (one packet per 1 ms frame, a
 * render takes up to a few ms): uac_service also runs nested. It touches only EP4 (INDEX set on every
 * access) and the consumer side of the audio ring, and usb_poll never runs nested, so the two never
 * interleave. The time spent nested is handed to the audio ISR: its load figures stay render-only.
 * (After Felucca 1.0.) */
void fm1_timer5_irq(void)
{
    static uint32_t sub, owed;
    uint32_t t0 = fm1_ticks(), usb_due = sub % 5u == 0u;
#if UAC6
    /* the stems' packets (up to 882 bytes) take ~0.6 ms on the bus: polled at 2 kHz, the next one was queued after
     * the host's next IN token in ~9 % of the frames (the probe, on a unit). EP4 at 5 kHz as well while a stems
     * layout runs (two SIE accesses while a packet is out; none while the host does not record) */
    uint32_t uac_due = usb_due || (uac6_on && sub % 2u == 0u);
#endif
    fm1_timer5_ack();
    felucca_dbg.timer_irqs++;
    fm1_input_tick();
#if BOARD_SMK37
    smo_tick();                                 /* TRS MIDI OUT: a byte when the last has gone (also nested) */
#endif
    {   /* milliseconds from the 24 MHz TIMER4 (robust to a late tick) */
        static uint32_t last, acc;
        acc += t0 - last;
        last = t0;
        while (acc >= 1000u * FM1_TICKS_PER_US) {
            acc -= 1000u * FM1_TICKS_PER_US;
            fm1_ms++;
        }
    }
    if (usb_due)
        owed |= 1u;                             /* 2 kHz: all USB SIE traffic lives here */
#if FELUCCA_UART
    if (sub % 5u == 2u)
        owed |= 2u;                             /* 2 kHz: <= ~7 bytes per call at 31250 baud */
#endif
    if (++sub == 10u)
        sub = 0;
    if (felucca_dbg.in_audio) {
        felucca_dbg.nested++;
#if SMK_UAC_IN_PROBE
        if (uac_due)                            /* (5 kHz with the stems, as EP4: 2026-11-04, at 2 kHz ~0.9 % of the
                                                 * packets overran, two arriving inside one poll with the stems out) */
            T5_FAR(uin_rx)();                           /* the playback probe: a packet a ms cannot wait for the render either
                                                 * (on the unit, polled only between renders, ~18 % were overrun);
                                                 * EP4's RX side and the ring's writer only, as uac_service */
#endif
#if UAC6
        if (uac_due)
            T5_FAR(uac_service)();
#elif FELUCCA_UAC
        if (usb_due)
            T5_FAR(uac_service)();
#endif
        t5_nested_ticks += fm1_ticks() - t0;
        return;
    }
    if (owed & 1u)
        usb_poll();
#if UAC6
    else if (uac_due) {
#if SMK_UAC_IN_PROBE
        T5_FAR(uin_rx)();                               /* (the audio in at the stems' 5 kHz too, before their packet) */
#endif
        T5_FAR(uac_service)();                          /* (not nested: usb_poll does not run now, no interleaving) */
    }
#endif
#if FELUCCA_UART
    if (owed & 2u)
        uart_midi_poll();
#endif
    owed = 0;
}
extern void isr_timer5(void);

UI_SMALL static void timer5_start(void)                 /* OSC /4 = 6 MHz, PRD 600 -> 10 kHz */
{
    /* above ALNK0 (3): the tick may nest into the audio render (a few us; plain registers, the
     * MIDI rings are single-producer / single-consumer). Below it, a tick waited for the render
     * and the column it had lit stayed on longer: the LEDs shimmered, beating against the audio
     * blocks (1378 / s against the 909 / s scan) */
    fm1_timer5_start(isr_timer5, 4);
}

UI_SMALL static void hexs(char *b, uint32_t v)
{
    uint32_t i;
    for (i = 0; i < 8u; i++)
        b[i] = "0123456789ABCDEF"[(v >> (28u - 4u * i)) & 15u];
    b[8] = 0;
}

#if UAC6 && !SMK_UAC_PROBE
/* SMK-37: USB LAYOUT and STEM RATE live. Once the menu's choice differs from what this plug presents and has held
 * for REPLUG_SETTLE_MS (the knob may pass through other layouts on the way), the keyboard leaves the bus (usb_unplug),
 * stays off for REPLUG_OFF_MS (the host notices a cable pulled), then plugs back with the new layout and rate
 * (usb_plug): the computer finds that device (each its own serial). The sound and the sequencer run on throughout;
 * fx.c makes the new layout's channels from the next block (stem_layout) and shares out STEM FX's memory again */
#define REPLUG_SETTLE_MS 1200u
#define REPLUG_OFF_MS 1000u
static uint8_t replug_st;                                   /* 0 idle, 1 settling, 2 off the bus */
static int replug_pending(void)                             /* (the menu: RE-PLUG while it is due) */
{
    return replug_st != 0u;
}
static void usb_replug_task(uint32_t now)
{
    static uint8_t lay, rate;
    static uint32_t t;
    uint8_t l = (uint8_t)(ul_offered(usb_layout) ? usb_layout : UL_STEREO);
    uint8_t r = (uint8_t)(l != UL_STEREO ? stem_rate & 3u : 0u);   /* (STEREO: STEM RATE does not apply) */
    if (usb.detached)
        return;                                             /* (an update or UBOOT under way) */
#if BOARD_SMK37
    if (ed_hold_ms && now - ed_hold_ms < 3000u)
        return;                                             /* (an editor's restore under way: USB LAYOUT from it after) */
#endif
    if (replug_st == 2u) {
        if (now - t < REPLUG_OFF_MS)
            return;
        usb_layout_mode = l;                                /* (the latest choice) */
        stem_rate_mode = r;
        stem_layout = l;
        usb_plug();
        replug_st = 0;
        return;
    }
    if (l == usb_layout_mode && r == stem_rate_mode) {
        replug_st = 0;                                      /* (back where it is: nothing to do) */
        return;
    }
    if (replug_st == 0u || l != lay || r != rate) {
        lay = l, rate = r, t = now, replug_st = 1;          /* (the choice moved: wait for it to settle) */
        return;
    }
    if (now - t < REPLUG_SETTLE_MS)
        return;
    usb_unplug();
    t = now, replug_st = 2;
}
#elif BOARD_SMK37
static int replug_pending(void) { return 0; }   /* (the probe: no re-plug) */
#endif

#if BOARD_SMK37
/* the SMK-37 Pro's 4 faders, tracks 1..4 (4 = drums), by FADER BANK (ui_input.c smk_fbank): A level, B the
 * track's filter (P_TFLT: low-pass left, open in the middle, high-pass right), C reverb send, D delay send; with
 * HARMONY on, E HARM (PITCH, FEEDBACK, VOICE IN, WET / DRY) and F SENDS (T2, T3, the drums into the harmoniser).
 * PICKUP (2026-11-12): a fader acts only once it reaches the value its bank holds (within FB_HOT steps, or moving
 * through it either way), so nothing jumps after a bank change; until then the screen shows it waiting. */
#if SMK_VOC_LEAN && defined(SMK_HARM)
#define SMK_HP_FADER(i, w, u) hp_fader((i), (w), (u))   /* (the HARMONY page up: it shows the fader, ui_hpage.c) */
#else
#define SMK_HP_FADER(i, w, u) 0
#endif
/* the LEVEL faders' law (harmoniser-spec.md §13b, signed off 2026-11-15): position 0 off, 1..100 -> -40..0 dB, 101..127
 * -> 0..+2 dB, as a map from the fader to the value (a project's values, MIDI, the encoders: untouched). LEVEL is 0.5 dB a
 * step (112 = 0 dB); the drums' level is linear (100 at the fader's 100): the same dB */
static const uint8_t SMK_LVL_LAW[128] = {0,32,33,34,34,35,36,37,38,38,39,40,41,42,43,43,44,45,46,47,47,48,49,50,51,51,52,53,54,55,55,56,57,58,59,59,60,61,62,63,64,64,65,66,67,68,68,69,70,71,72,72,73,74,75,76,76,77,78,79,80,80,81,82,83,84,85,85,86,87,88,89,89,90,91,92,93,93,94,95,96,97,97,98,99,100,101,101,102,103,104,105,106,106,107,108,109,110,110,111,112,112,112,112,113,113,113,113,113,113,113,114,114,114,114,114,114,115,115,115,115,115,115,115,116,116,116,116
};
static const uint8_t SMK_DRL_LAW[128] = {0,1,1,1,1,1,1,1,1,1,1,2,2,2,2,2,2,2,2,2,2,3,3,3,3,3,3,3,4,4,4,4,4,4,5,5,5,5,6,6,6,6,7,7,7,8,8,8,9,9,10,10,11,11,12,13,13,13,14,15,16,16,17,18,19,20,21,21,22,24,25,27,27,28,30,32,33,33,35,38,40,42,42,45,47,50,53,53,56,60,63,67,71,71,75,79,84,89,89,94,100,100,100,100,106,106,106,106,106,106,106,112,112,112,112,112,112,119,119,119,119,119,119,119,126,126,126,126};
#define SMK_LAW(f, drum) ((drum) ? SMK_DRL_LAW[(f) & 127u] : SMK_LVL_LAW[(f) & 127u])
static void smk_faders(void)
{
    static uint8_t last[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    uint32_t i;
    if (smk_fader_resync) {                               /* (the cats went: the faders where they are, none acts) */
        smk_fader_resync = 0;
        for (i = 0; i < 4u; i++)
            if (last[i] != 0xFF)
                last[i] = fm1_in.fader[i];
        return;
    }
    if (daw_on) {                                         /* DAW mode: the faders send MIDI (ui_daw.c); back from it */
        smk_fbank_new = 1;                                /* each waits to move again */
        return;
    }
    if (smk_fbank_new) {                                  /* a new bank: each fader waits to pick up */
        smk_fbank_new = 0;
        smk_flive = 0;
        ui.force = 1;
    }
#if SMK_MESH_BUILD
    {   /* ORDER swapped bank A's faders 1 and 2 (ui_fbank.c mesh_fb_id): each waits to pick up its new unit's level */
        static int16_t ord = -1;
        if (mesh_v[MID_ORDER] != ord) {
            if (ord >= 0 && smk_fbank % FB_N == 0u)
                smk_flive &= (uint8_t)~3u;
            ord = mesh_v[MID_ORDER];
        }
    }
#endif
    for (i = 0; i < 4u && i < NTRK; i++) {
        uint32_t v = fm1_in.fader[i];
        int16_t *pv;
        if (last[i] == 0xFF || fm1_in.frames < 200u) {   /* (the first readings settle) */
            last[i] = (uint8_t)v;
            smk_fpos[i] = (uint8_t)(v > 127u ? 127u : v);
            continue;
        }
        if (v == last[i])
            continue;
        {   /* PICKUP: not yet live, it acts once it is near the bank's value or has passed it */
            int16_t *tv;
            const param_desc_t *d = fb_param(smk_fbank % FB_N, i, &tv);
            int32_t t = clamp(*tv - d->min, 0, 127), p = last[i], q = (int32_t)(v > 127u ? 127u : v);
            last[i] = (uint8_t)v;
            smk_fpos[i] = (uint8_t)q;
            if (smk_fbank % FB_N == 0u && !SMK_MESH_BUILD)   /* (LEVEL: its law, so the pickup compares values) */
                p = SMK_LAW((uint32_t)p, i == TRK_DRUM), q = SMK_LAW((uint32_t)q, i == TRK_DRUM);
            if (d->max == d->min) {                       /* (nothing to set: HARMONY's T1 on B, D, F) */
                if (!SMK_HP_FADER(i, 0, 0))
                    fb_touch();
                continue;
            }
            if (!((smk_flive >> i) & 1u)) {
                if ((q - t <= FB_HOT && t - q <= FB_HOT) || (p - t) * (q - t) < 0)
                    smk_flive |= (uint8_t)(1u << i);
                else {
                    if (!SMK_HP_FADER(i, 1, q < t))
                        fb_touch();                       /* (the screen up: its arrow shows the way; the HARMONY page:
                                                           * its header says which way) */
                    ui.force = 1;
                    continue;
                }
            }
        }
#if SMK_MESH_BUILD
        mesh_fader(mesh_fb_id(smk_fbank, i), v > 127u ? 127u : v);   /* (Mewcoder Mesh: the bank's Mesh ID) */
        fb_touch();
        continue;
#endif
        switch (FB_KIND(smk_fbank)) {
#if SMK_CEM
        case FB_RING:                                 /* RING (the last bank): 0 off (cem-filter-spec.md §5d) */
            if (i < 3u)
                smk_ring[i] = (int16_t)(v > 127u ? 127u : v);
            break;
#endif
        case 1:
#if SMK_UAC_IN_PROBE && !SMK_CEM
            if (VOC_TRK_AUDIO(&trk[i]) && voc_mode % VM_N == VM_SAW) {
                voc_cut = (uint8_t)(v > 127u ? 127u : v);   /* track 3 vocoding: its fader is CARRIER CUTOFF (the
                                                     * track's FILTER is off, fx.c) */
                break;
            }
#endif
            {   /* a dead zone in the middle (+-6, harmoniser-spec.md §13t; was +-3): a fader resting there is the filter
                 * off, not a step of it running */
                int32_t f = (int32_t)v - 64;
                trk[i].p[P_TFLT] = (int16_t)(f >= -6 && f <= 6 ? 0 : f);
            }
            break;
        case 2:
            pv = i == TRK_DRUM ? &song.g[G_DRREV] : &trk[i].p[P_REV];
            *pv = (int16_t)v;
            break;
        case 3:
            pv = i == TRK_DRUM ? &song.g[G_DRDLY] : &trk[i].p[P_DLY];
            *pv = (int16_t)v;
            break;
#ifdef SMK_HARM
        case 4:                                       /* E, HARM: PITCH (its dead zone, as the filter's), FEEDBACK,
                                                       * VOICE IN, WET / DRY (smk_harm.h) */
            if (i == 0u) {
                int32_t f = (int32_t)v - 64;
                hm_pitch = (int16_t)(f >= -3 && f <= 3 ? 0 : f);
            } else if (i == 1u) {
                hm_fb = (int16_t)(v > 127u ? 127u : v);
            } else if (i == 2u) {
                hm_send[0] = (uint8_t)(v > 127u ? 127u : v);
            } else {                                  /* (column 4: LANE RATE, 64 and up 22K: every lane's setting,
                                                       * §13x; WET / DRY is F's T1 column, §13p) */
                fb_lrate_set(v);
            }
            break;
        case 6:                                       /* G, LANE IN (§14): each lane's input (T1: VOICE IN) */
            if (i == 0u)
                hm_send[0] = (uint8_t)(v > 127u ? 127u : v);
            else
                hm_lin[i & 3u] = (int16_t)(v > 127u ? 127u : v);
            break;
        case 5:                                       /* F, MIX: each track's dry / harmony balance (T1: hm_wd) */
            if (i)
                hm_send[i & 3u] = (uint8_t)(v > 127u ? 127u : v);
            else
                hm_wd = (int16_t)(v > 127u ? 127u : v);
            break;
#endif
        default:
            pv = i == TRK_DRUM ? &song.g[G_DRLVL] : &trk[i].p[P_LEVEL];
            *pv = (int16_t)SMK_LAW(v > 127u ? 127u : v, i == TRK_DRUM);   /* (§13b's law) */
            break;
        }
        if (!SMK_HP_FADER(i, 0, 0))
            fb_touch();                               /* (the FADER BANK screen up: what the fader set is seen; the
                                                       * HARMONY page up: it stays, its header shows the value) */
        ui.force = 1;
    }
}

/* the wheels (stock: mux C address 4 = pitch, 5 = mod; the travel is short: raw ~445..640 pitch, ~474..629 mod on a
 * unit): smk_wheel.h, taught by HARDWARE CALIBRATION (wcal) or calibrating themselves; pitch BEND UP / DOWN semitones
 * (bend_up, bend_dn), mod 0..127, up = more (voice.c perf_*) */
static void smk_wheels(void)
{
    static smk_pw_t pw;
    static smk_mw_t mw;
    static uint8_t gen;
    if (fm1_in.frames < 300u)                     /* (the readings settle) */
        return;
    if (gen != wcal_gen) {                        /* a new calibration: start over with it */
        smk_pw_t zp = {0};
        smk_mw_t zm = {0};
        pw = zp;
        mw = zm;
        gen = wcal_gen;
    }
    if (daw_on) {                                 /* DAW mode: pitch bend +-8192 and the mod wheel to MIDI (ui_daw.c); the
                                                   * internal sounds bend (BEND UP / DOWN) with LOCAL ON only */
        int32_t b = smk_pw_bend(&pw, &wcal, fm1_in.wheel[0], fm1_ms, 2, 2), m = smk_mw_val(&mw, &wcal, fm1_in.wheel[1]);
        daw_wheels(b, m);
        perf_bend = daw_local ? (b > 0 ? b * (int32_t)bend_up : b * (int32_t)bend_dn) / 2 : 0;
        perf_modw = daw_local ? m : 0;
        return;
    }
    perf_bend = smk_pw_bend(&pw, &wcal, fm1_in.wheel[0], fm1_ms, bend_up, bend_dn);
    perf_modw = smk_mw_val(&mw, &wcal, fm1_in.wheel[1]);
}
#endif

UI_SMALL static void fm1_fault(const fm1_crash_t *c)
{
    char b[12];
    uint32_t t0;
    if (fm1_c1_on)                                      /* (2.8.3, X0X ed35a45) a crash beside the second core: one */
        fm1_cpu1_bar();                                 /* core until power-off (a misread on core 0 can't be caught) */
    fm1_audio_stop();
    lcd_fill(0, 0, 240, 240, RGB(160, 0, 0));
    draw_text_box(0, 8, 240, &FONT_S, BRAND_CRASH, C_WHITE, 1);
    hexs(b, c->vec);
    draw_text_box(10, 40, 220, &FONT_S, b, C_WHITE, 0);
    hexs(b, c->pc);
    draw_text_box(10, 60, 220, &FONT_S, b, C_WHITE, 0);
    hexs(b, c->emu);
    draw_text_box(10, 84, 220, &FONT_S, b, C_WHITE, 0);
    hexs(b, c->dbg);
    draw_text_box(10, 102, 220, &FONT_S, b, C_WHITE, 0);
    hexs(b, c->rets);
    draw_text_box(10, 120, 220, &FONT_S, b, C_WHITE, 0);
    hexs(b, c->sp);                                     /* (2.7.1) more to read on a photo of it: the stack, */
    draw_text_box(10, 144, 220, &FONT_S, b, C_WHITE, 0);
    {                                                   /* the second core (state 3 = running, how many late jobs) */
        char t[28];
        str_cpy(t, "C1 ", sizeof t);
        fmt_int(t + str_len(t), (int32_t)cpu1_state);
        str_cpy(t + str_len(t), " LATE ", 7);
        fmt_int(t + str_len(t), (int32_t)(cpu1_timeouts > 99u ? 99u : cpu1_timeouts));
        str_cpy(t + str_len(t), " BAD ", 6);           /* (2.8.3) jobs core 1 read wrong and refused (fm1_cpu1.h) */
        fmt_int(t + str_len(t), (int32_t)(fm1_c1_mb.bad > 99u ? 99u : fm1_c1_mb.bad));
        draw_text_box(10, 162, 220, &FONT_S, t, C_WHITE, 0);
    }
    t0 = fm1_ticks();
    while ((uint32_t)(fm1_ticks() - t0) < 10000u * 1000u * FM1_TICKS_PER_US)   /* (2.7.1: 10 s, time for a photo) */
        ;
    fm1_reboot();
}

/* power-on: three parts with their default sounds (TRK_DEF), the drum track, empty patterns */
UI_SMALL static void felucca_init(void)
{
    uint32_t i;
    for (i = 0; i < G_COUNT; i++)
        song.g[i] = GP[i].def;
    sine_ram_load();                          /* (SMK-37 vocoder build: the oscillators' sine in RAM, dsp.c) */
    fm6_init();                               /* every part's FM6 patch: the init voice */
    for (i = 0; i < NTRK; i++) {
        track_t *t = &trk[i];
        track_defaults(t);
        if (i < NPART) {
            set_engine_of(t, TRK_DEF[i][0]);
            apply_preset_to(t, TRK_DEF[i][1]);   /* with its sends */
            t->engine = t->eng_req;
        }
        track_defaults_steps(t);              /* the sequencers start empty */
    }
    TDRUM->p[P_E0] = DRUM_DEFAULT_KIT;        /* the 808 kit */
    song.sel = 0;
    song.master_q12 = 2048;
#if !SMK_MESH_BUILD                           /* (Mesh: its own working project, mesh_store_boot below) */
    autosave_resume();                        /* the project as it was left (project.c) */
#endif
    song.g[G_SYNC] = (int16_t)lights_sync;    /* a setting of the FM-1 (panel.c) */
    song.g[G_MIDI] = (int16_t)lights_mout;
    song.g[G_ROUTE] = (int16_t)lights_min;
    song.g[G_CH1] = midi_set[0], song.g[G_CH2] = midi_set[1], song.g[G_CH3] = midi_set[2];   /* (2.6: GLO > MIDI, */
    song.g[G_DRCH] = midi_set[3], song.g[G_CHOTH] = midi_set[4], song.g[G_BEND] = midi_set[5];
    song.g[G_FXCH] = midi_set[6];
    song.g[G_DRMAP] = midi_set[7];                   /* (2.7) GLO > MIDI 3: DR MAP */
    song.g[G_CLKOUT] = midi_set[9];                  /* (2.7) GLO > MIDI 3: CLK OUT */
    song.g[G_RMCH] = midi_set[8];                    /* (2.7) GLO > MIDI 3: REMOTE */
    song.g[G_FXFADE] = fxfade;                        /* (2.7.2) GLO > MASTER 2: the punch-in FX fade */                    /* (2.7) GLO > MIDI 3: FX CH */   /* settings of the FM-1) */
    layers_init();                            /* the panel's layer buttons for the keys (ui_layers.c) */
#if SMK_MESH_BUILD
    mesh_store_boot();                        /* Mewcoder Mesh: HOME, its settings, patches, working project (mesh_store.c) */
#endif
    go_home();
    ui.force = 1;
}

UI_SMALL static void fm1_main(void)
{
    int32_t knob = 512 * 16;
    uint32_t healthy_since;
    persist_boot();
#if FELUCCA_OTA
    if (flash_ok)
        ota_boot_cleanup();                             /* staging area left by an update */
#endif
    settings_init();
    lcd_init();
    sloop_splash();                                     /* the SLOOP logo (splash.c) */
    if (felucca_dbg.magic != DBG_MAGIC) {
        memset(&felucca_dbg, 0, sizeof felucca_dbg);
        felucca_dbg.magic = DBG_MAGIC;
    }
    felucca_dbg.boots++;
    felucca_dbg.max_us = 0;
    felucca_dbg.in_audio = 0;                       /* .noinit: a reset inside the audio ISR left it set, and
                                                       TIMER5 would treat every tick as nested (no USB poll) */
    felucca_dbg.prev_stage = felucca_dbg.stage;     /* a WDT reset leaves the last breadcrumb here */
    felucca_dbg.prev_page = felucca_dbg.page;
    felucca_dbg.prev_home = felucca_dbg.home;
    felucca_dbg.prev_frames = felucca_dbg.ui_frames;
    felucca_dbg.prev_rst = fm1_boot.p3_rst;
    fm1_input_init();
    fm1_adc_init();
#if BOARD_SMK37 && FELUCCA_FLASH
    if (flash_ok)                                   /* the factory key / pad velocity curves (USRTRIM, read only) */
        smk_trim_load(fm1_xip_ptr(SMK_TRIM_FLASH));
#endif
    panel_init();
    felucca_init();
    cpu1_boot();                                        /* the second core: at power-on, before the audio and the
                                                         * timers (X0X: started later it never reaches its entry);
                                                         * if it does not answer, SLOOP runs on one core (cpu1.c) */
    audio_init();
#if FELUCCA_CDC
    usb_cdc_on = usb_serial;                            /* menu USB SERIAL (persist_boot read it): before USB starts */
#if defined(FELUCCA_CDC_ON) && FELUCCA_CDC_ON
    usb_cdc_on = 1;                                     /* (bring-up builds: the console without the menu) */
#endif
#endif
#if FELUCCA_UAC && FELUCCA_UAC_48K
    usb_rate_mode = usb_rate;                           /* menu USB RATE (2.7 beta), the same way */
#if UAC6
    usb_layout_mode = (uint8_t)(ul_offered(usb_layout) ? usb_layout : UL_STEREO);   /* SMK-37: menu USB > USB LAYOUT,
                                                         * the same way (ui_menu.c: the layouts this build makes) */
    stem_rate_mode = (uint8_t)(!SMK_UAC_PROBE && usb_layout_mode != UL_STEREO ? stem_rate & 3u : 0u);   /* STEM RATE */
    stem_layout = usb_layout_mode;                      /* (fx.c: the channels it makes) */
#endif
#endif
    usb_start();
#if FELUCCA_UART
    uart_midi_init();
#endif
#if BOARD_SMK37
    smk_uart1_tx_init();                                /* TRS MIDI OUT (PORTC, IOMAP RMW: before TIMER5) */
#endif
    timer5_start();
    fm1_guard_lock_top();
    fm1_irq_enable_all();
    fm1_delay_ms(30);
    if ((fm1_in.buttons & FM1_OCT_BOTH) == FM1_OCT_BOTH) {
        panel_setup();                        /* OCT- + OCT+ held at power-on */
        settings_save();
    }
#if BOARD_SMK37
    splash_play();                                      /* the dancing cats until a key (splash.c) */
#else
    fm1_delay_ms(900);                                  /* (the logo stays a moment) */
#endif
    lcd_fill(0, 0, 240, 240, C_BLACK);

    healthy_since = fm1_ms;
    for (;;) {
        uint32_t m = fm1_ms;
#if BOARD_SMK37
        int cats;
#endif
        fm1_wdt_feed();
        usb_retry(fm1_ms);
#if UAC6 && !SMK_UAC_PROBE
        usb_replug_task(fm1_ms);                        /* SMK-37: USB LAYOUT, STEM RATE live */
#endif
        if ((uint32_t)(m - healthy_since) >= 30000u && bootguard.pending) {
            bootguard_clear(&bootguard);     /* 30 s of this boot, even if TIMER4 survived reset */
        }
        {
            int32_t b = fm1_adc_read(FM1_ADC_BATT);     /* battery: slow IIR */
            if (b > 0)
                song.batt_raw = song.batt_raw ? song.batt_raw + (b - song.batt_raw) / 32 : b;
        }
        {
            int32_t a = fm1_adc_read(FM1_ADC_MASTER);
            if (a >= 0) {
                uint32_t k10;
                knob += (a * 16 - knob) / 8;
                k10 = (uint32_t)(knob / 16);
                if (ed_master) {                               /* (2.7) the LIVE page's level, until the knob turns */
                    if (ed_master_k == 0xFFFFu)
                        ed_master_k = (uint16_t)k10;
                    if (k10 + 48u < ed_master_k || k10 > ed_master_k + 48u)
                        ed_master = 0;
                    else
                        k10 = (ed_master - 1u) * 1023u / 126u;
                }
#if BOARD_SMK37
                {   /* the volume knob is endless here, with no position to see: a turn shows MASTER and its level in
                     * the top bar */
                    static int32_t shown = -1;
                    if (shown >= 0 && a != shown && !smk_master_hold) {
                        uint32_t p = (uint32_t)a * 100u / 1023u;
                        char d[5] = {0}, *q = d;
                        if (p >= 100u)
                            *q++ = '1';
                        if (p >= 10u)
                            *q++ = (char)('0' + p / 10u % 10u);
                        *q++ = (char)('0' + p % 10u);
                        *q = '%';
                        ui_say("MASTER ", d);
                    }
                    shown = a;
                }
                song.master_q12 = smk_master_q12(k10, LIM_CLS);   /* (HOME menu > AUDIO > LIMITER: its knob law, fx.c; HARMONY: SOFT) */
#else
                song.master_q12 = (k10 * k10) >> 8;            /* 0 .. ~4096 */
#endif
            }
        }
        {   /* OCT- + OCT+ held 5 s, stopped: enter UBOOT with RAM intact (debug / update); a countdown
             * shows from 2 s, letting go cancels it. Not while playing: on the drum track these are the
             * ghost / hard modifiers, held for a long time */
            static uint32_t t0, shown;
            uint32_t both = (1u << panel.btn[B_OCTDN]) | (1u << panel.btn[B_OCTUP]);
            if ((fm1_in.buttons & both) != both || song.playing) {
                if (shown)
                    ui_say("UPDATE MODE ", "CANCELLED");
                shown = 0;
                t0 = fm1_ms;
            } else if (fm1_ms - t0 > 2000u && fm1_ms - t0 <= 5000u) {
                uint32_t left = (5000u - (fm1_ms - t0) + 999u) / 1000u;
                if (left != shown) {
                    char d[4] = {(char)('0' + left), '.', '.', 0};
                    ui_say("UPDATE MODE IN ", d);
                    shown = left;
                }
            } else if (fm1_ms - t0 > 5000u) {
                fm1_audio_stop();
#if FELUCCA_ARRANGER
                persist_flush_now();                    /* (live sections, song, project: RAM-only so far) */
#endif
                lcd_fill(0, 0, 240, 240, C_BLACK);
                draw_text_box(0, 110, 240, &FONT_S, "UBOOT", RGB(80, 120, 255), 1);
                usb_detach();
                fm1_delay_ms(30);
                bootguard.pending = 0;                  /* intentional reset: not a failed boot */
                fm1_enter_uboot();
            }
        }
#if FELUCCA_OTA
        ed_service();                                   /* web editor SysEx */
#if SMK_MESH_BUILD
        {   /* an editor frame (0x7D: ED_HDR0) that arrived after ed_service() looked stays for the next pass: taken by
             * ota_service() it was a lost request (the owner's unit, 2026-12-07: 3 % of PINGs, 6 % of DESCs unanswered
             * at random, the editor gave up on connect). An update frame always starts 0x00 (ota_unpack7: its first
             * decoded byte is 0, the frame's first byte its low 7 bits), never 0x7D. Mesh only: the FM-1 build as it is; recovery / splash unchanged */
            const uint8_t *fp;
            uint32_t fn;
            if (!ota_frame_get(&fp, &fn) || fn < 1u || fp[0] != ED_HDR0)
                ota_service();                          /* M-UPGRADE handshake */
        }
#else
        ota_service();                                  /* M-UPGRADE handshake */
#endif
        if (usb.ota_req) {                              /* M-UPGRADE upgrade command */
            usb.ota_req = 0;
            panic_req = (1u << NTRK) - 1u;               /* every track (bit per track) */
#if FELUCCA_ARRANGER
            persist_flush_now();                        /* an update ends in a reset: RAM-only work first */
#endif
            if (flash_ok)
                ota_session();                          /* returns only if nothing was committed */
            lcd_fill(0, 0, 240, 240, C_BLACK);
            ui.force = 1;
        }
#endif
        if (usb.uboot_req) {                            /* SysEx F0 22 24 35 7D F7 from the host */
            fm1_audio_stop();
#if FELUCCA_ARRANGER
            persist_flush_now();                    /* (live sections, song, project: RAM-only so far) */
#endif
            lcd_fill(0, 0, 240, 240, C_BLACK);
            draw_text_box(0, 110, 240, &FONT_S, "UBOOT (USB)", C_WHITE, 1);
            fm1_delay_ms(20);
            usb_detach();
            fm1_delay_ms(30);
            bootguard.pending = 0;
            fm1_enter_uboot();
        }
#if FELUCCA_CDC
        cdc_task();
#endif
        felucca_dbg.ui_frames++;
        felucca_dbg.page = ui.page;
        felucca_dbg.home = ui.home;
        felucca_dbg.stage = 1;
#if BOARD_SMK37
        cats = cats_service();                          /* ABOUT / the screensaver: the panel's handling paused */
        if (!cats)
#endif
        ui_input();
        felucca_dbg.stage = 2;
        ui_leds();
#if BOARD_SMK37
        if (!cats)
            smk_faders();
        smk_wheels();
        padled_flush();                                 /* the pads' colours, between LCD transfers */
        if (!cats)
#endif
        ui_draw();
        felucca_dbg.stage = 8;
        autosave_tick();                                /* the working project into flash, when quiet */
#if FELUCCA_ARRANGER
        sections_flush();                               /* live sections / the recorded song, when quiet */
#endif
        felucca_dbg.stage = 9;
        while (fm1_ms - m < 15u) {                               /* ~60 UI frames/s at most */
#if BOARD_SMK37
            if (!cats_on)
#endif
            ui_input();
#if BOARD_SMK37
            smk_wheels();                       /* (bends follow the wheel, not the screen) */
#endif
#if FELUCCA_OTA
            ed_service();                       /* editor replies without waiting for the next frame */
#endif
        }
    }
}

UI_SMALL void fm1_cstart(void)
{
    uint32_t *s, *d, p3, src, wdt, boot_mode;
    fm1_cpu1_halt();                            /* (2.8.3, X0X 20353c9) a second core left running by the reset would
                                                 * read the RAM cleared below (fm1_sys.h: registers only) */
    fm1_time_init();
    fm1_supplies_stock();                       /* (2.7) VDC14 1.60 V, SYSVDD 1.38 V, as M-VAVE's firmware: both cores
                                                 * read the flash and SRAM right on every unit (fm1_sys.h) */
    fm1_reset_reason();
    p3 = fm1_boot.p3_rst;
    src = fm1_boot.rst_src;
    wdt = fm1_boot.wdt_con;
    fm1_wdt_arm(0x0D);
    if ((p3 & 1u) && !(p3 & (4u | 0x40u)))
        bootguard_clear(&bootguard);           /* a power-on (not a watchdog or soft reset): no failed boot to count */
    boot_mode = bootguard_begin(&bootguard);
    if (boot_mode == BOOT_ROM) {
        fm1_enter_uboot();
    }
    fm1_irq_init();
    for (d = _bss_start; d < _bss_end; d++)
        *d = 0;
    for (d = _pool_start; d < _pool_end; d++)
        *d = 0;
    lowram_ok = lowram_test();                  /* .lowram proved and zeroed (app.ld) */
    stack_paint(_ustack_lo, _ustack_top);       /* the stacks painted below their live frames (console: stack_free) */
    stack_paint(_sstack_lo, _sstack_top);
    for (s = _data_load, d = _data_start; d < _data_end; s++, d++)
        *d = *s;
    for (s = _rt_load, d = _rt_start; d < _rt_end; s++, d++)
        *d = *s;                                /* flash driver code that must run from RAM */
    for (s = _c1_load, d = _c1_start; d < _c1_end; s++, d++)
        *d = *s;                                /* the second core's waiting loop (fm1_cpu1.h) */
#if RAM_HOT
    for (s = _rh_load, d = _rh_start; d < _rh_end; s++, d++)
        *d = *s;                                /* the vocoder build's hot code (fx.c RAMHOT: the tail) */
#endif
    fm1_mailbox_clear();
    fm1_guard_enable(FM1_GUARD_STACK | FM1_GUARD_WRITE | FM1_GUARD_BUS | FM1_GUARD_PC);
    fm1_boot.p3_rst = (uint8_t)p3;
    fm1_boot.rst_src = src;
    fm1_boot.wdt_con = (uint8_t)wdt;
#if FELUCCA_OTA
    if (boot_mode == BOOT_RECOVERY || recovery_key())
        recovery_main();
#else
    if (boot_mode == BOOT_RECOVERY) fm1_enter_uboot();
#endif
    fm1_main();
    for (;;)
        ;
}
