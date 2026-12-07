/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Felucca UI input: LEDs, knobs and buttons, the layers (ui_layers.c), holds, SEQ step entry, panel setup. */
#if SMK_VOC_LEAN
#define VP_SHOWN() vis_shown()                     /* the vocoder build: the vocoder page up (ui_vpage.c) */
#else
#define VP_SHOWN() 0
#endif
#if SMK_MESH_BUILD
#define MESH_PADS() mesh_pads_mask()               /* Mewcoder Mesh: the pads its pages take (mesh_ui.c) */
#else
#define MESH_PADS() 0
#endif
/* ----------------------------------------------------------- LEDs --- */
/* The LED picture is built off-line and copied one byte per column: clearing
 * and relighting would let the 10 kHz scan catch the dark gap and flicker. */
#if BOARD_SMK37
static uint8_t smk_fbank, smk_fbank_new;           /* FADER BANK: 0 level, 1 filter, 2 reverb, 3 delay, 4 the HARM sends
                                                     * (HARMONY on: ui_fbank.c FB_N) (main.c smk_faders) */
#ifdef SMK_HARM
/* (hm_rep_t0, hm_rep_held, hm_rep_shown: smk_harm.h) */
#endif
static uint8_t fb_pin;                             /* (2026-11-12, the owner: "a way to keep the fader ui toggled on")
                                                    * FADER BANK held ~0.6 s: the screen stays up (no time-out) until
                                                    * held again, or PATCH / KNOB BANK close it */
/* PICKUP (2026-11-12, the owner): after a bank change a fader acts only once it reaches what the bank holds (within
 * FB_HOT steps, or passing through it either way); main.c smk_faders. Each fader's place (0 .. 127) and the picked-up
 * ones (a bit each), for the screen (ui_fbank.c: a box each, an arrow while it waits) */
#define FB_HOT 3
static uint8_t smk_fpos[4], smk_flive;
#define SMK_FB_STATE 1                             /* (ui_fbank.c: these are here; a test of it alone declares its own) */
/* the banks: A .. D, and E (HARM) and F (SENDS) while HARMONY is on */
#if SMK_MESH_BUILD
#define FB_N 7u                                 /* (Mewcoder Mesh: A LEVELS .. G SWEEPS, mesh-ui-spec.md §6; ui_fbank.c) */
#elif SMK_UAC_IN_PROBE && SMK_HARM_BUILD && SMK_CEM
#define FB_N ((hm_on || hm_want) ? 8u : 5u)     /* (HARMONY: E HARM, F SENDS, G LANE IN; as asked, before the block takes it;
                                                 * RING the last: E, or H with HARMONY, cem-filter-spec.md §5d) */
#elif SMK_UAC_IN_PROBE && SMK_HARM_BUILD
#define FB_N ((hm_on || hm_want) ? 7u : 4u)     /* (HARMONY: E HARM, F SENDS, G LANE IN; as asked, before the block takes it) */
#elif SMK_CEM
#define FB_N 5u                                 /* (Mewcoder: E RING) */
#else
#define FB_N 4u
#endif
#if SMK_CEM
#define FB_RING 7u                              /* (what a bank is: RING whichever letter it has; the others their place) */
#endif
#if SMK_CEM && !SMK_MESH_BUILD
#define FB_KIND(b) ((b) % FB_N == FB_N - 1u ? FB_RING : (b) % FB_N)
#else
#define FB_KIND(b) ((b) % FB_N)
#endif
static uint8_t pad_steps;                          /* the pads on the PLAY layer: 0 DRUM KIT (the default), 1 STEPS;
                                                    * KNOB BANK + FADER BANK (smk_input.h, seq.c pad_drum); not kept */
/* SMK-37 Pro: one flag per id. Ids 0..18 are the button LEDs (smk_input.h), the note keys (no LEDs of
 * their own) take LED_KEY0 + k; ui_leds shows white keys F3..G5 on the 16 RGB pads. */
#define LED_BUF 64u
#define LED_KEY0 32u
#define LED_KEY(k) (LED_KEY0 + (k))
static void led_pos_init(void) {}
static void led_put(uint8_t *nl, uint32_t id, int on)
{
    if (id < LED_BUF && on)
        nl[id] = 1;
}
#else
#define LED_BUF FM1_NCOL
#define LED_KEY(k) (14u + (k))
static uint8_t led_pos[41];                        /* (col << 3) | row bit, 0xFF = none */

UI_SMALL static void led_pos_init(void)
{
    uint32_t id, p, r;
    for (id = 0; id < 41u; id++) {
        led_pos[id] = 0xFF;
        for (p = 0; p < FM1_NCOL; p++)
            for (r = 1; r < 5u; r++)
                if (FM1_KEYMAP[r][p] == (int8_t)id)
                    led_pos[id] = (uint8_t)((p << 3) | r);
    }
}

UI_SMALL static void led_put(uint8_t *nl, uint32_t id, int on)
{
    uint8_t q = led_pos[id];
    if (q != 0xFF && on)
        nl[q >> 3] |= (uint8_t)(1u << (q & 7u));
}
#endif

static const uint8_t FAM_BTN[FAM_COUNT] = {B_HOME, B_ENV, B_LFO, B_FX, B_SCL, B_EDIT, B_GLO, B_SAVE,
                                           B_ARP, B_SEQ, B_HOME};   /* button of each page family (TRACKS: HOME) */

UI_SMALL static uint32_t cur_fam(void) { return ui.home ? FAM_HOME : cur_page()->fam; }
UI_SMALL static uint32_t cur_btn(void)                      /* the button of the screen shown */
{
    if (!ui.home && cur_page()->scope == SC_SONG)
        return B_SAVE;
    if (!ui.home && cur_page()->scope == SC_DRUM)
        return B_SEQ;
    return FAM_BTN[cur_fam()];
}

/* PLAY flashes on every beat, as heard (the sound leaves ~9 ms after it is rendered) */
UI_SMALL static int play_led(void)
{
    uint32_t p = clk_pos, lat = HALF_FRAMES * 3u / 2u * (uint32_t)song.g[G_BPM];
    if (!song.playing)
        return 0;
    p = p >= lat ? p - lat : p + BEAT_U - lat;
    return p < BEAT_U / 4u;
}

/* the keys' lights: what the layer held does, else the keys down and the drum hits */
/* what sounds on track t, as keys: the drum hits (each lights its key a few frames) or, on a synth
 * track, the voices still held, mapped back through the keyboard (octave, scale, chords; by
 * @renebohne, PR #11). Shown at once with menu NOTES on, on every screen and layer (keys_notes_dim) */
UI_SMALL static uint32_t keys_sounding(const track_t *t)
{
    uint32_t i, m = 0;
    if (is_drum(t)) {
        for (i = 0; i < DRUM_LANES; i++)
            if (pad_lit[i])
                m |= 1u << key_of_white(i);
        return m;
    }
    for (i = 0; i < NVOICE; i++) {
        const voice_t *v = &t->v[i];
        if (v->active && v->gate && v->stage <= 2) {
            uint32_t k, note = v->note;
            for (k = 0; k < 27u; k++)
                if (kb_map(t, k) == note)
                    m |= 1u << k;
        }
    }
    if (t == TSEL)                                 /* + the notes just started, a few frames (pads_tick) */
        for (i = 0; i < 27u; i++)
            if (key_lit[i])
                m |= 1u << i;
    return m;
}

UI_SMALL static uint32_t scale_keys(uint32_t root_only)   /* SEL: the keys in the scale (or its roots only) */
{
    uint32_t i, m = 0, root = (uint32_t)trk[0].p[P_ROOT] % 12u, mask = SCALE_MASK[clamp(trk[0].p[P_SCALE], 0, NSCALES - 1)];
    for (i = 0; i < 27u; i++) {
        uint32_t d = (53u + i - root + 120u) % 12u;
        if ((mask >> d) & 1u && (!root_only || !d))
            m |= 1u << i;
    }
    return m;
}

UI_SMALL static uint32_t erase_lanes(const track_t *t)   /* EDIT erase, drum track: the sounds the pattern holds */
{
    uint32_t i, m = 0;
    if (is_drum(t))
        for (i = 0; i < trk_len(t); i++) {
            uint32_t l, d = dstep_mask(&t->dstep[i]);
            for (l = 0; d; l++, d >>= 1)
                if (d & 1u)
                    m |= 1u << key_of_white(l);
        }
    return m;
}

UI_SMALL static uint32_t keys_lit(void)
{
    uint32_t m = 0, i, blink = (fm1_ms / 125u) & 1u;
    track_t *t = TSEL;
    switch (ui.layer) {
    case LY_FX:
        return punch.req >= 0 ? 1u << punch_key_of_fx((uint32_t)punch.req) : 0u;
    case LY_STEP: {                                /* the steps that play; the playhead blinks */
        uint32_t len = trk_len(t);
        for (i = 0; i < 16u; i++) {
            uint32_t idx = ui.step_page * 16u + i, on;
            if (idx >= len)
                continue;
            on = is_drum(t) ? dstep_has(&t->dstep[idx], pen_lane) : step_on(&t->step[idx]);
            if (song.playing && idx == t->seq_idx)
                on = !on || blink;
            if (on)
                m |= 1u << key_of_white(i);
        }
        if (is_drum(t))
            m |= 1u << drum_black_key(pen_lane);       /* (2.7.1) the black key of the sound the steps are for */
        return m | fm1_in.notes;
    }
    case LY_SCALE:                                 /* the keys in the scale; the root blinks */
        if (lights_notes)                          /* NOTES: the scale goes dim (keys_notes_dim), what sounds lit */
            return (blink ? scale_keys(1) : 0u) | keys_sounding(t) | fm1_in.notes;
        return scale_keys(0) & ~(blink ? 0u : scale_keys(1));
    case LY_MIX:                                   /* tracks heard: 1..4; soloed: 5..8; a fill: 9, armed / on: 10; tap: the beat */
        for (i = 0; i < (SMK_MESH_BUILD ? 3u : 4u); i++) {   /* (Mesh: no drum track) */
            if (!trk_silent(&trk[i]))
                m |= 1u << key_of_white(i);
            if ((song.solo >> i) & 1u)
                m |= 1u << key_of_white(4u + i);
        }
        if (fill_now)
            m |= 1u << key_of_white(8);
        if (fill_arm || fill_bar_on)
            m |= 1u << key_of_white(9);
        if (play_led())
            m |= 1u << key_of_white(15);
        return m;
    case LY_ERASE:                                 /* the sounds the pattern holds (NOTES: dim, the hits lit) */
        return (lights_notes ? 0u : erase_lanes(t)) | fm1_in.notes | (lights_notes ? keys_sounding(t) : 0u);
    default:                                       /* playing, ARP roll, SAVE song, every page and the menu */
        break;
    }
    if (kb_grid) {                                 /* the DRUMS grid page: the sound's steps of this page */
        uint32_t len = trk_len(TDRUM), b0 = drum_cursor / 16u * 16u;
        for (i = 0; i < 16u; i++) {
            uint32_t idx = b0 + i, on;
            if (idx >= len)
                continue;
            on = dstep_has(&TDRUM->dstep[idx], drum_lane);
            if (song.playing && idx == TDRUM->seq_idx)
                on = !on || blink;
            if (on)
                m |= 1u << key_of_white(i);
        }
        return m | fm1_in.notes | 1u << drum_black_key(drum_lane);   /* (2.7.1) its sound's black key */
    }
    m = fm1_in.notes;
    if (is_drum(t) || lights_notes)                /* the drum track: each hit lights its key; NOTES: the synths too */
        m |= keys_sounding(t);
#if BOARD_SMK37
    if (song.playing && ui.layer == LY_PLAY)       /* the pads: the playhead runs over the pattern */
        m |= 1u << key_of_white(t->seq_idx % 16u);
#endif
    return m;
}

/* menu NOTES, on the layers whose keys are tiles (FX effects, SEQ steps, GLO mute / solo): what
 * sounds glows dimly under the tiles, which keep their full light. SEL (the scale) and EDIT on the
 * drum track (the sounds of the pattern): those glow, and what sounds is lit (keys_lit) */
UI_SMALL static uint32_t keys_notes_dim(void)
{
    if (!lights_notes)
        return 0u;
    switch (ui.layer) {
    case LY_FX:
    case LY_STEP:
    case LY_MIX:
        return keys_sounding(TSEL);
    case LY_SCALE:
        return scale_keys(0);
    case LY_ERASE:
        return erase_lanes(TSEL);
    default:
        return 0u;
    }
}

/* the keys' landmarks, dim: the first key of each row of the 4 x 4 grid on screen (white keys
 * 1, 5, 9, 13) while a layer is held, and on the drum track (its 16 sounds, 4 x 4 as on KIT) */
UI_SMALL static uint32_t keys_guide(void)
{
#if BOARD_SMK37
    if (ui.layer == LY_PLAY) {                     /* the pads, playing: the selected track's steps glow (this page or,
                                                    * playing, the playhead's), as a groovebox shows its pattern */
        track_t *t = TSEL;
        uint32_t len = trk_len(t), b0 = (song.playing ? t->seq_idx / 16u : ui.step_page) * 16u, m = 0, i, on;
        for (i = 0; i < 16u; i++) {
            if (b0 + i >= len)
                continue;
            on = is_drum(t) ? dstep_mask(&t->dstep[b0 + i]) != 0u : step_on(&t->step[b0 + i]);
            if (on)
                m |= 1u << key_of_white(i);
        }
        return m;
    }
#endif
    if (ui.layer == LY_PLAY && !is_drum(TSEL))
        return 0u;
    return 1u << key_of_white(0) | 1u << key_of_white(4) | 1u << key_of_white(8) | 1u << key_of_white(12);
}

/* the keys the backlight lights (menu KEYS): the Cs, every white key, or every key; bit k = key k (0 = F3) */
UI_SMALL static uint32_t lights_keys_mask(void)
{
    uint32_t k, m = 0;
    if (!lights_lvl || !lights_keys)
        return 0u;
    for (k = 0; k < 27u; k++) {
        uint32_t pc = (53u + k) % 12u;             /* key 0 = F3 (53) */
        if (lights_keys == KEYS_ALL || (lights_keys == KEYS_C ? pc == 0u : ((0xAB5u >> pc) & 1u) != 0u))   /* 0xAB5: C D E F G A B */
            m |= 1u << k;
    }
    return m;
}

UI_SMALL static void ui_leds(void)
{
    uint8_t nl[LED_BUF] = {0}, dl[LED_BUF] = {0}, bl[LED_BUF] = {0};
    uint32_t k, c, keys, guide, back;
    static uint8_t ready;
    if (!ready) {
        led_pos_init();
        ready = 1;
    }
#if BOARD_SMK37
    if (daw_on) {                                  /* DAW mode: the buttons and pads as the map (ui_daw.c) */
        daw_leds();
        return;
    }
    smk_pad_daw = 0;
#endif
    led_put(nl, panel.btn[ui.layer != LY_PLAY ? LAYER_BTN[ui.layer] : cur_btn()],
            ly_lock == LY_PLAY || ((fm1_ms / 300u) & 1u) != 0u || (fm1_in.buttons & ly_bit[ly_lock % LY_COUNT]) != 0u);   /* locked: blinks */
    led_put(nl, panel.btn[B_PLAY], play_led() || (song.playing && !song.rec && ft_on) ||
                                      (ci_on && ci_u % BEAT_U < BEAT_U / 4u));   /* (the count-in's beats) */
    led_put(nl, panel.btn[B_REC], song.rec != 0u || ft_on || (rec_wait && ((fm1_ms / 125u) & 1u)) ||
                                     (ui.hold_kind == 1u && ((fm1_ms / 60u) & 1u)));   /* blinks: armed; fast: clearing */
    if (ui.layer == LY_FX) {                       /* FX: OCT- / OCT+ lit while REV / ECHO THROW (2.6) */
        led_put(nl, panel.btn[B_OCTDN], ((thr_req | thr_ed) & 1u) != 0u);
        led_put(nl, panel.btn[B_OCTUP], ((thr_req | thr_ed) & 2u) != 0u);
    } else if (is_drum(TSEL)) {                    /* the drum track: OCT- / OCT+ lit while ghost / hard */
        led_put(nl, panel.btn[B_OCTDN], (fm1_in.buttons & dyn_bit[0]) != 0u);
        led_put(nl, panel.btn[B_OCTUP], (fm1_in.buttons & dyn_bit[1]) != 0u);
    } else {
        led_put(nl, panel.btn[B_OCTDN], song.octave < 0);
        led_put(nl, panel.btn[B_OCTUP], song.octave > 0);
    }
    keys = keys_lit();
    guide = (keys_guide() | keys_notes_dim()) & ~keys;
    back = lights_keys_mask() & ~keys & ~guide;
    for (k = 0; k < 27u; k++) {
        led_put(nl, LED_KEY(k), (int)((keys >> k) & 1u));
        led_put(dl, LED_KEY(k), (int)((guide >> k) & 1u));
        led_put(bl, LED_KEY(k), (int)((back >> k) & 1u));
    }
    if (lights_lvl)                                /* menu LIGHTS: every button glows, the lit ones stay full */
        for (k = 0; k < NB; k++)
            led_put(bl, panel.btn[k], 1);
#if BOARD_SMK37
    for (c = 0; c < SMK_NLED; c++)                 /* the buttons: on / off (no dim layers) */
        fm1_led[c] = nl[c];
    smk_pad_piano = ui.layer == LY_SCALE;          /* SCALE held: the pads are a little piano (smk_input.h) */
    fm1_led[SMK_BTN_FADER_BANK] = fb_shown() || ly_lock == LY_FX;   /* FADER BANK lit while its screen is up, or while
                                                    * it holds the FX layer open */
#ifdef SMK_HARM
    if (hm_on && (TSEL == &trk[0] || (VP_SHOWN() && vis_pg)))
        fm1_led[panel.btn[B_LFO]] = hm_rep_shown();   /* NOTE REPEAT: REPEAT held (steady) or latched (flashing); on
                                                     * the HARMONY page whatever track is selected */
#endif
    fm1_led[SMK_BTN_KNOB_BANK] = pick_pin || (int32_t)(fm1_ms - pick_k4_until) < 0;   /* KNOB BANK: picker pinned, PRESETS turning */
    smk_pad_pick = (uint16_t)(pick_shown() || VP_SHOWN() ? 0xFFFFu : MESH_PADS());   /* (these pads: no notes) */
    smk_pad_grid = (uint8_t)padgrid_on();          /* (steps and tiles: reading order) */
    if (ui.layer != LY_FX)
        pg2_on = 0, pg2_hold = 0;                  /* (page 2 closes with the punch page) */
    smk_pad_pfx = (uint8_t)(ui.layer == LY_FX && (tp_page_ui() || pg2_on));   /* (the stem punch-in page, page 2: the
                                                    * pads their own) */
    smk_pad_drums = (uint8_t)(!pad_steps && ui.layer == LY_PLAY && !smk_pad_grid && !VP_SHOWN() && !SMK_MESH_BUILD);   /* the pads: DRUM KIT or STEPS
                                                    * (Mesh: no drums; the pads play the keys) */
    smk_pad_steps = (uint8_t)(pad_steps && ui.layer == LY_PLAY && !smk_pad_grid && !VP_SHOWN());
    if (!is_drum(TSEL) && TSEL->p[P_AMODE])        /* ARP lit while the selected track's arpeggiator runs */
        fm1_led[panel.btn[B_ARP]] = 1;
    if ((int32_t)(fm1_ms - bled_hold_until) < 0)   /* (console bled: only that LED) */
        for (c = 0; c < SMK_NLED; c++)
            fm1_led[c] = c == bled_id;
    if ((int32_t)(fm1_ms - padled_hold_until) >= 0) {   /* the pads. Off is off: no glow layers */
        static const uint8_t PAL[NTRK][3] = {{40, 124, 255}, {30, 204, 112}, {255, 198, 24}, {255, 98, 26}};   /* the screen's track colours (TE_COL) */
        const uint8_t *col = PAL[song.sel % NTRK];
        if (pick_shown())
            pick_leds();
        else
#if SMK_MESH_BUILD
        if (MESH_PADS())
            mesh_leds();
        else
#endif
#if SMK_VOC_LEAN
        if (vis_shown())
            vp_leds();
        else
#endif
        if (ui.layer == LY_SCALE) {                /* white and black keys lit white, the scale green, its root brighter */
            uint32_t sk = scale_keys(0), rk = scale_keys(1);
            for (c = 0; c < 16u; c++) {
                int32_t n = SMK_PIANO_NOTE[c];
                if (n < 0)
                    padled_set(c, 0, 0, 0);
                else if ((fm1_in.notes >> n) & 1u)
                    padled_set(c, 90, 90, 90);
                else if ((rk >> n) & 1u)
                    padled_set(c, 0, 90, 0);
                else if ((sk >> n) & 1u)
                    padled_set(c, 0, 30, 0);
                else
                    padled_set(c, 6, 6, 6);
            }
#if SMK_MESH_BUILD
        } else if (mesh_punch_leds()) {            /* (Mesh: the punch pages' lights, its palette) */
#endif
        } else if (ui.layer == LY_FX && pg2_on) {  /* page 2: the stems punched, BEAT REPEAT, the knobs' track, MUTE */
            for (c = 0; c < NTRK; c++) {
                if (SMK_MESH_BUILD && c == TRK_DRUM) {   /* (Mesh: no drum track: its four pads dark) */
                    padled_set(c, 0, 0, 0), padled_set(4u + c, 0, 0, 0);
                    padled_set(8u + c, 0, 0, 0), padled_set(12u + c, 0, 0, 0);
                    continue;
                }
                const uint8_t *p = PAL[c];
                int on = (br_on >> c) & 1u, run = on && br_ready && br[c].phase;
                int pulse = on && br_ready && (uint32_t)(fm1_ms - br[c].pulse_ms) < 70u;
                if ((tp_sel >> c) & 1u)
                    padled_set(c, p[0], p[1], p[2]);
                else
                    padled_set(c, (uint8_t)(p[0] >> 3), (uint8_t)(p[1] >> 3), (uint8_t)(p[2] >> 3));
                if (run)                           /* (repeating: bright white) */
                    padled_set(4u + c, 200, 200, 200);
                else if (pulse)                    /* (an INTERVAL: a short dim white) */
                    padled_set(4u + c, 60, 60, 60);
                else if (on)
                    padled_set(4u + c, p[0], p[1], p[2]);
                else
                    padled_set(4u + c, (uint8_t)(p[0] >> 3), (uint8_t)(p[1] >> 3), (uint8_t)(p[2] >> 3));
                if (c == br_ksel)
                    padled_set(8u + c, p[0], p[1], p[2]);
                else
                    padled_set(8u + c, 6, 6, 6);
                if ((br_mute >> c) & 1u)
                    padled_set(12u + c, 110, 0, 0);
                else
                    padled_set(12u + c, 6, 6, 6);
            }
        } else if (ui.layer == LY_FX && tp_page_ui()) {   /* the stem punch-in page: each pad dim in its kind's colour,
                                                    * the one playing white (as the tiles) */
            for (c = 0; c < 16u; c++) {
                const uint8_t *k;
                if (c >= TP_PAGE_N) {                  /* row 4: the sequencer effects, yellow; held white */
                    k = TP_KIND_RGB[TPK_SEQ];
                    if ((sq_held >> (c - TP_PAGE_N)) & 1u)
                        padled_set(c, 200, 200, 200);
                    else
                        padled_set(c, (uint8_t)(k[0] * 3u >> 3), (uint8_t)(k[1] * 3u >> 3), (uint8_t)(k[2] * 3u >> 3));
                    continue;
                }
                k = TP_KIND_RGB[TP_PAGE_K[c]];
                if (punch.req == (int8_t)TP_PAGE[c])
                    padled_set(c, 200, 200, 200);
                else
                    padled_set(c, (uint8_t)(k[0] * 3u >> 3), (uint8_t)(k[1] * 3u >> 3), (uint8_t)(k[2] * 3u >> 3));
            }
        } else if (ui.layer == LY_SONG) {          /* SAVE held: slots A..D used green, free white; store armed red */
            uint32_t ready = arrangement_ready();
            for (c = 0; c < 16u; c++) {
                uint32_t p = SMK_PAD_OF_KEY(c), i = c & 3u, used = (ready >> i) & 1u;
                if (c < 8u) {
                    int playing = c < 4u && live_sec == (int8_t)i && !arrangement_clock.running;
                    if (c >= 4u && sec_armed == i + 1u)
                        padled_set(p, 90, 0, 0);
                    else if (used)
                        padled_set(p, 0, playing ? 110 : 40, 0);
                    else
                        padled_set(p, 18, 18, 18);
                } else if (c == 12u) {
                    padled_set(p, 0, arrangement_enabled ? 70 : 15, arrangement_enabled ? 70 : 15);   /* loop / song */
                } else if (c == 13u) {
                    padled_set(p, srec ? 90 : 15, 0, 0);                                            /* SONG REC */
                } else if (c == 15u) {
                    padled_set(p, 18, 18, 18);                                                      /* song screen */
                } else {
                    padled_set(p, 0, 0, 0);
                }
            }
        } else if (smk_pad_steps) {                /* STEPS: the page's steps, empty dim white, set in the track's colour
                                                    * (drums: the sound a tap sets, pen_lane; other sounds there dimmer),
                                                    * the playhead bright white (past the track's length: dark) */
            track_t *t = TSEL;
            uint32_t len = trk_len(t), b0, head = song.playing ? t->seq_idx : 0xFFFFu;
            if (ui.step_page * 16u >= len)
                ui.step_page = 0;                  /* (a shorter track selected: its first page) */
            b0 = ui.step_page * 16u;
            for (c = 0; c < 16u; c++) {
                uint32_t idx = b0 + c;
                if (idx >= len)
                    padled_set(c, 0, 0, 0);
                else if (idx == head)
                    padled_set(c, 200, 200, 200);
                else if (is_drum(t) ? dstep_has(&t->dstep[idx], pen_lane) : step_on(&t->step[idx]))
                    padled_set(c, col[0], col[1], col[2]);
                else if (is_drum(t) && dstep_mask(&t->dstep[idx]))
                    padled_set(c, (uint8_t)(col[0] * 3u >> 3), (uint8_t)(col[1] * 3u >> 3), (uint8_t)(col[2] * 3u >> 3));
                else
                    padled_set(c, 40, 40, 40);
            }
        } else if (smk_pad_drums) {                /* DRUM KIT: a pad a sound (pad c = white key c = drum sound c), never
                                                    * dark. The drum track selected: each pad dim in its sound's stem group
                                                    * colour (drums.c DRUM_GROUP_DEF: KICK red, SNARE white, HATS cyan,
                                                    * PERC violet), bright while it sounds or is held. A synth track
                                                    * selected: the pads dim in its colour (it follows SELECT at once), a
                                                    * drum hit or a held pad bright in its group's. Either way the synth
                                                    * tracks' notes flash in their own colours (a note on the pad of its
                                                    * white key; the selected track's on top) */
            static const uint8_t GRP[DG_N][3] = {{255, 40, 30}, {200, 200, 200}, {40, 200, 255}, {190, 60, 255}};
            const uint8_t *sc = PAL[song.sel % NTRK];
            uint32_t snd[NTRK], k, dsel = is_drum(TSEL);
            for (k = 0; k < NTRK; k++)
                snd[k] = keys_sounding(&trk[k]);
            for (c = 0; c < 16u; c++) {
                uint32_t kb = 1u << key_of_white(c);
                const uint8_t *gc = GRP[DRUM_GROUP_DEF[c % DRUM_LANES] % DG_N], *fc = 0, *bc = dsel ? gc : sc;
                if (((pad_drum_on >> c) & 1u) || (snd[TRK_DRUM] & kb && (dsel || !(snd[song.sel % NTRK] & kb))))
                    fc = gc;                       /* (a synth track selected: its note on top of a drum hit) */
                else if (snd[song.sel % NTRK] & kb)
                    fc = sc;
                else
                    for (k = 0; k < NPART && !fc; k++)
                        if (snd[k] & kb)
                            fc = PAL[k];
                if (fc)
                    padled_set(SMK_PAD_OF_WHITE(c), fc[0], fc[1], fc[2]);
                else
                    padled_set(SMK_PAD_OF_WHITE(c), (uint8_t)(bc[0] * 3u >> 3), (uint8_t)(bc[1] * 3u >> 3), (uint8_t)(bc[2] * 3u >> 3));
            }
        } else {                                   /* the track's colour: lit bright; playing, its steps normal */
            if (ui.layer == LY_PLAY && !kb_grid) { /* playing: the steps in reading order, the notes low at the bottom */
                uint32_t nt = fm1_in.notes | (is_drum(TSEL) || lights_notes ? keys_sounding(TSEL) : 0u), g = keys_guide();
                uint32_t head = song.playing ? TSEL->seq_idx % 16u : 16u, sh;
                if (is_drum(TSEL))                 /* outer-key drums: no pad light */
                    for (c = 0; c < 16u; c++)
                        if ((int32_t)(fm1_ms - ext_quiet[c]) < 0)
                            nt &= ~(1u << key_of_white(c));
                for (c = 0; c < 16u; c++) {        /* c: pad = step */
                    sh = c == head || (nt >> key_of_white(SMK_WHITE_OF_PAD(c))) & 1u ? 1u : (g >> key_of_white(c)) & 1u ? 3u : 8u;
                    padled_set(c, (uint8_t)(col[0] >> sh), (uint8_t)(col[1] >> sh), (uint8_t)(col[2] >> sh));
                }
            } else
            for (c = 0; c < 16u; c++) {
                uint32_t id = LED_KEY(key_of_white(c)), sh = nl[id] ? 1u : (ui.layer == LY_PLAY && dl[id]) ? 3u : 0u;
                if (sh)
                    padled_set(SMK_PAD_OF_KEY(c), (uint8_t)(col[0] >> sh), (uint8_t)(col[1] >> sh), (uint8_t)(col[2] >> sh));
                else
                    padled_set(SMK_PAD_OF_KEY(c), 0, 0, 0);
            }
        }
    }
#else
    for (c = 0; c < FM1_NCOL; c++) {
        fm1_led[c] = nl[c];
        fm1_led_dim[c] = dl[c];
        fm1_led_bg[c] = (uint8_t)(bl[c] & ~nl[c]);
    }
    fm1_led_bg_ns = LIGHTS_NS[lights_lvl % LIGHTS_N];
#endif
}

/* ---------------------------------------------------------- input --- */
/* Knob acceleration (2.7), after JIANT FM by juanjiant-bit (github.com/juanjiant-bit/JIANT, GPL-3.0, its
 * ui_input.c accel, #52): a slow turn is fine tuning, one value a detent; the faster the turn the wider the sweep,
 * progressively: the speed is the time per detent, ACC_RATE / ms -> 40 ms x2, 27 ms x3, 20 ms x4, 10 ms x8, 5 ms x16,
 * capped by the range (x2 up to 32 values, x4 up to 64, x8 up to 100, x16 above). Only the longer of this read's and
 * the previous read's time counts, and only while the turn goes on in one direction (both under ACC_GAP ms): a slow
 * turn, the first two detents of a turn, a single quick detent and a reversal are one value a detent, so turning back
 * to correct never jumps. Ranges of 16 values or fewer, and lists of names (callers pass 0), never accelerate.
 * MENU > SCREEN > KNOB ACCEL OFF: one value a detent everywhere. (Before 2.7: x3 or x6 at once past 60 ms a detent.)
 * ui.enc_t[role]: bits 0..23 the ms of its last read, bit 24 its direction (+1), 25..31 its ms per detent (127 slow) */
#if SMK_MESH_BUILD                       /* Mesh: more sensitive ("lots and lots of turning" for CUTOFF, SWEEP: the owner,
                                          * 2026-12-07): fast from 100 ms a detent, 200 / ms -> 40 ms x5, 20 ms x10, 12 ms
                                          * x16; a slow turn still one value a detent (mesh-ui-spec.md §2a) */
#define ACC_GAP 100u
#define ACC_RATE 200u
#else
#define ACC_GAP 60u
#define ACC_RATE 80u
#endif
UI_SMALL static int32_t accel(uint32_t role, int32_t s, int32_t range)
{
    uint32_t now = fm1_ms & 0xFFFFFFu, st = ui.enc_t[role], up = s > 0, pi = st >> 25, a, i, m = 1;
    if (knob_accel_off || range <= 16 || !s)
        return s;
    a = (uint32_t)(s < 0 ? -s : s);
    i = ((now - st) & 0xFFFFFFu) / a;                   /* ms per detent of this read */
    if (!st || ((st >> 24) & 1u) != up || i >= ACC_GAP)
        i = 127u;                                       /* a new turn, or reversed */
    else if (pi < ACC_GAP) {
        m = ACC_RATE / (i > pi ? i : pi ? pi : 1u);
        a = range > 100 ? 16u : range > 64 ? 8u : range > 32 ? 4u : 2u;   /* (the cap) */
        m = m < 1u ? 1u : m > a ? a : m;
    }
    ui.enc_t[role] = now | up << 24 | (i ? i : 1u) << 25;
    return s * (int32_t)m;
}

/* TRACKS page: KNOB 1 SWING (the groove of every track, MPC 50..75 %), 2 LEVEL (0 = mute; the drum
 * track: GLO > DRUMS LEVEL), 3 LEN of its pattern, 4 PAN. A track muted with MUTE (GLO + key, the
 * editor): the first turn of KNOB 2 unmutes it */
UI_SMALL static void tracks_edit(uint32_t slot, int32_t steps)
{
    track_t *t = TSEL;
    int16_t *vp;
    const param_desc_t *d;
    switch (slot) {
    case 0:
        vp = &song.g[G_SWING];
        d = &GP[G_SWING];
        break;
    case 1:
        if (t->p[P_MUTE]) {
            t->p[P_MUTE] = 0;
            return;
        }
        vp = is_drum(t) ? &song.g[G_DRLVL] : &t->p[P_LEVEL];
        d = is_drum(t) ? &GP[G_DRLVL] : &TP[P_LEVEL];
        break;
    case 2:
        vp = &t->p[P_SLEN];
        d = &TP[P_SLEN];
        break;
    default:
        vp = &t->p[P_PAN];
        d = &TP[P_PAN];
        break;
    }
    *vp = (int16_t)clamp(*vp + accel(EN_K1 + slot, steps, d->names ? 0 : d->max - d->min), d->min, d->max);
    if (!is_drum(t) && (vp == &t->p[P_LEVEL] || vp == &t->p[P_PAN]))
        ml_knob(t, vp == &t->p[P_LEVEL] ? P_LEVEL : P_PAN);   /* MIDI LEARN: LEVEL, PAN (2.6) */
}

/* (2.7.2) NOTES: one undo per note edited (its pitch, length, force: EDIT + OCT- brings them back) */
UI_SMALL static void note_mark(void)
{
    static uint32_t sess, at = 0xFFFFu;
    uint32_t here = ui.cursor | (uint32_t)song.sel << 8;
    if (here != at || !undo.valid || undo.undone || undo.sess != sess) {
        sess = (undo_sess += 4u) | 3u;
        at = here;
    }
    undo_mark(TSEL, sess);
}
UI_SMALL static int on_notes_page(void)
{
    return !ui.home && song.seq_mode && cur_page()->scope == SC_STEP && !is_drum(TSEL);
}
/* the note's sheet (OCT+ held): KNOB 1 the row, KNOB 2 its value (MOVE: a step a detent); OCT+ acts (SLIDE on / off,
 * COPY: just after it, then MOVE moves the copy; DELETE), OCT- closes */
UI_SMALL static void note_sheet_knob(uint32_t slot, int32_t steps)
{
    track_t *t = TSEL;
    step_t *st = &t->step[ui.cursor];
    uint32_t row = ui.sheet - 1u;
    if (slot == 0u) {
        ui.sheet = (uint8_t)(1 + clamp((int32_t)row + steps, 0, 5));
        ui.sheet_last = (uint8_t)(ui.sheet - 1u);          /* (2.8.1) reopen on this row next time */
        return;
    }
    if (slot != 1u)
        return;
    note_mark();
    switch (row) {
    case 0:
        st->flags = (uint8_t)(steps > 0 ? st->flags | SF_SLIDE : st->flags & ~SF_SLIDE);
        break;
    case 1:
        t->micro[ui.cursor] = (int8_t)clamp(t->micro[ui.cursor] + steps, MICRO_MIN, MICRO_MAX);
        break;
    case 2:
        step_fill_set(t, ui.cursor, (uint32_t)clamp((int32_t)step_fill(t, ui.cursor) % 3 + (steps > 0 ? 1 : -1), 0, 2));
        break;
    case 3: {
        int32_t n = steps;
        while (n) {
            int32_t to = note_shift(t, ui.cursor, n, 0), k = ui.note_k;
            if (to < 0) {
                ui_message(step_on(st) ? "NO ROOM" : "NO NOTE");
                break;
            }
            cursor_set(to);
            ui.note_k = (uint8_t)k;
            n += n > 0 ? -1 : 1;
        }
        break;
    }
    default:
        break;
    }
    sync_reload = 1;
}
UI_SMALL static void note_sheet_do(void)               /* OCT+ tapped in the sheet */
{
    track_t *t = TSEL;
    uint32_t row = ui.sheet - 1u;
    note_mark();
    if (row == 0u) {
        t->step[ui.cursor].flags ^= SF_SLIDE;
    } else if (row == 4u) {
        int32_t to = note_shift(t, ui.cursor, 1, 1), k = ui.note_k;
        if (to < 0) {
            ui_message(step_on(&t->step[ui.cursor]) ? "NO ROOM" : "NO NOTE");
            return;
        }
        cursor_set(to);
        ui.note_k = (uint8_t)k;
        ui.sheet = 4;                                     /* (MOVE: KNOB 2 moves the copy) */
        ui_message("COPIED");
    } else if (row == 5u) {
        note_del(t, ui.cursor, ui.note_k);
        cursor_fix();
        ui.sheet = 0;
        ui_message("NOTE DELETED");
    }
    sync_reload = 1;
}
/* the NOTES page's knobs (SEQ > NOTES, synth tracks; the drum track has its grid) */
UI_SMALL static void step_edit(uint32_t slot, int32_t steps)
{
    track_t *t = TSEL;
    step_t *st = &t->step[ui.cursor];
    uint32_t k = ui.note_k;
    if (is_drum(t))
        return;
    if (ui.sheet) {
        note_sheet_knob(slot, steps);
        return;
    }
    switch (slot) {
    case 0:                                               /* NOTE: the notes, a chord's one by one, and the empty steps */
        for (; steps > 0; steps--)
            note_walk(1);
        for (; steps < 0; steps++)
            note_walk(-1);
        break;
    case 1:                                               /* PITCH: the note's; an empty step gets your last note */
        note_mark();
        if (!step_on(st)) {
            memset(st, 0, sizeof *st);
            st->note[0] = last_note;
            st->n = 1;
            st->time = ST_NOTE;
            ui.note_k = 0;
            break;
        }
        st->note[k] = (uint8_t)clamp(st->note[k] + steps, 1, 127);
        st->flags &= (uint8_t)~SF_CONT(k);               /* (2.7: a new pitch starts here, not held over from before) */
        last_note = st->note[k];
        break;
    case 2:                                               /* LEN: the note and the TIEs after it (2.6: ui.c note_set_len) */
        if (step_on(st)) {
            uint32_t was = note_span(t, ui.cursor), n;   /* (2.8.3: under later notes too, POLY) */
            note_mark();
            fm1_irq_off();
            n = note_span_set(t, ui.cursor, (uint32_t)clamp((int32_t)was + steps, 1, NSTEP));
            fm1_irq_on();
            if (steps > 0 && n == was)
                ui_message(ui.cursor + n >= (uint32_t)clamp(t->p[P_SLEN], 1, NSTEP) ? "END OF PATTERN"
                           : span_why == 2u ? "MONO: SET VOICE POLY" : span_why == 1u ? "STEP FULL: 4 NOTES" : "NOTE AHEAD");
        }
        break;
    default:                                              /* FORCE: GHOST SOFT NORM HARD, ACC (the step's accent) */
        if (step_on(st)) {
            note_mark();
            note_force_set(st, k, (uint32_t)clamp((int32_t)note_force(st, k) + (steps > 0 ? 1 : -1), 0, 4));
        }
        break;
    }
}

/* a new project: every track empty, the default sounds, 90 BPM (TOOLS > NEW) */
UI_SMALL static void project_new(void)
{
    uint32_t i;
    transport_req = 2;
    panic_req = (1u << NTRK) - 1u;
    for (i = 0; i < NTRK; i++) {
        track_t *t = &trk[i];
        undo_mark(t, (undo_sess += 4u) | 3u);
        fm1_irq_off();
        if (i < NPART)
            sound_change(t);                            /* (2.6: what sounds fades out with its own sound) */
        track_defaults(t);
        if (i < NPART) {
            set_engine_of(t, TRK_DEF[i][0]);
            apply_preset_to(t, TRK_DEF[i][1]);
        }
        fm1_irq_on();
    }
    TDRUM->p[P_E0] = DRUM_DEFAULT_KIT;
    memset(drum_tune, 0, sizeof drum_tune);             /* (2.7) every drum sound as the kit has it */
    memset(drum_dec, 0, sizeof drum_dec);
    drum_mute = 0;                                      /* (2.6: the live mutes) */
    for (i = 0; i < G_COUNT; i++)
        if (i != G_SLOT && i != G_DRCH && i != G_SYNC && i != G_MIDI && i != G_ROUTE && (i < G_CH1 || i > G_CHOTH) &&
            i != G_BEND && i != G_FXCH && i != G_DRMAP && i != G_RMCH && i != G_CLKOUT && i != G_FXFADE)                                                                     /* (the
                                                                 * FM-1's settings: GLO > MIDI 2.6) */
            song.g[i] = GP[i].def;
    song.solo = 0;
    song.octave = 0;
    sync_reload = 1;
    ui.force = 1;
}

UI_SMALL static void edit_param(uint32_t slot, int32_t steps)
{
    int16_t *vp;
    const page_t *pg = cur_page();
    const param_desc_t *d;
    uint32_t id = pg->id[slot];
    int32_t v;
    if (is_drum(TSEL) && !page_for_drum(pg))
        return;                                           /* "DRUM TRACK": nothing to edit here */
    if (pg->scope == SC_STEP) {
        step_edit(slot, steps);
        return;
    }
    if (pg->scope == SC_TRK) {
        tracks_edit(slot, steps);
        return;
    }
    if (pg->graph == GR_BROWSE) {                         /* KNOB 1: one preset, KNOB 2: the next / previous engine */
        if (slot == 0u && !is_drum(TSEL)) {
            uint32_t total, cur = preset_pos(&total);
            if (total)
                preset_go((uint32_t)(((int32_t)cur + steps % (int32_t)total + (int32_t)total) % (int32_t)total));
        } else if (slot == 1u && !is_drum(TSEL)) {
#if SMK_VOC_LEAN
        {   /* (the vocoder build: past the engines left out) */
            uint32_t e = TSEL->eng_req;
            do
                e = (e + (steps > 0 ? 1u : NENGINES - 1u)) % NENGINES;
            while (e != eng_live(e));
            select_engine(e);
        }
#else
            select_engine((TSEL->eng_req + (steps > 0 ? 1u : NENGINES - 1u)) % NENGINES);
#endif
        } else if (slot == 3u && !is_drum(TSEL)) {          /* (2.7) KNOB 4: FAV, right adds the sound, left removes it */
            fav_toggle(steps > 0);
        }
        return;
    }
    if (pg->graph == GR_USER) {                           /* KNOB 1 slot; LOAD / ERASE / SAVE: GO buttons */
        static const char *const UP_GO[3] = {"LOAD", "ERASE", "SAVE"};
        if (slot == 0u) {
            ui.uslot = (uint8_t)clamp((int32_t)ui.uslot + steps, 0, UP_SLOTS - 1);
            ui.arm = 0;
            return;
        }
        if (steps <= 0)
            return;
        if (ui.arm != 0xE0u + slot) {                     /* one detent arms, a second one within ~1.5 s acts */
            ui.arm = (uint8_t)(0xE0u + slot);
            ui.arm_t = 90;
            ui_say("AGAIN: ", UP_GO[slot - 1u]);
            return;
        }
        ui.arm = 0;
        up_ui(slot - 1u, ui.uslot);
        return;
    }
    if (pg->graph == GR_SLOTS && slot == 1u) {           /* 2.6: KNOB 2 ERASE, a GO button (the slot KNOB 1 picks) */
        if (steps <= 0)
            return;
        if (ui.arm != 0xE8u) {                            /* one detent arms, a second one within ~1.5 s acts */
            ui.arm = 0xE8u;
            ui.arm_t = 90;
            ui_say("AGAIN: ", "ERASE");
            return;
        }
        ui.arm = 0;
        project_erase((uint32_t)song.g[G_SLOT] - 1u);
        return;
    }
    d = page_desc(pg, slot, &vp);
    if (!d || !vp || d->max == d->min)
        return;
    v = d->names == ESYNC_NAMES || d->names == N_IBITS || d->names == N_IRATE ? names_turn(d, *vp, steps)   /* (a name a detent) */
                                    : clamp(*vp + accel(EN_K1 + slot, steps, d->names ? 0 : d->max - d->min), d->min, d->max);
    *vp = (int16_t)v;
    if (pg->scope != SC_GLOBAL && p_lockable(id))
        ui.lock_par = (uint8_t)id;                        /* the SEQ layer's lock parameter: the last one touched */
    if (pg->scope != SC_GLOBAL)
        ml_knob(TSEL, id);                                /* MIDI LEARN: this parameter (2.6) */
    if (!v)
        return;
    if (pg->scope == SC_GLOBAL && (id == G_LOAD || id == G_SAVE || id == G_CLRSEQ || id == G_INITSND || id == G_NEWPRJ) &&
        ui.arm != id) {                                   /* one detent arms, a second one within ~1.5 s acts */
        *vp = 0;
        ui.arm = (uint8_t)id;
        ui.arm_t = 90;
        ui_say("AGAIN: ", d->label);
        return;
    }
    ui.arm = 0;
    if (pg->scope != SC_GLOBAL)
        return;
    switch (id) {                                         /* GO buttons: act, then back to 0 */
    case G_LOAD:
        *vp = 0;
        project_load((uint32_t)song.g[G_SLOT] - 1u);
        break;
    case G_SAVE:
        *vp = 0;
        project_save((uint32_t)song.g[G_SLOT] - 1u);
        break;
    case G_CLRSEQ:
        *vp = 0;
        undo_mark(TSEL, (undo_sess += 4u) | 3u);
        fm1_irq_off();
        track_defaults_steps(TSEL);
        fm1_irq_on();
        ui_message("PATTERN CLEARED");
        break;
    case G_INITSND:
        *vp = 0;
        set_engine(TSEL->eng_req);                              /* engine defaults + its first preset */
        ui_message("SOUND INIT");
        ui.force = 1;
        break;
    case G_NEWPRJ:
        *vp = 0;
#if FELUCCA_ARRANGER
        if (song.playing && arrangement_enabled) {      /* (the song's stop would bring the old loop back) */
            ui_message("STOP THE SONG FIRST");
            break;
        }
#endif
        project_new();
        ui_message("NEW LOOP, A-D KEPT");
        break;
    default:
        break;
    }
}

/* SLOOP 2.6: the STEP page's entry from a MIDI keyboard, as from the keys (seq_entry): the notes played together on the
 * selected track (the one its channel plays: GLO > MIDI) become the cursor step, as they sounded (no chord built: the
 * keyboard plays the notes it sends); letting them all go moves on. Called every frame (the queue is read even off the
 * page). Stopped, a note for another track says which one it plays: the STEP page writes the selected one. Returns
 * whether notes of the entry are still held */
static uint32_t mi_held[4];
static uint8_t mi_ok;                                     /* the last frame reached the STEP page's entry (seq_entry: no
                                                         * layer, hold, menu, SONG or DRUMS page in the way) */
UI_SMALL static uint32_t midi_held(void) { return mi_held[0] | mi_held[1] | mi_held[2] | mi_held[3]; }
UI_SMALL static void midi_entry(void)                              /* (top of ui_input: every frame) */
{
    {   /* (2.8.3) recording on a MONO / LEGATO sound, a key over a held one: it replaces it. Said once a session */
        static uint8_t mono_said;
        if (mono_hint && !mono_said) {
            mono_said = 1;
            ui_message("MONO: SET VOICE POLY");
        }
        mono_hint = 0;
    }
    track_t *t = TSEL;
    int on_page = mi_ok && song.seq_mode && cur_page()->scope == SC_STEP && !is_drum(t) && !song.rec && !rec_wait && !ft_on;
    int rec_arm = song.rec || rec_wait || ft_on;          /* (2.6) recording, armed or a free take: on which track */
    uint32_t rec_trk = ft_on ? ft_trk % NTRK : song.sel % NTRK;
    static uint8_t rh_st, rh_trk;                         /* its hint: 0 off, 1 not said yet, 2 said (or not needed) */
    if (!rec_arm)
        rh_st = 0;
    else if (!rh_st || rh_trk != rec_trk)
        rh_st = 1, rh_trk = (uint8_t)rec_trk;
    mi_ok = 0;
    if (step_in_lost) {                                   /* (the queue overflowed: what is in it and what is held are
                                                         * unknown: all dropped) */
        step_in_lost = 0;
        step_in_r = step_in_w;
        mi_held[0] = mi_held[1] = mi_held[2] = mi_held[3] = 0;
    }
    while (step_in_r != step_in_w) {
        uint32_t ev = step_in_q[step_in_r % STEP_IN_Q], note = ev & 127u, tr = (ev >> 8) % NTRK;
        step_t *st = &t->step[ui.cursor];
        step_in_r++;
        if (!(ev & 0x80u)) {
            mi_held[note >> 5] &= ~(1u << (note & 31u));
            continue;
        }
        if (!on_page) {
            if (rh_st == 1u && tr != rec_trk) {           /* (2.6, a YouTube comment) the keyboard plays another track
                                                         * than the one recording: nothing is recorded, say why (once a
                                                         * take, and not when MIDI plays that track too: an external
                                                         * sequencer on the other tracks does not flash it) */
                char b[2] = {(char)('1' + tr), 0};
                ui_say("MIDI PLAYS TRACK ", b);
                rh_st = 2;
            } else if (rec_arm && tr == rec_trk) {
                rh_st = 2;
            }
            continue;
        }
        if (&trk[tr] != t) {
            if (!song.playing) {
                char b[2] = {(char)('1' + tr), 0};
                ui_say("MIDI PLAYS TRACK ", b);
            }
            continue;
        }
        mi_held[note >> 5] |= 1u << (note & 31u);
        if (!ui.entry_open) {
            ui.entry_open = 1;
            undo_mark(t, (undo_sess += 4u) | 3u);
            st->n = 0;
            st->lvl = st->rat = 0;
            st->flags &= (uint8_t)~(SF_CONT_ALL | SF_LEG);   /* (2.7: step entry: the step's own notes only) */
            st->time = ST_NOTE;
        }
        if (TRK_VOICE(t)) {
            st->note[0] = (uint8_t)note;
            st->n = 1;
        } else if (st->n < 4u) {
            st->note[st->n++] = (uint8_t)note;
        }
    }
    if (!on_page)
        mi_held[0] = mi_held[1] = mi_held[2] = mi_held[3] = 0;
}

/* SEQ step entry, acid style: the keys pressed together (POLY: up to 4, MONO:
 * the last one) become the cursor step; releasing all keys moves on. Not while recording or armed:
 * the keys record live then (they would be written twice) */
UI_SMALL static void seq_entry(uint32_t pressed)
{
    track_t *t = TSEL;
    step_t *st = &t->step[ui.cursor];
    uint32_t k;
    mi_ok = 1;                                            /* (next frame, midi_entry may write) */
    if (is_drum(t) || song.rec || rec_wait || ft_on)
        return;
    for (k = 0; k < 27u; k++) {
        uint32_t note;
        if (!((pressed >> k) & 1u))
            continue;
        note = kb_map(t, k);
        if (note == KB_SILENT)
            continue;
        if (!ui.entry_open) {
            ui.entry_open = 1;
            undo_mark(t, (undo_sess += 4u) | 3u);
            st->n = 0;
            st->lvl = st->rat = 0;
            st->flags &= (uint8_t)~(SF_CONT_ALL | SF_LEG);   /* (2.7: step entry: the step's own notes only) */
            st->time = ST_NOTE;
        }
        if (t->p[P_CHORD] && !TRK_VOICE(t)) {            /* chord mode (2.4.1): the chord as it sounded (CHORD+,
                                                            * VLEAD), not only its root; (not played yet: built here) */
            uint8_t c[4];
            uint32_t m, j;
            if (kb_kind[k] == KS_NOTE && kb_n[k] && kb_root[k] == note) {
                m = kb_n[k] > 4u ? 4u : kb_n[k];
                memcpy(c, kb_nt[k], m);
            } else {
                m = chord_notes(t, note, c);
            }
            for (j = 0; j < m && st->n < 4u; j++)
                st->note[st->n++] = c[j];
        } else if (TRK_VOICE(t)) {
            st->note[0] = (uint8_t)note;
            st->n = 1;
        } else if (st->n < 4u) {
            st->note[st->n++] = (uint8_t)note;
        }
        last_note = (uint8_t)note;
    }
    if (ui.entry_open && !fm1_in.notes && !midi_held()) {
        if (step_adv_off)
            ui.entry_open = 0;                            /* (2.7.1) STEP ADVANCE OFF: the cursor stays, the next keys
                                                           * write the step again (a chord tried again) */
        else
            cursor_set(ui.cursor + 1);
    }
}

/* HOME: tap on release, hold 0.7 s fires once. t0 = press time | 1,
 * bit 1 = fired (or swallowed: then the release is no tap either) */
enum { BT_NONE, BT_TAP, BT_HOLD };
UI_SMALL static uint32_t btn_hold(uint32_t *t0, uint32_t label, uint32_t now, int hold_ok)
{
    uint32_t tap;
    if ((fm1_in.buttons >> panel.btn[label]) & 1u) {
        if (!*t0)
            *t0 = (now | 1u) & ~2u;
        else if (hold_ok && !(*t0 & 2u) && now - (*t0 & ~3u) > 700u * 1000u * FM1_TICKS_PER_US) {
            *t0 |= 2u;
            return BT_HOLD;
        }
        return BT_NONE;
    }
    tap = *t0 && !(*t0 & 2u);
    *t0 = 0;
    return tap ? BT_TAP : BT_NONE;
}

/* a layer button tapped (pressed and let go, nothing touched): its pages, as before the layers */
UI_SMALL static void layer_tap(uint32_t layer)
{
#if SMK_MESH_BUILD
    switch (layer) {                                      /* Mewcoder Mesh (mesh-ui-spec.md §3, §5c) */
    case LY_FX:                                           /* FX: its page (today's reverb and delay) */
        mesh_go(MZ_FX);
        return;
    case LY_ERASE:                                        /* REC tapped: record (one touch); held: ERASE */
        if (!ft_owns_press())
            rec_toggle();
        return;
    case LY_ROLL:                                         /* NOTE REPEAT tapped: HARMONY's REPEAT while it runs */
        if (hm_on) {                                      /* (HARMONY off: nothing; no message, the owner 2026-12-04) */
            hm.rep = (uint8_t)!hm.rep;
            ui_message(hm.rep ? "REPEAT ON" : "REPEAT OFF");
        }
        return;
    case LY_STEP:                                         /* SEQ tapped: STEPS latched (a tap again: closed) */
        ly_lock = LY_STEP;
        ui.layer = LY_STEP;
        if ((uint32_t)ui.step_page * 16u >= trk_len(TSEL))
            ui.step_page = 0;
        ui.force = 1;
        return;
    case LY_SCALE:
        open_family(FAM_SCL);
        return;
    case LY_MIX:                                          /* GLOBE tapped: GLOBAL (the only tempo) */
        open_family(FAM_GLO);
        return;
    default:
        return;
    }
#endif
    switch (layer) {
    case LY_FX:
        open_family(FAM_FX);
        break;
    case LY_ERASE:
    case LY_STEP:
        if (on_drum_page()) {                             /* DRUMS: GRID -> KIT -> SOUND (2.7) */
            drum_page = (uint8_t)((drum_page + 1u) % 3u);
            ui.force = 1;
            break;
        }
        if (is_drum(TSEL) && (layer == LY_STEP || (!ui.home && cur_page()->scope == SC_TRK))) {
            studio_open(SC_DRUM);                         /* (2.7.1: SEQ from any page, ARP's too: up to 2.7 there it
                                                           * opened the synths' STEP page, not the drum grid) */
            break;
        }
        if (layer == LY_ERASE && on_notes_page()) {     /* NOTES (2.7.2): EDIT deletes the note (a chord's others stay) */
            undo_mark(TSEL, (undo_sess += 4u) | 3u);
            if (!step_on(&TSEL->step[ui.cursor]))
                ui_message("NO NOTE");
            else {
                note_del(TSEL, ui.cursor, ui.note_k);
                cursor_fix();
                ui_message("NOTE DELETED");
            }
            break;
        }
        open_family(layer == LY_STEP ? FAM_SEQ : FAM_EDIT);
        break;
    case LY_ROLL:
        open_family(FAM_ARP);
        break;
    case LY_SCALE:
        open_family(FAM_SCL);
        break;
    case LY_MIX:
        open_family(FAM_GLO);
        break;
    case LY_SONG:                                         /* SAVE tapped: TRACKS -> the song, else the SAVE pages */
        if (on_song_page())
            arrangement_save();
        else if (!ui.home && cur_page()->scope == SC_TRK)
            studio_open(SC_SONG);
        else if (on_drum_page())
            studio_open(SC_SONG);
        else
            open_family(FAM_SAVE);
        break;
    default:
        break;
    }
}

/* a layer locked open: a layer button held + HOME tapped. The layer stays with the button let go (both
 * hands free for the keys and the knobs); any other button but PLAY, REC and OCT- / OCT+ lets it go
 * (and does only that: its press is eaten) */
static uint8_t home_eat;                                  /* HOME pressed to unlock: its tap is eaten */
UI_SMALL static void layer_unlock(void)
{
    if (ly_lock != LY_PLAY) {
        ly_lock = LY_PLAY;
        ui.force = 1;
    }
}

/* #39 of Felucca: a layer that showed lets go; KNOB 1..4 belong to no page for LY_QUIET_MS after (the knob still
 * turning as the button comes up is the layer's, not the page's under it). fm1_ms | 1, 0 = none */
#define LY_QUIET_MS 250u
static uint32_t ly_quiet_t;
static uint8_t ly_quiet_sel;                         /* (2.8.1) the layer that let go was FX: SELECT (its fade) quiet too */
UI_SMALL static int ly_quiet(void)
{
    if (ly_quiet_t && fm1_ms - (ly_quiet_t & ~1u) >= LY_QUIET_MS)
        ly_quiet_t = 0;
    return ly_quiet_t != 0;
}
/* the layers, once a frame: which one is held (or locked), the taps on release, its keys and knobs.
 * Returns 1 while one is held or locked (the page does not take the knobs then) */
UI_SMALL static int layers_input(uint32_t note_edges, uint32_t *pressed, uint32_t home)
{
    static uint8_t down[LY_COUNT], used[LY_COUNT];
    static uint32_t t0[LY_COUNT];
    uint32_t l, now = fm1_ms, held = LY_PLAY, eat = 0;
    if (ly_lock != LY_PLAY) {
        uint32_t keep = 1u << panel.btn[B_PLAY] | 1u << panel.btn[B_REC] | 1u << panel.btn[B_OCTDN] | 1u << panel.btn[B_OCTUP];
#if BOARD_SMK37
        if (ly_lock == LY_FX)
            keep |= 1u << SMK_BTN_LEFT | 1u << SMK_BTN_RIGHT;   /* (the punch page locked: < > turn to page 2 and back) */
#endif
        eat = *pressed & ~keep;
        if (eat) {
            layer_unlock();
            if (eat & 1u << panel.btn[B_HOME])
                home_eat = 1;
            *pressed &= ~eat;
        }
    }
    for (l = LY_FX; l < LY_COUNT; l++) {
        uint32_t d = (fm1_in.buttons & ly_bit[l]) != 0u;
        if (d && !down[l]) {
            t0[l] = now;
            used[l] = (uint8_t)((eat & ly_bit[l]) != 0u);  /* (the press that unlocked: not a tap) */
        }
        if (d && note_edges)
            used[l] = 1;                                  /* a key while held: not a tap */
#if SMK_MESH_BUILD
        if (mesh_ly_used & ly_bit[l]) {                   /* (the shell took the press: REC on the ARP's PLAYED) */
            used[l] = 1;
            if (!d)
                mesh_ly_used &= ~ly_bit[l];
        }
#endif
        if (!d && down[l] && !used[l] && now - t0[l] < TAP_MS && !ui.menu && !ui.confirm)
            layer_tap(l);
        if (!d && down[l] && l == LY_SONG)
            chain_release();                              /* SAVE let go: the section taps of the hold (ui_layers.c) */
        down[l] = (uint8_t)d;
        if (d && held == LY_PLAY)
            held = l;
    }
    if (held != LY_PLAY && home == BT_TAP && !home_eat) {  /* held + HOME: locked open */
        ly_lock = (uint8_t)held;
        used[held] = 1;
        ui.layer = (uint8_t)held;
        ui.force = 1;
    }
    if (held == LY_PLAY && ly_lock != LY_PLAY) {
        held = ly_lock;
        used[held] = 1;
    }
    punch.hold = (uint8_t)(held == LY_FX);
    if (held != LY_PLAY && held != ui.layer && ui.layer != LY_PLAY)
        ui.layer = (uint8_t)held;                         /* (from one layer straight to another) */
    if (held == LY_PLAY) {
        thr_req = 0;                                      /* (the THROWs: FX let go) */
        while (lk_r != lk_w) {                            /* a key let go after its layer: its release only */
            uint32_t e = lk_q[lk_r % LKQ];
            lk_r++;
            if ((e >> 8) == KB_GRID) {                    /* the DRUMS grid page: a step key */
                if (((e >> 7) & 1u) && grid_keys_on())
                    grid_key(e & 31u);
#if BOARD_SMK37
            } else if ((e >> 8) == KB_PADSTEP) {          /* SMK-37 pads, STEPS: a step of the page, as SEQ's keys */
                if ((e >> 7) & 1u)
                    step_down(e & 15u);
                else
                    step_up(e & 15u);
#endif
            } else if (!((e >> 7) & 1u)) {
                layer_key(e >> 8, e & 31u, 0);
            }
        }
        if (ui.layer != LY_PLAY) {
            ly_quiet_t = fm1_ms | 1u;                     /* a layer shown lets go: KNOB 1..4 quiet a while (#39) */
            ly_quiet_sel = (uint8_t)(ui.layer == LY_FX);   /* (2.8.1) FX: SELECT was the fade, its last detents are not the tempo */
            ui.layer = LY_PLAY;
            ui.step_held = 0;
            ui.force = 1;                                 /* the page comes back */
        }
        ui.step_sess = 0;
        return 0;
    }
    ui.layer_used = used[held];
    while (lk_r != lk_w) {                                /* the keys of SEQ, SEL, GLO (seq.c) */
        uint32_t e = lk_q[lk_r % LKQ];
        lk_r++;
        used[held] = 1;
        layer_key(e >> 8, e & 31u, (e >> 7) & 1u);
    }
    layer_knobs(held);
    if (ui.layer_used)
        used[held] = 1;
    if (ui.layer == LY_PLAY && (used[held] || now - t0[held] >= SHOW_MS)) {
        ui.layer = (uint8_t)held;                         /* show it (not for a quick tap) */
        if (held == LY_STEP && (uint32_t)ui.step_page * 16u >= trk_len(TSEL))
            ui.step_page = 0;
    }
    {   /* FX + OCT- / OCT+, held (2.6, after Felucca 1.5.1): REV THROW / ECHO THROW (fx.c); with punch-ins too */
        uint32_t q = 0;
        if (held == LY_FX) {
            q = ((fm1_in.buttons >> panel.btn[B_OCTDN]) & 1u) | ((fm1_in.buttons >> panel.btn[B_OCTUP]) & 1u) << 1;
            if (q)
                used[held] = 1;
        }
        if (q != thr_req)
            ui.force = 1;                                 /* (the layer's sub line says it) */
        thr_req = (uint8_t)q;
    }
    if (held == LY_ERASE) {                               /* EDIT + OCT- / OCT+: undo / redo */
        uint32_t ob = 1u << panel.btn[B_OCTDN], pb = 1u << panel.btn[B_OCTUP];
        static uint32_t prev;
        uint32_t b = fm1_in.buttons & (ob | pb), press = b & ~prev;
        prev = b;
        if (press) {
            used[held] = 1;
            if (press & ob)
                ui_message(undo_swap(0) ? "UNDO" : "NOTHING TO UNDO");
            else
                ui_message(undo_swap(1) ? "REDO" : "NOTHING TO REDO");
        }
    }
    if (held == LY_STEP) {                                /* SEQ + OCT- / OCT+: the page; a step held: OCT- its nudge, locks and
                                                           * condition go, OCT+ its fill condition (normal, fill only, no fill) */
        uint32_t ob = 1u << panel.btn[B_OCTDN], pb = 1u << panel.btn[B_OCTUP];
        static uint32_t prev;
        uint32_t b = fm1_in.buttons & (ob | pb), press = b & ~prev, pages = (trk_len(TSEL) + 15u) / 16u;
        prev = b;
        if (press) {
            used[held] = 1;
            if ((press & ob) && ui.step_held)
                steps_held_clear();
            else if ((press & pb) && ui.step_held)
                steps_held_fill();
            else
                ui.step_page = (uint8_t)((ui.step_page + ((press & pb) ? 1u : pages - 1u)) % pages);
        }
    }
    return 1;
}

/* the REC screen while armed (ui_studio.c rec_screen_draw): KNOB 1 MODE free / tempo (an empty
 * project), KNOB 2 the length of the selected track (1, 2 or 4 bars), KNOB 3 START note / count,
 * KNOB 4 QUANT on / off (2.7, seq.c rec_quant_off); MODE, START and QUANT are settings of the FM-1
 * (panel.c lights_word: saved once stopped) */
UI_SMALL static void rec_knobs(void)
{
    static const uint8_t LENS[3] = {16u, 32u, 64u};
    int32_t s;
    uint32_t empty = (uint32_t)project_empty(), tempo = !empty || rec_tempo;
    if ((s = panel_enc(EN_K1)) != 0 && empty) {
        rec_tempo = (uint8_t)(s > 0);
        settings_later = 1;
        ui.hot_col = 0, ui.hot_t = 40;
    }
    if ((s = panel_enc(EN_K2)) != 0 && tempo) {
        track_t *t = TSEL;
        int32_t len = t->p[P_SLEN], i, to = len;
        if (s > 0) {
            for (i = 0; i < 3; i++) if (LENS[i] > len) { to = LENS[i]; break; }
        } else {
            for (i = 2; i >= 0; i--) if (LENS[i] < len) { to = LENS[i]; break; }
        }
        t->p[P_SLEN] = (int16_t)to;
        ui.hot_col = 1, ui.hot_t = 40;
    }
    if ((s = panel_enc(EN_K3)) != 0 && tempo) {
        rec_count = (uint8_t)(s > 0);
        settings_later = 1;
        ui.hot_col = 2, ui.hot_t = 40;
    }
    if ((s = panel_enc(EN_K4)) != 0) {                 /* (2.7) QUANT: right ON, left OFF (the timing kept as nudges) */
        rec_quant_off = (uint8_t)(s < 0);
        settings_later = 1;
        ui.hot_col = 3, ui.hot_t = 40;
    }
}

/* REC: acts on the press (no lag). Held 0.7 s the press is undone and a ring fills: held on to the
 * end, the selected track is cleared (EDIT + OCT- brings it back); let go before, nothing happens.
 * (SAVE is the SONG layer: ui_layers.c; tapped, layer_tap) */
UI_SMALL static void holds_input(uint32_t pressed, uint32_t now_ms)
{
    static uint8_t prev_rec, prev_wait, eaten, rec_on, save_on;   /* *_on: pressed, *_t0 its time */
    static uint32_t rec_t0, save_t0;
    uint32_t rb = 1u << panel.btn[B_REC], sb = 1u << panel.btn[B_SAVE];
    uint32_t rec_down = (fm1_in.buttons & rb) != 0u, save_down = (fm1_in.buttons & sb) != 0u;
    if (on_song_page())
        rec_down = 0, pressed &= ~rb;                     /* (the song page: REC stores a section) */
    /* REC */
    if (pressed & rb) {
        eaten = (uint8_t)ft_owns_press();                 /* (the press closed a free take: seq.c) */
        prev_rec = song.rec;
        prev_wait = rec_wait;
        rec_t0 = now_ms;
        rec_on = 1;
        rec_toggle();
    }
    if (rec_down && rec_on && !eaten && !ui.hold_kind && now_ms - rec_t0 >= 700u) {
        song.rec = prev_rec;                              /* a hold: the press is undone */
        rec_wait = prev_wait;
        ui.msg_t = 0;
        ui.hold_kind = 1;
        ui.hold_t0 = now_ms;
        ui.hold_trk = song.sel;
        ui.force = 1;
    }
    if (ui.hold_kind == 1u && rec_down && now_ms - ui.hold_t0 >= HOLD_CLEAR_MS) {
        track_t *t = &trk[ui.hold_trk % NTRK];
        char b[12] = "1 CLEARED";
        undo_mark(t, (undo_sess += 4u) | 3u);
        fm1_irq_off();
        track_defaults_steps(t);
        t->nheld = 0;                                     /* and the latched arp chord */
        t->arp_phys = 0;
        fm1_irq_on();
        b[0] = (char)('1' + ui.hold_trk);
        ui_say("TRACK ", b);
        ui.hold_kind = 0;
        rec_on = 0;                                       /* (until REC is up: nothing more) */
        ui.force = 1;
    }
    if (!rec_down) {
        if (ui.hold_kind == 1u) {
            ui.hold_kind = 0;                             /* let go before the end: nothing */
            ui.force = 1;
        }
        rec_on = 0;
    }
    (void)sb, (void)save_down, (void)save_on, (void)save_t0;   /* (SAVE is a layer now: ui_layers.c) */
}

/* (2.7) REMOTE: the buttons held over MIDI (seq.c remote_cc) as the panel's (fm1_input.h fm1_remote_btn, read as closed);
 * one let go is released once the debounce has seen it down. REMOTE OFF: none */
UI_SMALL static void remote_poll(void)
{
    static int16_t ch_was = -1;
    static uint8_t usb_was;
    uint32_t l, m = 0;
    int drop = !song.g[G_RMCH] || (ch_was > 0 && song.g[G_RMCH] != ch_was) || (usb_was && !usb.config);
    ch_was = song.g[G_RMCH];                        /* (OFF -> a channel: nothing held yet, what just came in stays) */
    usb_was = (uint8_t)(usb.config != 0);
    if (drop) {
        fm1_irq_off();                              /* REMOTE OFF, another channel, or the USB link gone (a let-go
                                                     * never coming: REC would clear a track): every button up */
        remote_lbl = remote_up = 0;
        fm1_irq_on();
        fm1_remote_btn = 0;
        return;
    }
    for (l = 0; l < NB; l++) {
        uint32_t b = 1u << panel.btn[l], lb = 1u << l;
        if ((remote_up & lb) && (fm1_in.buttons & b)) {
            fm1_irq_off();
            remote_lbl &= ~lb;
            remote_up &= ~lb;
            fm1_irq_on();
        }
        if (remote_lbl & lb)
            m |= b;
    }
    fm1_remote_btn = m;
}

UI_SMALL static void ui_input(void)
{
    uint32_t pressed = fm1_input_edges(0), notes = fm1_input_note_edges(), now = fm1_ticks(), id, b, k;
#if SMK_MESH_BUILD
    const int32_t *mesh_kturn = 0;                      /* (the page's K5-K8, read below) */
#endif
#if BOARD_SMK37
#if !SMK_MESH_BUILD                                               /* (Mesh: no DAW mode, mesh-ui-spec.md §10-6) */
    daw_switch(&pressed);                                         /* < + > together: SYNTH <-> DAW (ui_daw.c) */
    if (daw_on) {                                                 /* DAW mode: every control sends MIDI */
        daw_input(pressed, now);
        return;
    }
#endif
    if ((pressed & (1u << SMK_BTN_LEFT | 1u << SMK_BTN_RIGHT))
#if SMK_MESH_BUILD
        && !mesh_shown()                                          /* (a Mesh screen: its own < >, mesh_buttons) */
#endif
        ) {   /* < >: SEQ held: the step pages; the visualiser:
                                                                * its style; else the pages, as SELECT (never the tempo) */
        int32_t d = (pressed >> SMK_BTN_RIGHT) & 1u ? 1 : -1;
        if (ui.layer == LY_FX) {                          /* the punch page: < or > turns to page 2 and back; page 2
                                                           * latches (the FX layer locked open: FX may be let go) */
            pg2_on = (uint8_t)!pg2_on;
            pg2_hold = 0;
            if (pg2_on)
                ly_lock = LY_FX, ui.layer = LY_FX;
        } else if (pick_shown())
            pick_turn(d);
        else if (fb_shown())                              /* the FADER BANK screen: the banks */
            fb_set(smk_fbank + (d > 0 ? 1u : FB_N - 1u));
        else
        if (ui.layer == LY_STEP || smk_pad_steps) {      /* (the pads' STEPS too) */
            uint32_t pages = (trk_len(TSEL) + 15u) / 16u;
            ui.step_page = (uint8_t)((ui.step_page + pages + (uint32_t)d) % (pages ? pages : 1u));
        } else if (vis_shown()) {
            vis_select(d);
        } else {
            page_walk(d);
        }
        ui.force = 1;
    }
    {   /* KNOB BANK + FADER BANK (the stock firmware's PAD BANK): the pads DRUM KIT <-> STEPS. The second pressed while
         * the first is held (or both at once); the first one's screen goes again. Once a press, 180 ms apart at least */
        static uint32_t pd_t;
        static uint8_t pd_fbank;
        uint32_t kb = 1u << SMK_BTN_KNOB_BANK, fbk = 1u << SMK_BTN_FADER_BANK;
        if ((pressed & (kb | fbk)) && (fm1_in.buttons & (kb | fbk)) == (kb | fbk) && !SMK_MESH_BUILD) {
            pressed &= ~(kb | fbk);
            if (fm1_ms - pd_t >= 180u) {
                pd_t = fm1_ms;
                pad_steps = (uint8_t)!pad_steps;
                pick_close();
                if (fb_shown())
                    smk_fbank = pd_fbank;                       /* (the bank as before the FADER BANK press) */
                fb_close();
                ui_message(pad_steps ? "PADS: STEPS" : "PADS: DRUM KIT");
                ui.force = 1;
            }
        } else if (pressed & fbk) {
            pd_fbank = smk_fbank;
        }
    }
    if ((pressed & 1u << SMK_BTN_FADER_BANK) && (ly_lock == LY_FX || (fm1_in.buttons & ly_bit[LY_FX]))) {
        pressed &= ~(1u << SMK_BTN_FADER_BANK);                 /* FX held (or locked) + FADER BANK: the FX layer locked
                                                                 * open / let go (as FX + HOME; any other button but
                                                                 * PLAY, REC, OCT lets it go too): no holding FX */
        if (ly_lock == LY_FX) {
            layer_unlock();
        } else {
            ly_lock = LY_FX;
            ui.layer = LY_FX;
            ui.force = 1;
        }
    }
    {   /* FADER BANK (2026-11-13): a tap opens its screen, a tap on the open screen closes it (on release: KNOB BANK +
         * FADER BANK, the pads' bank, is taken first); < > or SELECT step the banks; no time-out */
        static uint8_t fb_was, fb_dn;                           /* the screen was up at the press; a press in hand */
        uint32_t fbb = 1u << SMK_BTN_FADER_BANK;
        if (pressed & fbb) {
            pick_close();                                       /* (the pad picker goes: one screen at a time) */
            fb_was = (uint8_t)fb_shown(), fb_dn = 1;
            if (!fb_was)
                fb_set(smk_fbank);                              /* (up at once) */
        } else if (fb_dn && !(fm1_in.buttons & fbb)) {
            if (fb_was && fb_shown())
                fb_close();                                     /* (a tap on the open screen: it goes) */
            fb_dn = 0;
        }
    }
    fb_expire();                                                /* (another screen: it goes) */
    if (fb_shown() && !SMK_MESH_BUILD) {                        /* SELECT (K2, or K6) turns the bank there (Mesh:
                                                                 * K2 is PERFORM's; < > and FADER BANK step the banks) */
        int32_t t = panel_enc(EN_SELECT);
        if (t)
            fb_set(smk_fbank + (t > 0 ? 1u : FB_N - 1u));
    }
#endif
    uint32_t home = btn_hold(&ui.home_t0, B_HOME, now, 1);
    int32_t s;
    int layered;
#if SMK_MESH_BUILD
    mesh_buttons(&pressed, &home);                      /* PATCH, PARA, CHORD, BT, KNOB BANK, < > (mesh_ui.c) */
#endif
#if BOARD_SMK37
    if (pressed & 1u << SMK_BTN_KNOB_BANK) {            /* KNOB BANK: pins the pad picker open / closes it */
        fb_close();                                     /* (the FADER BANK screen goes: one at a time) */
        pick_pin_toggle();
        ui.force = 1;
    }
    {
        uint32_t h = smk_pick_take(), p;                /* the pads hit while it was up: their sounds */
        for (p = 0; h && p < SMK_NPAD; p++)
            if ((h >> p) & 1u && pick_shown())
                pick_select(p);                         /* reading order, as the screen */
#if SMK_VOC_LEAN
        if (vis_shown())
            vp_hits |= h;                               /* (the vocoder page's: vp_input, below) */
#endif
#if SMK_MESH_BUILD
        mesh_pads(h);                                   /* (HOME's pads) */
#endif
    }
    if (pick_shown()) {                                 /* OCT- / OCT+: the sound before / after (on to the next page);
                                                         * both: back to the one it opened on (ui-map.md §6.2) */
        uint32_t ob = 1u << panel.btn[B_OCTDN], pb = 1u << panel.btn[B_OCTUP];
        if (pressed & (ob | pb)) {
            if ((fm1_in.buttons & (ob | pb)) == (ob | pb))
                pick_back();
            else
                pick_step(pressed & pb ? 1 : -1);
            pressed &= ~(ob | pb);
        }
    }
    if (home == BT_TAP && (fb_shown() || pick_shown())) {   /* PATCH tapped: closes the FADER BANK screen / picker */
        if (fb_shown())
            fb_close();
        else
            pick_close();
        home = BT_NONE;
    }
#elif BOARD_SMK37
    if (pressed & 1u << SMK_BTN_KNOB_BANK)              /* KNOB BANK: the menu, as holding HOME (PATCH) */
        home = BT_HOLD;
#endif
    enc_hold = 0;                                       /* (panel.c: every knob readable again this pass) */
#if SMK_MESH_BUILD
    if (mesh_shown())
        mesh_knobs();                                   /* all eight (the Mesh screens, MS PERFORM over any page) */
    if (!mesh_perf_up())
#endif
#if SMK_VOC_LEAN
    vp_input(&pressed, &home);                          /* the vocoder page: its knobs, pads, PATCH (ui_vpage.c) */
#endif
#if BOARD_SMK37
    pk_hold();                                          /* (the punch page: the volume knob is K5, ui_layers.c) */
#endif
    if (pressed || notes)
        ui_input_ms = fm1_ms;
    remote_poll();                                      /* (2.7) the buttons over MIDI */
    pc_poll();                                          /* MIDI Program Change: a sound (2.6, ui.c) */
    midi_chan_fix();                                    /* GLO > MIDI: no channel on two tracks (2.6, ui.c) */
    fm6_poll();                                         /* FM6: PTCH turned -> its patch */
    ml_poll();                                          /* MIDI LEARN: a CC came for the picked parameter (2.6) */
    page_fix();                                         /* (a page the track does not have: its neighbour, 2.6) */
    midi_entry();                                       /* (the STEP page's MIDI notes: read every frame, 2.6) */
    if (home == BT_HOLD) {                              /* HOME held: open the menu, or leave it */
        if (ui.menu) {
            menu_close();
        } else {
            layer_unlock();
            ui.menu = 1;
            ui.menu_sel = 0;
            ui.confirm = 0;
            ui.force = 1;
            song.seq_mode = 0;
        }
    }
    kb_grid = (uint8_t)grid_keys_on();                  /* (seq.c: the keys are the grid's steps) */
    if (ui.menu) {                                      /* HOME / REC taps do nothing here */
        punch.hold = 0;
        thr_req = 0;
#if BOARD_SMK37
        /* SMK-37: SEQ PLAY and SEQ REC keep working while the menu is up (no menu row uses them): start / stop,
         * record arm / off, as on the pages (REC's hold to clear a track: on the pages only) */
        if ((pressed >> panel.btn[B_REC]) & 1u)
            rec_toggle();
        if ((pressed >> panel.btn[B_PLAY]) & 1u) {
#if FELUCCA_ARRANGER
            if (!song.playing && arrangement_enabled && !arr_valid(&arrangement, arrangement_ready()))
                ui_message("EMPTY SECTION: REC");
            else
#endif
            if (!ft_owns_press())
                transport_req = song.playing ? 2 : 1;
        }
#endif
        if (!ui.home_t0)
            menu_input(pressed);
        return;
    }
    if (!on_notes_page() && !on_drum_page())
        ui.sheet = 0;                                   /* (2.7.2: the sheet is the NOTES page's and the grid's) */
    layered = layers_input(notes, &pressed, home);
    if (home_eat && !((fm1_in.buttons >> panel.btn[B_HOME]) & 1u)) {   /* (the HOME that unlocked: let go) */
        if (home == BT_TAP)
            home = BT_NONE;
        home_eat = 0;
    }
    pressed &= ~(ly_bit[LY_FX] | ly_bit[LY_ERASE] | ly_bit[LY_ROLL] | ly_bit[LY_STEP] | ly_bit[LY_SCALE] | ly_bit[LY_MIX] |
                 ly_bit[LY_SONG]);
#if !SMK_MESH_BUILD                                     /* (Mesh: REC is the ERASE layer's button, ui_layers.c) */
    holds_input(pressed, fm1_ms);
#endif
    pressed &= ~((on_song_page() ? 0u : 1u << panel.btn[B_REC]) | (1u << panel.btn[B_SAVE]));
    if (layered || ui.hold_kind) {                      /* a layer / a hold: the rest waits */
        if (!punch.hold && (s = panel_enc(EN_SELECT)) != 0 && !SMK_MESH_BUILD) {   /* (the tempo always; not on the PUNCH page, FX held
                                                         * or locked: SELECT is its fade only, 2.8.1. Not read again
                                                         * here: a detent the scan ISR counts after the fade's read
                                                         * waits for the fade's next read, it is never the tempo) */
            song.g[G_BPM] = (int16_t)clamp(song.g[G_BPM] + accel(EN_SELECT, s, 200), GP[G_BPM].min, GP[G_BPM].max);
            ui.bpm_t = 40;
        }
        panel_enc(EN_ALGO);                             /* (track and sound wait: no jump afterwards) */
        panel_enc(EN_PRESET);
        if (ui.hold_kind)
            for (k = 0; k < 4u; k++)
                panel_enc(EN_K1 + k);
        pressed &= ~((1u << panel.btn[B_OCTDN]) | (1u << panel.btn[B_OCTUP]));   /* (undo, pages, ghost / hard) */
        if (!(pressed & (1u << panel.btn[B_PLAY])))
            return;
        pressed &= 1u << panel.btn[B_PLAY];             /* PLAY still plays */
        enc_hold = (1u << NE) - 1u;                     /* #102: the knobs the layer took are not read again this
                                                         * pass (a detent counted since went to the page too) */
    } else if (ly_quiet()) {                            /* #39: the turns as a layer lets go are dropped */
        for (k = 0; k < 4u; k++)
            panel_enc(EN_K1 + k);
        enc_hold |= 15u << EN_K1;
        if (ly_quiet_sel) {                             /* (2.8.1) FX let go while SELECT still turned the fade: those
                                                         * detents are dropped, not the tempo */
            panel_enc(EN_SELECT);
            enc_hold |= 1u << EN_SELECT;
        }
    }
    if (rec_wait && !ft_on && !ci_on) {                 /* the REC screen, armed: how it records */
        rec_knobs();                                    /* (tempo and sound still work; the track too: */
        enc_hold |= 15u << EN_K1;                       /* (after 2.8.3, sloop-pro #6) KNOB 1..4 are the REC screen's this
                                                         * pass: a detent counted after rec_knobs read it never reaches
                                                         * the page under it too (K3 START also moved TRACKS' LEN) */
    } else if (rec_wait || ft_on) {                     /* the arm follows) */
        for (k = 0; k < 4u; k++)                        /* a take / the count-in: KNOB 1..4 edit nothing */
            panel_enc(EN_K1 + k);
        enc_hold |= 15u << EN_K1;
    }
#if FELUCCA_ARRANGER
    if (on_song_page()) {
        song_screen_input(pressed, home);
        return;
    }
    if (on_drum_page()) {
        drum_screen_input(pressed, home, notes);
        return;
    }
#endif
    if (home == BT_TAP) {                               /* HOME acts on release: a hold opens the menu */
        if (!ui.home && cur_page()->scope == SC_TRK && !vis_on)
            vis_open();                                 /* HOME on HOME: the visualiser (ui_vis.c) */
        else {
            vis_on = 0;                                 /* (HOME again: back to the TRACKS screen) */
            go_home();
        }
    }
    cursor_fix();                                       /* LEN may have changed (knob, editor, load) */
    if (on_notes_page()) {                              /* (2.7.2) OCT+ held: the note's sheet; tapped: as before */
        uint32_t ev, ob = 1u << panel.btn[B_OCTDN];
        pressed = octp_filter(pressed, &ev);
        if (ev == 2u && !ui.sheet)
            ui.sheet = (uint8_t)(1u + ui.sheet_last);      /* (2.8.1) reopen on the row last used */
        else if (ev == 1u && ui.sheet)
            note_sheet_do();
        else if (ev == 1u)
            pressed |= 1u << panel.btn[B_OCTUP];
        if (ui.sheet && (pressed & ob)) {
            ui.sheet = 0;
            pressed &= ~ob;
        }
        if (ev)
            ui.force = 1;
    }
    for (id = 0; id < FM1_NBTN; id++) {
        if (!((pressed >> id) & 1u))
            continue;
        b = panel_btn_of(id);
        switch (b) {
        case B_PLAY:
#if FELUCCA_ARRANGER
            if (!song.playing && arrangement_enabled && !arr_valid(&arrangement, arrangement_ready())) {
                ui_message("EMPTY SECTION: REC");
                break;
            }
#endif
            if (!ft_owns_press())                       /* (it closed or dropped a free take: seq.c) */
                transport_req = song.playing ? 2 : 1;
            break;
        case B_OCTDN:
        case B_OCTUP: {
            uint32_t both = (1u << panel.btn[B_OCTDN]) | (1u << panel.btn[B_OCTUP]);
            if (is_drum(TSEL))
                break;                                  /* the drum track: ghost / hard while held (seq.c) */
            if ((fm1_in.buttons & both) == both)
                song.octave = 0;
            else
                song.octave += b == B_OCTDN ? (song.octave > -3 ? -1 : 0) : (song.octave < 3 ? 1 : 0);
            break;
        }
        case B_ENV:
            open_family(FAM_ENV);
            break;
#if SMK_MESH_BUILD
        case B_ARP:                                     /* (Mesh: ARP tapped, its pages; not a layer) */
            open_family(FAM_ARP);
            break;
        case B_SCL:                                     /* (Mesh: SCALE, its pages SCALE / SCALE 2, again closes; no
                                                         * layer, no piano pads: ui_layers.c LAYER_BTN) */
            open_family(FAM_SCL);
            break;
#endif
        case B_LFO:
#ifdef SMK_HARM
            if (hm_on && (TSEL == &trk[0] || (VP_SHOWN() && vis_pg))) {   /* HARMONY, T1 selected or its page up:
                                                         * NOTE REPEAT is REPEAT (the memory
                                                         * plays round, nothing written: smk_harm.h); a tap latches,
                                                         * held longer it springs back when let go */
                hm.rep = (uint8_t)!hm.rep;
                hm_rep_t0 = fm1_ms, hm_rep_held = 1;   /* (ms: "now" here is fm1_ticks, 67ba07e took any press
                                                         * for a hold and let REPEAT go at once) */
                ui_message(hm.rep ? "REPEAT ON" : "REPEAT OFF");
                break;
            }
#endif
            open_family(FAM_LFO);
            break;
        default:
            break;
        }
    }
#ifdef SMK_HARM
    if (hm_rep_held && !((fm1_in.buttons >> panel.btn[B_LFO]) & 1u)) {   /* NOTE REPEAT let go: held over 400 ms,
                                                         * momentary (back as it was) */
        hm_rep_held = 0;
        if (fm1_ms - hm_rep_t0 > 400u && hm_on) {
            hm.rep = (uint8_t)!hm.rep;
            ui_message(hm.rep ? "REPEAT ON" : "REPEAT OFF");
        }
    }
    if (!hm_on)
        hm.rep = 0;
#endif
    if (song.seq_mode && cur_page()->scope == SC_STEP && !ui.sheet)
        seq_entry(notes);                                 /* (and the MIDI keyboard's: midi_entry) */

#if SMK_MESH_BUILD
    if (mesh_shown())
        return;                                         /* (its knobs read above) */
    {
        static int32_t mk_turn[4];                      /* the page's columns: K5-K8 as printed, in BOTH knob layouts
                                                         * (SMK's puts the K1-K4 roles on K1-K4, PERFORM's; the
                                                         * owner, 2026-12-07: TRANSPOSE could not be changed) */
        mk_turn[0] = mk_turn[1] = mk_turn[2] = mk_turn[3] = 0;
        if (!vis_shown()) {
            mesh_perf_knobs();                          /* K1-K4 PERFORM on the kept pages (mesh-ui-spec.md §2); the
                                                         * tempo is GLOBAL's only, the track the lane's */
            for (k = 0; k < 4u; k++)
                mk_turn[k] = vp_knob(4u + k);
            enc_hold |= (1u << NE) - 1u;                /* (no other knob code: SELECT, PRESETS, ALGORITHM) */
        }
        mesh_kturn = mk_turn;
    }
    if (0)
#endif
    if (on_notes_page() && (s = panel_enc(EN_PRESET)) != 0) {   /* (2.7.2) NOTES: PRESETS zooms, 8 .. 64 steps */
        ui.zoom = (uint8_t)(clamp((int32_t)(int8_t)ui.zoom + (s > 0 ? 1 : -1), -1, 2));
        ui.force = 1;
    }
    if ((s = panel_enc(EN_PRESET)) != 0 && (ui.home || cur_page()->graph == GR_BROWSE || cur_fam() == FAM_TRK)) {
        /* PRESETS browses the selected part's presets (all engines, then user presets) on HOME, the PRESETS
         * page and TRACKS only (the drum track: its kits); elsewhere a stray turn would throw away the sound
         * being edited. Every detent counts */
        uint32_t total, cur = preset_pos(&total);
#if BOARD_SMK37
        if (!pick_shown())
            pick_orig_set();                            /* (the sound before the turn: the picker's original, §6.2) */
#endif
        if (is_drum(TSEL))
            TDRUM->p[P_E0] = (int16_t)clamp(TDRUM->p[P_E0] + s, DRUM_KIT_MIN, DRUM_KITS - 1);
        else if (total)
            preset_go((uint32_t)(((int32_t)cur + s % (int32_t)total + (int32_t)total) % (int32_t)total));
#if BOARD_SMK37
        pick_open_tmp();                                /* the pad picker, a few seconds, at this sound's page */
#endif
    }
    if ((s = panel_enc(EN_ALGO)) != 0 && !ft_on && !SMK_MESH_BUILD)   /* ALGORITHM: the selected track, on every page (not
                                                         * in a take; Mesh: never, the lanes are HOME's pads; the
                                                         * owner, 2026-12-07) */
        track_select((uint32_t)clamp((int32_t)song.sel + (s > 0 ? 1 : -1), 0, NTRK - 1));
    if (vis_shown() && !rec_wait && !ft_on) {           /* the visualiser: SELECT its style; KNOB 1..4 (the TRACKS
                                                         * screen's, out of sight) do nothing */
        if ((s = panel_enc(EN_SELECT)) != 0)
            vis_select(s);
        for (k = 0; k < 4u; k++)
            panel_enc(EN_K1 + k);
    }
    if ((s = panel_enc(EN_SELECT)) != 0 && (rec_wait || ft_on || !page_walk(s))) {   /* SELECT: the pages of the
                                                     * family shown, else (and on the REC screen) the tempo */
        song.g[G_BPM] = (int16_t)clamp(song.g[G_BPM] + accel(EN_SELECT, s, 200), GP[G_BPM].min, GP[G_BPM].max);
        ui.bpm_t = 40;                              /* the header's BPM lights up; no message over the header */
    }
    for (k = 0; k < 4u; k++) {
        const page_t *pg = cur_page();
        int16_t *hv;
#if SMK_MESH_BUILD
        if ((s = mesh_kturn ? mesh_kturn[k] : panel_enc(EN_K1 + k)) == 0)
#else
        if ((s = panel_enc(EN_K1 + k)) == 0)
#endif
            continue;
        if (ui.home || pg->scope == SC_STEP || pg->scope == SC_TRK || page_desc(pg, k, &hv) ||
            (pg->graph == GR_USER && k == 0u)) {     /* (not an empty column, nor "DRUM TRACK") */
            ui.hot_col = (uint8_t)k;
            ui.hot_t = 40;
        }
        if (ui.home) {
            int16_t *vp;
            const param_desc_t *d = home_param(k, &vp);
            *vp = (int16_t)clamp(*vp + accel(EN_K1 + k, s, d->names ? 0 : d->max - d->min), d->min, d->max);   /* (a list: no jumps) */
            if (!is_drum(TSEL) && p_lockable(ENGINES[TSEL->eng_req % NENGINES]->macro[k & 3u]))
                ui.lock_par = ENGINES[TSEL->eng_req % NENGINES]->macro[k & 3u];
            if (!is_drum(TSEL))
                ml_knob(TSEL, ENGINES[TSEL->eng_req % NENGINES]->macro[k & 3u]);   /* MIDI LEARN (2.6) */
        } else {
            edit_param(k, s);
        }
    }
}

/* ---------------------------------------------------- panel setup --- */
/* 30 s without input: give up and keep the old table (a stuck key cannot hang the boot) */
#define SETUP_IDLE_MS 30000u
#if BOARD_SMK37
/* the wheels (smk_wheel.h), after the buttons and knobs: one step a screen, the reading shown, OCT+ (as just taught)
 * takes it. A step at an end counts the furthest reading of the whole step (a wheel let go a moment early still
 * reached its end); a step at rest samples 0.3 s after OCT+ (its noise sets the dead band). 1: OCT+, 0: 30 s idle */
static int wheel_step(uint32_t ch, const char *wheel, const char *where, int rest, int32_t *lo, int32_t *hi)
{
    uint32_t t0 = fm1_ms, shown = 0, ok = 1u << panel.btn[B_OCTUP];
    char b[8];
    lcd_fill(0, 60, 240, 130, C_BLACK);
    draw_text_box(0, 70, 240, &FONT_S, wheel, C_GRAY, 1);
    draw_text_box(0, 92, 240, &FONT_L, where, C_WHITE, 1);
    draw_text_box(0, 160, 240, &FONT_S, "THEN PRESS OCT+", C_GRAY, 1);
    *lo = 1023, *hi = 0;
    fm1_input_edges(0);
    for (;;) {
        int32_t v = fm1_in.wheel[ch];
        fm1_wdt_feed();
        if (v < *lo)
            *lo = v;
        if (v > *hi)
            *hi = v;
        if (fm1_input_edges(0) & ok)
            break;
        if (fm1_ms - t0 > SETUP_IDLE_MS)
            return 0;
        if (fm1_ms - shown >= 100u) {                   /* the reading, ten times a second */
            shown = fm1_ms;
            fmt_int(b, v);
            draw_text_box(0, 128, 240, &FONT_S, b, C_AMB, 1);
        }
    }
    if (rest) {                                         /* at rest: the readings after OCT+ */
        *lo = 1023, *hi = 0;
        for (t0 = fm1_ms; fm1_ms - t0 < 300u;) {
            int32_t v = fm1_in.wheel[ch];
            fm1_wdt_feed();
            if (v < *lo)
                *lo = v;
            if (v > *hi)
                *hi = v;
        }
    }
    return 1;
}
static void wheel_setup(void)
{
    int32_t rlo, rhi, lo, hi, dlo, dhi;
    smk_wcal_t c = wcal;
    const char *msg = 0;
    uint32_t t0 = fm1_ms;
    while (fm1_in.frames < 300u && fm1_ms - t0 < 2000u)   /* (the readings settle) */
        fm1_wdt_feed();
    if (!wheel_step(0, "PITCH WHEEL", "LET IT REST", 1, &rlo, &rhi) ||
        !wheel_step(0, "PITCH WHEEL", "FULL DOWN", 0, &dlo, &dhi) || !wheel_step(0, "PITCH WHEEL", "FULL UP", 0, &lo, &hi))
        msg = "WHEELS NOT CHANGED";
    else if (!smk_wcal_pitch(&c, rlo, rhi, dlo, hi))
        msg = "PITCH: TOO LITTLE TRAVEL";
    if (!msg && (!wheel_step(1, "MOD WHEEL", "AT THE BOTTOM", 1, &rlo, &rhi) ||
                 !wheel_step(1, "MOD WHEEL", "FULL UP", 0, &lo, &hi)))
        msg = "MOD WHEEL NOT CHANGED";
    else if (!msg && !smk_wcal_mod(&c, rlo, rhi, lo))
        msg = "MOD: TOO LITTLE TRAVEL";
    wcal = c;                                           /* (what was taught: the pitch wheel even if the mod was not) */
    wcal_gen++;
    if (msg)
        ui_message(msg);
}
#endif
UI_SMALL static void panel_setup(void)
{
    uint32_t i, used = 0, t0 = fm1_ms;
    const panel_t old = panel;
    lcd_fill(0, 0, 240, 240, C_BLACK);
    draw_text_box(0, 10, 240, &FONT_S, "HARDWARE CALIBRATION", C_WHITE, 1);
#if BOARD_SMK37
    draw_text_box(0, 30, 240, &FONT_S, "BUTTONS, KNOBS, WHEELS", C_GRAY, 1);
#else
    draw_text_box(0, 30, 240, &FONT_S, "TEACH EACH BUTTON AND KNOB", C_GRAY, 1);
#endif
    while (fm1_in.buttons) {                             /* wait for OCT-/OCT+ release */
        fm1_wdt_feed();
        if (fm1_ms - t0 > SETUP_IDLE_MS)
            goto timeout;
    }
    fm1_input_edges(0);
    for (i = 0; i < NB; i++) {
        uint32_t p = 0, id;
        draw_text_box(0, 80, 240, &FONT_S, "PRESS", C_GRAY, 1);
        draw_text_box(0, 100, 240, &FONT_L, B_NAME[i], C_WHITE, 1);
        t0 = fm1_ms;
        while (!(p & ~used)) {
            fm1_wdt_feed();
            p |= fm1_input_edges(0);
            if (fm1_ms - t0 > SETUP_IDLE_MS)
                goto timeout;
        }
        for (id = 0; id < FM1_NBTN; id++)
            if (((p & ~used) >> id) & 1u)
                break;
        panel.btn[i] = (uint8_t)id;
        used |= 1u << id;
    }
    used = 0;
    for (i = 0; i < NE; i++) {
        uint32_t e;
        int32_t st = 0;
        draw_text_box(0, 80, 240, &FONT_S, "TURN RIGHT", C_GRAY, 1);
        draw_text_box(0, 100, 240, &FONT_L, E_NAME[i], C_WHITE, 1);
        for (e = 0; e < FM1_NENC; e++)
            fm1_enc_take(e);
        t0 = fm1_ms;
        for (;;) {
            fm1_wdt_feed();
            if (fm1_ms - t0 > SETUP_IDLE_MS)
                goto timeout;
            for (e = 0; e < FM1_NENC; e++)
                if (!((used >> e) & 1u) && (st = fm1_enc_take(e)) != 0)
                    break;
            if (e < FM1_NENC)
                break;
        }
        panel.enc[i] = (uint8_t)e;
        panel.dir[i] = (int8_t)(st > 0 ? 1 : -1);
        used |= 1u << e;
        fm1_delay_ms(300);
        fm1_enc_take(e);
    }
    panel.magic = PANEL_MAGIC;
#if BOARD_SMK37
    knob_layout_apply();                                /* (the MASTER knob, as taught) */
    wheel_setup();
#endif
    lcd_fill(0, 0, 240, 240, C_BLACK);
    layers_init();
    ui.force = 1;
    return;
timeout:
    panel = old;
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.force = 1;
    ui_message("SETUP CANCELLED");
}
