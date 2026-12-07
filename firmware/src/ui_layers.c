/* SPDX-License-Identifier: GPL-3.0-only */
/* LAYERS, teenage-engineering style: hold a function button, touch a key (or turn a knob). While the
 * button is held the screen shows what the 16 white keys and KNOB 1..4 do now; tapped (pressed and
 * let go without touching anything) the button opens its pages as before.
 *   FX    punch-in effects (punch.c)       knobs: FILTER  DUST  DUCK
 *   EDIT  erase that sound / note (seq.c)  knobs: SHIFT  LENGTH x2 / half  TRANSPOSE   OCT- undo  OCT+ redo
 *   ARP   note repeat (seq.c roll)         knobs: RATE
 *   SEQ   steps 1..16 of the page          knobs: SOUND / NOTE  DIV  SWING  LENGTH;  a step key held:
 *         (black keys 1..4 or OCT- / OCT+: pages; SOUND / NOTE  LEVEL  RATCHET  NUDGE, PRESETS the value of a
 *         2.7.1, the drum track: the black keys pick the sound, ui_studio.c drum_black_pick, OCT the pages)
 *                                                 parameter lock, ALGORITHM its parameter (the sound parameter
 *                                                 last touched first); OCT+ cycles the step's fill condition
 *                                                 (normal, fill only, no fill), OCT- clears its nudge, locks and
 *                                                 condition
 *   SEL   any key: the key of the song     knobs: CHORD  SCALE  KEYS  TRANSPOSE
 *   GLO   keys 1..4 mute, 5..8 solo,       knobs: the levels of tracks 1..4
 *         9 fill while held, 10 fill the next bar, the last white key: tap tempo
 *   SAVE  keys 1..4 play section A..D (on the next bar; two or more tapped while SAVE stays held: a chain of
 *         them, looped, each for its pattern's bars), 5..8 store the loop into A..D, 13 loop / song,
 *         14 SONG REC (the order you play becomes the song), 16 the song page
 * The keys' part runs in the audio ISR (seq.c layer_now: no lag, no lost press); the SEQ, SEL and
 * GLO keys come to the UI through seq.c lk_q. HOLD: REC held clears the track, SAVE held saves the
 * project (a ring fills; let go before and nothing happens). */
#if SMK_MESH_BUILD
/* Mewcoder Mesh (mesh-ui-spec.md §3): ERASE on REC held, the roll on NOTE REPEAT held, no song layer (BT: SAVE); PARA
 * is MS PERFORM's (mesh_ui.c), ARP's tap its pages */
static const uint8_t LAYER_BTN[LY_COUNT] = {NB, B_FX, B_REC, B_LFO, B_SEQ, NB, B_GLO, NB};   /* (SCALE: no layer, a
                                                         * plain button, ui_input.c: held it made the pads SLOOP's piano,
                                                         * extra MS voices, core 1 over, the UI starved; 2026-12-07) */
#else
static const uint8_t LAYER_BTN[LY_COUNT] = {NB, B_FX, B_EDIT, B_ARP, B_SEQ, B_SCL, B_GLO, B_SAVE};
#endif
static const char *const LAYER_NAME[LY_COUNT] = {"", "punch", "erase", "roll", "steps", "key", "mix", "song"};
static void section_store(uint32_t s);                  /* project.c */
static void section_load(uint32_t s);
static uint8_t sec_armed;                               /* store over a used section: the key again within 3 s */
static uint32_t sec_armed_ms;
static uint8_t chain_tap[CHAIN_MAX], chain_taps;        /* the section keys tapped in this SAVE hold (the first
                                                         * is asked for at once; two or more: a chain on release) */
#define TAP_MS 1000u                                    /* a press shorter than this, untouched: a tap (after 2.8.3: was
                                                         * 0.45 s: a firm press of FX, EDIT, ARP, SEQ, SEL, GLO or SAVE opened
                                                         * nothing, the layer flashed and HOME stayed; clipper-fm1 #24) */
#define SHOW_MS 350u                                    /* the layer shows after this (a tap does not flash it; 2.8.3: was 0.14 s,
                                                         * a quick tap flashed it; a key or knob used shows it at once) */

/* the ISR's view of the panel: the layers' buttons, OCT- / OCT+, REC / PLAY of a free take */
UI_SMALL static void layers_init(void)
{
    uint32_t l;
    for (l = LY_FX; l < LY_COUNT; l++)
#if SMK_MESH_BUILD
        ly_bit[l] = LAYER_BTN[l] < NB ? 1u << panel.btn[LAYER_BTN[l]] : 0u;   /* (Mesh: a layer with no button) */
#else
        ly_bit[l] = 1u << panel.btn[LAYER_BTN[l]];
#endif
    dyn_bit[0] = 1u << panel.btn[B_OCTDN];
    dyn_bit[1] = 1u << panel.btn[B_OCTUP];
    ft_btn_mask = 1u << panel.btn[B_REC];
    ft_drop_mask = 1u << panel.btn[B_PLAY];
    ui.lock_par = P_ED_FLT;                             /* the lock parameter until a sound knob is turned */
}

UI_SMALL static uint32_t key_of_white(uint32_t w) { return key_of_lane(w & 15u); }   /* white key w -> key index */

/* ------------------------------------------------------------ tools --- */
/* EDIT layer knobs; each a step of one undo (the layer's hold) */
UI_SMALL static void layer_undo_mark(track_t *t)
{
    if (!ui.step_sess)
        ui.step_sess = (undo_sess += 4u) | 3u;
    undo_mark(t, ui.step_sess);
}
UI_SMALL static void pattern_rotate(track_t *t, int32_t d)       /* every step one later (d > 0) / earlier */
{
    uint32_t len = trk_len(t), i;
    step_t keep;
    layer_undo_mark(t);
    fm1_irq_off();
    if (d > 0) {
        keep = t->step[len - 1u];
        for (i = len - 1u; i > 0; i--)
            t->step[i] = t->step[i - 1u];
        t->step[0] = keep;
    } else {
        keep = t->step[0];
        for (i = 0; i + 1u < len; i++)
            t->step[i] = t->step[i + 1u];
        t->step[len - 1u] = keep;
    }
    fm1_irq_on();
}
UI_SMALL static void pattern_length(track_t *t, int32_t d)       /* x2 (the pattern again after itself), or half */
{
    uint32_t len = trk_len(t), i;
    layer_undo_mark(t);
    fm1_irq_off();
    if (d > 0 && len * 2u <= NSTEP) {
        for (i = 0; i < len; i++)
            t->step[len + i] = t->step[i];
        t->p[P_SLEN] = (int16_t)(len * 2u);
    } else if (d < 0 && len >= 2u) {
        t->p[P_SLEN] = (int16_t)(len / 2u);
    }
    fm1_irq_on();
    {
        char b[8];
        fmt_int(b, t->p[P_SLEN]);
        ui_say("STEPS ", b);
    }
}
UI_SMALL static void pattern_transpose(track_t *t, int32_t d)    /* every note a semitone up / down (synth parts) */
{
    uint32_t i, j;
    if (is_drum(t))
        return;
    layer_undo_mark(t);
    fm1_irq_off();
    for (i = 0; i < NSTEP; i++)
        for (j = 0; j < t->step[i].n && j < 4u; j++)
            t->step[i].note[j] = (uint8_t)clamp(t->step[i].note[j] + (d > 0 ? 1 : -1), 0, 127);
    fm1_irq_on();
}

/* ------------------------------------------------------------- SEQ --- */
/* a step key (white key w) of the SEQ layer, Elektron style: an empty step is set at once (drums: the
 * sound's lane; synth: the pen, the chord / note played last); a set one goes when its key is let go,
 * unless a knob changed it meanwhile (level, ratchet, note) */
static uint16_t step_pend_off;                         /* the step keys that clear their step when let go */
UI_SMALL static int step_is_on(const track_t *t, uint32_t idx)
{
    return is_drum(t) ? dstep_has(&t->dstep[idx], pen_lane) : step_on(&t->step[idx]);
}
UI_SMALL static void step_down(uint32_t w)
{
    track_t *t = TSEL;
    uint32_t idx = ui.step_page * 16u + w;
    if (idx >= trk_len(t))
        return;
    if (song.playing && arrangement_enabled) {
        ui_message("STOP THE SONG FIRST");
        return;
    }
    if (step_is_on(t, idx)) {
        step_pend_off |= (uint16_t)(1u << w);
        return;
    }
    layer_undo_mark(t);
    fm1_irq_off();
    if (is_drum(t)) {
        dstep_set(&t->dstep[idx], pen_lane, LV_NORM, 0);
    } else {
        step_t *s = &t->step[idx];
        uint32_t i, n = pen_n ? pen_n : 1u;
        memset(s, 0, sizeof *s);
        for (i = 0; i < n && i < 4u; i++)
            s->note[i] = pen_n ? pen_note[i] : last_note;
        s->n = (uint8_t)(TRK_VOICE(t) == V_POLY ? n : 1u);
        s->time = ST_NOTE;
        s->vel = 100;
    }
    t->seq_active = 1;
    fm1_irq_on();
    sync_reload = 1;
}
UI_SMALL static void step_up(uint32_t w)
{
    track_t *t = TSEL;
    uint32_t idx = ui.step_page * 16u + w;
    if (!((step_pend_off >> w) & 1u))
        return;
    step_pend_off &= (uint16_t)~(1u << w);
    if (idx >= trk_len(t) || !step_is_on(t, idx))
        return;
    layer_undo_mark(t);
    fm1_irq_off();
    if (is_drum(t))
        dstep_clr(&t->dstep[idx], pen_lane);
    else
        step_clear(&t->step[idx]);
    if (!is_drum(t) || !dstep_mask(&t->dstep[idx])) {   /* an empty step keeps no lock, no nudge, no condition */
        lock_del(t, idx, P_COUNT);
        t->micro[idx] = 0;
        step_fill_set(t, idx, FC_NORM);
    }
    fm1_irq_on();
    sync_reload = 1;
}
/* the drum sound the SEQ layer sets (KNOB 1): heard when it changes */
UI_SMALL static void pen_lane_move(int32_t s)
{
    uint8_t l = (uint8_t)clamp(pen_lane + s, 0, DRUM_LANES - 1);
    if (l != pen_lane)
        drum_hear(l);                                   /* (2.7.1: menu DRUM PREVIEW ON only) */
    pen_lane = l;
}
/* KNOB 1..4 with step keys held: their sound / note (drums: the sound's lane; synth: every note), level,
 * ratchet, nudge (1/64 of a step, - early + late). knob 4 = PRESETS: a lock of ui.lock_par on them, made at
 * the track's value, then moved */
UI_SMALL static void steps_held_edit(uint32_t knob, int32_t s)
{
    track_t *t = TSEL;
    uint32_t w, i;
    /* the accelerated turn once for every step held (a second call would see no time pass: x3 on the others) */
    int32_t sv = knob == 1u && !is_drum(t) ? accel(EN_K2, s, 126) : 0;
    int32_t sk = knob == 4u ? accel(EN_PRESET, s, lock_desc(t, ui.lock_par % P_COUNT)->max -
                                                  lock_desc(t, ui.lock_par % P_COUNT)->min) : 0;
    layer_undo_mark(t);
    step_pend_off &= (uint16_t)~ui.step_held;            /* (edited: kept when let go) */
    fm1_irq_off();
    for (w = 0; w < 16u; w++) {
        uint32_t idx = ui.step_page * 16u + w;
        if (!((ui.step_held >> w) & 1u) || idx >= trk_len(t))
            continue;
        if (knob == 3u) {                                 /* NUDGE: the whole step (drums: every lane) */
            t->micro[idx] = (int8_t)clamp(t->micro[idx] + s, MICRO_MIN, MICRO_MAX);
            continue;
        }
        if (knob == 4u) {                                 /* LOCK (PRESETS): ui.lock_par on this step */
            uint32_t id = ui.lock_par % P_COUNT;
            int k = lock_find(t, idx, id, 0);
            int32_t v = k >= 0 ? t->lock[k].val : t->p[id];
            if (!lock_set(t, idx, id, v + sk))
                ui_message(p_lockable(id) ? "NO LOCK LEFT" : "NOT LOCKABLE");
            continue;
        }
        if (is_drum(t)) {
            dstep_t *d = &t->dstep[idx];
            uint32_t lv = dstep_lvl(d, pen_lane), rt = dstep_rat(d, pen_lane);
            if (!dstep_has(d, pen_lane))
                continue;
            if (knob == 1u)
                lv = LV_UP[clamp((int32_t)lvl_rank(lv) + s, 0, 3)];
            else
                rt = (uint32_t)clamp((int32_t)rt + s, 0, 3);
            dstep_set(d, pen_lane, lv, rt);
        } else {
            step_t *st = &t->step[idx];
            if (!step_on(st))
                continue;
            if (knob == 1u) {                             /* VEL (2.6): the step's velocity, 1..127; every note */
                int32_t v = clamp((int32_t)step_vel_shown(st) + sv, 1, 127);   /* at it (NORM) */
                st->vel = (uint8_t)v;
                st->lvl = 0;
                st->flags &= (uint8_t)~SF_ACCENT;         /* (ACC would play it at 127) */
                continue;
            }
            for (i = 0; i < st->n; i++) {
                uint32_t sh = 2u * i, lv = (st->lvl >> sh) & 3u, rt = (st->rat >> sh) & 3u;
                if (knob == 0u) {
                    st->note[i] = (uint8_t)clamp(st->note[i] + s, 0, 127);
                    continue;
                }
                if (knob == 1u)
                    lv = LV_UP[clamp((int32_t)lvl_rank(lv) + s, 0, 3)];
                else
                    rt = (uint32_t)clamp((int32_t)rt + s, 0, 3);
                st->lvl = (uint8_t)((st->lvl & ~(3u << sh)) | lv << sh);
                st->rat = (uint8_t)((st->rat & ~(3u << sh)) | rt << sh);
            }
        }
    }
    fm1_irq_on();
    sync_reload = 1;
}
/* ALGORITHM with step keys held: the lock parameter, through the lockable ones (the drum track: not the
 * engine parameters it has no use for), wrapping round */
UI_SMALL static void lock_par_step(int32_t s)
{
    const track_t *t = TSEL;
    uint32_t id = ui.lock_par % P_COUNT, guard = P_COUNT;
    do {
        id = (id + (uint32_t)P_COUNT + (uint32_t)(s > 0 ? 1 : -1)) % P_COUNT;
    } while (guard-- && (!p_lockable(id) || lock_desc(t, id)->max <= lock_desc(t, id)->min ||
                         (is_drum(t) && id > P_E0 && id <= P_E7)));
    ui.lock_par = (uint8_t)id;
}
/* OCT- with step keys held: their nudge, locks and fill condition go */
UI_SMALL static void steps_held_clear(void)
{
    track_t *t = TSEL;
    uint32_t w, n = 0;
    layer_undo_mark(t);
    step_pend_off &= (uint16_t)~ui.step_held;
    fm1_irq_off();
    for (w = 0; w < 16u; w++) {
        uint32_t idx = ui.step_page * 16u + w;
        if (!((ui.step_held >> w) & 1u) || idx >= trk_len(t))
            continue;
        n += step_locked(t, idx) || step_fill(t, idx);
        lock_del(t, idx, P_COUNT);
        t->micro[idx] = 0;
        step_fill_set(t, idx, FC_NORM);
    }
    fm1_irq_on();
    sync_reload = 1;
    ui_message(n ? "NUDGE, LOCKS, FILL CLEARED" : "NO NUDGE, LOCK OR FILL");
}
/* OCT+ with step keys held: their fill condition, round: normal -> fill only -> no fill (the first one's next) */
UI_SMALL static void steps_held_fill(void)
{
    track_t *t = TSEL;
    static const char *const MSG[3] = {"FILL: NORMAL", "FILL ONLY", "NO FILL"};
    uint32_t w, v = 0, first = 1;
    layer_undo_mark(t);
    step_pend_off &= (uint16_t)~ui.step_held;
    fm1_irq_off();
    for (w = 0; w < 16u; w++) {
        uint32_t idx = ui.step_page * 16u + w;
        if (!((ui.step_held >> w) & 1u) || idx >= trk_len(t))
            continue;
        if (first)
            v = (step_fill(t, idx) + 1u) % 3u;
        first = 0;
        step_fill_set(t, idx, v);
    }
    fm1_irq_on();
    sync_reload = 1;
    ui_message(MSG[v % 3u]);
}

/* ------------------------------------------------------------- GLO --- */
UI_SMALL static void tap_tempo(void)
{
    uint32_t now = fm1_ms, i, sum = 0;
    if (ui.tap_n && now - ui.tap_ms[(ui.tap_n - 1u) & 3u] > 2000u)
        ui.tap_n = 0;                                   /* a pause: a new count */
    ui.tap_ms[ui.tap_n & 3u] = now;
    ui.tap_n++;
    if (ui.tap_n < 2u)
        return;
    {
        uint32_t n = ui.tap_n - 1u > 3u ? 3u : ui.tap_n - 1u;
        for (i = 0; i < n; i++)
            sum += ui.tap_ms[(ui.tap_n - 1u - i) & 3u] - ui.tap_ms[(ui.tap_n - 2u - i) & 3u];
        if (sum)
            song.g[G_BPM] = (int16_t)clamp((int32_t)((60000u * n + sum / 2u) / sum), 40, 240);
        ui.bpm_t = 40;
    }
}

/* a key of the layers the UI runs (seq.c lk_q): SEQ steps, SEL key, GLO mix */
UI_SMALL static void layer_key(uint32_t layer, uint32_t k, uint32_t down)
{
    int32_t w = punch_key(k);
    if (layer >= LY_COUNT)
        return;                                         /* (KB_GRID: the DRUMS grid page's, ui_studio.c) */
    if (!down) {
        if (w >= 0) {
            ui.step_held &= (uint16_t)~(1u << w);
            if (layer == LY_STEP)
                step_up((uint32_t)w);
            if (layer == LY_MIX && w == 8)
                fill_held = 0;                              /* GLO + key 9 let go: the fill ends */
        }
        return;
    }
    switch (layer) {
    case LY_STEP:
        if (w < 0 && is_drum(TSEL)) {                   /* (2.7.1) the drum track: a black key picks the sound, unheard */
            int32_t b = drum_black_of(k);
            if (b >= 0)
                drum_black_pick((uint32_t)b);
            return;
        }
        if (w < 0) {                                    /* the first four black keys: pages 1..4 (OCT- / OCT+ too) */
            static const int8_t PG[12] = {-1, 0, -1, 1, -1, 2, -1, -1, 3, -1, -1, -1};
            if (k < 12u && PG[k] >= 0 && (uint32_t)PG[k] * 16u < trk_len(TSEL))
                ui.step_page = (uint8_t)PG[k];
            return;
        }
        ui.step_held |= (uint16_t)(1u << w);
        step_down((uint32_t)w);
        return;
    case LY_SCALE: {                                    /* the key of the song: every synth part */
        uint32_t i, root = (53u + k) % 12u;
        for (i = 0; i < NPART; i++)
            trk[i].p[P_ROOT] = (int16_t)root;
        ui_say("KEY ", N_NOTE[root]);
        return;
    }
    case LY_SONG: {                                     /* sections A..D: play, store; loop / song; SONG REC */
        char b[2] = {0, 0};
        if (w < 0)
            return;
        b[0] = (char)('A' + (w & 3));
        if (w < 4) {
            if (arrangement_clock.running) {
                ui_message("SONG PLAYS");
            } else if (!((arrangement_ready() >> w) & 1u)) {
                ui_say("EMPTY ", b);
            } else if (song.playing) {
                if (!chain_taps) {                          /* the first tap: as ever, and any chain stops */
                    fm1_irq_off();
                    chain_n = 0;
                    live_req = (int8_t)w;
                    fm1_irq_on();
                    ui_say("NEXT: ", b);
                } else {
                    ui.msg_t = 0;                           /* (the sub line shows the chain) */
                }
                if (chain_taps < CHAIN_MAX && (fm1_in.buttons & ly_bit[LY_SONG]))
                    chain_tap[chain_taps++] = (uint8_t)w;   /* (SAVE held: more taps make a chain) */
            } else {
                section_load((uint32_t)w);
                ui_say("LOADED ", b);
            }
        } else if (w < 8) {
            uint32_t s = (uint32_t)w - 4u;
            if (((arrangement_ready() >> s) & 1u) && !(sec_armed == s + 1u && fm1_ms - sec_armed_ms < 3000u)) {
                sec_armed = (uint8_t)(s + 1u);
                sec_armed_ms = fm1_ms;
                ui_say("AGAIN: ", b);
            } else {
                sec_armed = 0;
                section_store(s);
                ui_say("SAVED ", b);
            }
        } else if (w == 12) {
            if (srec) {
                ui_message("REC IS ON");
            } else {
                arrangement_enabled ^= 1u;
                ui_message(arrangement_enabled ? "SONG MODE" : "LOOP MODE");
            }
        } else if (w == 13) {
            if (srec) {
                fm1_irq_off();
                srec_stop();                            /* (playing: the order so far is the song) */
                fm1_irq_on();
            } else if (arrangement_clock.running) {
                ui_message("STOP FIRST");
            } else {
                arrangement_enabled = 0;
                srec = 1;
                ui_message(live_sec < 0 ? "PICK A PART" : "REC: NEXT BAR");
            }
        } else if (w == 15) {
            studio_open(SC_SONG);
        }
        return;
    }
    case LY_MIX:
        if (k == 1u) {                                      /* (2.6) the black key F#3: MIDI LEARN on / off */
            ml_toggle();
        } else if (SMK_MESH_BUILD && (w == 3 || w == 7)) {
            ;                                               /* (Mesh: no drum track to mute or solo) */
        } else if (w >= 0 && w < 4) {
            trk[w].p[P_MUTE] = (int16_t)!trk[w].p[P_MUTE];
        } else if (w >= 4 && w < 8) {
            song.solo ^= (uint8_t)(1u << (w - 4));
        } else if (w == 8) {
            fill_held = 1;                                  /* FILL while held */
        } else if (w == 9) {
            fill_arm = (uint8_t)!fill_arm;                  /* FILL NEXT BAR (again: cancelled) */
            ui_message(fill_arm ? "FILL: NEXT BAR" : "FILL BAR OFF");
        } else if (w == 15) {
            tap_tempo();
        }
        return;
    default:
        return;
    }
}

/* SAVE let go (ui_input.c): two or more section taps while it was held play as a chain, from the one
 * already asked for (the first), each for the bars of its pattern, looped; one tap was a plain jump */
UI_SMALL static void chain_release(void)
{
    uint32_t i;
    if (chain_taps >= 2u && song.playing && !arrangement_clock.running) {
        fm1_irq_off();
        for (i = 0; i < chain_taps && i < CHAIN_MAX; i++)
            chain_sec[i] = chain_tap[i];
        chain_i = 0;
        chain_bars = (uint8_t)section_bars(chain_tap[0]);   /* (the first plays already, or is asked for) */
        chain_n = (uint8_t)(chain_taps < CHAIN_MAX ? chain_taps : CHAIN_MAX);
        fm1_irq_on();
    }
    chain_taps = 0;
}
/* "chain A B B C": the chain being built (SAVE held) or playing */
UI_SMALL static void chain_sub(char *sub, uint32_t n)
{
    uint32_t i, m = chain_taps >= 2u ? chain_taps : chain_n, k = 5;
    str_cpy(sub, "chain", n);
    for (i = 0; i < m && i < CHAIN_MAX && k + 2u < n; i++) {
        sub[k++] = ' ';
        sub[k++] = (char)('A' + ((chain_taps >= 2u ? chain_tap[i] : chain_sec[i]) & 3u));
    }
    sub[k] = 0;
}

/* KNOB 1..4 while a layer is held: what the layer gives them (the page does not see them) */
#if BOARD_SMK37
/* once a pass (ui_input.c): the volume knob held while the punch page is up in the SMK layout (K5 is its keys' choice
 * there), given back after */
static void pk_hold(void)
{
    static uint8_t on, prev;
    uint32_t want = ui.layer == LY_FX && (knob_of(EN_MASTER) == 4u || pg2_on);   /* (page 2: PITCH) */
    if (want && !on)
        prev = smk_master_hold, on = 1;
    if (want)
        smk_master_hold = 1;
    else if (on)
        smk_master_hold = prev, on = 0;
}
#endif
#if BOARD_SMK37
/* page 2's knobs (smk_brep.h): BEAT REPEAT's settings for the track bottom 1-4 picked, or all four while its pad is
 * held */
static void pg2_set(uint32_t si, int32_t d)
{
    uint32_t k, all = (pg2_hold >> br_ksel) & 1u;
    for (k = 0; k < NTRK; k++) {
        int32_t v;
        if (!all && k != br_ksel)
            continue;
        v = (int32_t)br_s[k][si] + d;
        if (si == BR_GRID && !br_trip)                  /* (TRIPLETS off: 1/4 1/8 1/16 1/32 1/64) */
            v = (int32_t)br_s[k][si] + (d > 0 ? 2 : d < 0 ? -2 : 0), v &= ~1;
        v = v < (si == BR_GATE ? 1 : 0) ? (si == BR_GATE ? 1 : 0) : v > BR_MAX[si] ? BR_MAX[si] : v;
        br_s[k][si] = (uint8_t)v;
    }
    pg2_last = (uint8_t)si;
    ui.layer_used = 1;
}
/* K1..K8 as printed (smk_knobs.h knob_of: the same knob does the same thing in either KNOB LAYOUT; the volume knob held
 * here): INTERVAL, OFFSET, GRID, CHANCE, GATE, DECAY, PITCH, WET / DRY */
static const uint8_t PG2_K[8] = {BR_IVAL, BR_OFS, BR_GRID, BR_CHANCE, BR_GATE, BR_DECAY, BR_PITCH, BR_WD};
static void pg2_turn(uint32_t role, int32_t s)
{
    uint32_t si = PG2_K[knob_of(role) & 7u];
    int32_t d = si == BR_CHANCE || si == BR_DECAY || si == BR_WD ? accel(role < NE ? role : EN_K1, s, 100) : (s > 0 ? 1 : -1);
    pg2_set(si, d);
}
static void pg2_knobs(void)
{
    static const uint8_t R[7] = {EN_SELECT, EN_ALGO, EN_PRESET, EN_K1, EN_K2, EN_K3, EN_K4};
    uint32_t i;
    int32_t s;
    for (i = 0; i < 7u; i++)
        if ((s = panel_enc(R[i])) != 0)
            pg2_turn(R[i], s);
    if ((s = fm1_enc_take(smk_master_enc % FM1_NENC) * smk_master_dir) != 0)   /* the volume knob (held here) */
        pg2_turn(EN_MASTER, s);
}
#endif
#if SMK_MESH_BUILD
/* the punch page's own four on the printed K5-K8 (K1-K4 PERFORM's, as every Mesh page): FADE, LOOP BACK's length, RAMP's
 * grid, what the keys play (FX <-> the lane's sound) */
static int32_t ly_printed(uint32_t k)
{
    uint32_t r;
    for (r = 0; r < NE && knob_of(r) != k; r++)
        ;
    return r < NE ? panel_enc(r) : fm1_enc_take(smk_master_enc % FM1_NENC) * smk_master_dir;
}
static void mesh_punch_knobs(void)
{
    int32_t s;
    if ((s = ly_printed(4)) != 0)
        song.g[G_FXFADE] = (int16_t)clamp(song.g[G_FXFADE] + s, 0, 15), ui.layer_used = 1;
    if ((s = ly_printed(5)) != 0) {
        sq_lb = (uint8_t)clamp((int32_t)sq_lb + (s > 0 ? 1 : -1), 0, SQ_LB_N - 1);
        sq_lb_live();
        ui.layer_used = 1;
    }
    if ((s = ly_printed(6)) != 0)
        sq_grid = (uint8_t)clamp((int32_t)sq_grid + (s > 0 ? 1 : -1), 0, SQ_GRID_N - 1), ui.layer_used = 1;
    if ((s = ly_printed(7)) != 0) {                     /* (FX <-> the lane's sound: the keys play the punch-ins or the
                                                         * lane open; never a lane change, the lanes are HOME's pads:
                                                         * the owner, 2026-12-07) */
        pk_keys = (uint8_t)(s > 0);
        ui.layer_used = 1;
    }
}
#endif
UI_SMALL static void layer_knobs(uint32_t layer)
{
    uint32_t k;
    int32_t s;
    track_t *t = TSEL;
#if BOARD_SMK37
    if (layer == LY_FX && pg2_on) {
        pg2_knobs();
        return;
    }
#if SMK_MESH_BUILD
    if (layer == LY_FX) {
        mesh_punch_knobs();
        return;
    }
#endif
    if (layer == LY_FX && tp_page_ui()) {                /* the stem punch-in page: PRESETS LOOP BACK's length, ALGORITHM
                                                          * RAMP's grid (row 4; the knob stops at the ends). LOOP BACK
                                                          * held: its loop takes the new length at once */
        if ((s = panel_enc(EN_PRESET)) != 0) {
            ui.layer_used = 1;
            sq_lb = (uint8_t)clamp((int32_t)sq_lb + (s > 0 ? 1 : -1), 0, SQ_LB_N - 1);
            sq_lb_live();
        }
        if ((s = panel_enc(EN_ALGO)) != 0) {
            ui.layer_used = 1;
            sq_grid = (uint8_t)clamp((int32_t)sq_grid + (s > 0 ? 1 : -1), 0, SQ_GRID_N - 1);
        }
    }
#endif
    if (layer == LY_STEP && ui.step_held) {              /* a step held: PRESETS the lock's value, ALGORITHM its parameter
                                                          * (neither browses a sound nor selects a track meanwhile) */
        if ((s = panel_enc(EN_PRESET)) != 0) {
            ui.layer_used = 1;
            steps_held_edit(4, s);
        }
        if ((s = panel_enc(EN_ALGO)) != 0) {
            ui.layer_used = 1;
            lock_par_step(s);
        }
    }
    for (k = 0; k < 4u; k++) {
        if (SMK_MESH_BUILD && layer == LY_FX)
            break;                                      /* (Mesh: K1-K4 are PERFORM's on the punch page too, and
                                                         * SLOOP's FILTER / DUST / DUCK are gone: mesh_perf_knobs) */
        if ((s = panel_enc(EN_K1 + k)) == 0)
            continue;
        ui.layer_used = 1;
        ui.hot_col = (uint8_t)k;
        ui.hot_t = 40;
        switch (layer) {
        case LY_FX:
            if (k == 0u)
                song.g[G_FILT] = (int16_t)clamp(song.g[G_FILT] + accel(EN_K1, s, 127), -64, 63);
            else if (k == 1u)
                song.g[G_DUST] = (int16_t)clamp(song.g[G_DUST] + accel(EN_K2, s, 127), 0, 127);
            else if (k == 2u)
                song.g[G_DUCK] = (int16_t)clamp(song.g[G_DUCK] + accel(EN_K3, s, 127), 0, 127);
#if SMK_UAC_IN_PROBE && !SMK_CEM                       /* (the filter build: T3's FILTER, the vocoder's output) */
            else if (VOC_TRK_AUDIO(t) && voc_mode % VM_N == VM_SAW)   /* track 3 vocoding: CARRIER CUTOFF */
                voc_cut = (uint8_t)clamp((int32_t)voc_cut + accel(EN_K4, s, 127), 0, 127);
#endif
            else                                        /* the selected track's FILTER (2.4) */
                t->p[P_TFLT] = (int16_t)clamp(t->p[P_TFLT] + accel(EN_K4, s, 127), -64, 63);
            break;
        case LY_ERASE:
            if (k == 0u)
                pattern_rotate(t, s);
            else if (k == 1u)
                pattern_length(t, s);
            else if (k == 2u)
                pattern_transpose(t, s);
            break;
        case LY_ROLL:
            if (k == 0u)
                song.g[G_ROLL] = (int16_t)clamp(song.g[G_ROLL] + s, 0, 4);
            break;
        case LY_STEP:
            if (ui.step_held) {                         /* SOUND / NOTE  LEVEL  RATCHET  NUDGE */
                if (k == 0u && is_drum(t))
                    pen_lane_move(s);
                else
                    steps_held_edit(k, s);
            } else if (k == 0u) {
                if (is_drum(t)) {
                    pen_lane_move(s);
                } else {
                    pen_note[0] = (uint8_t)clamp(pen_note[0] + s, 0, 127);
                    pen_n = 1;
                }
            } else if (k == 1u) {
                t->p[P_SDIV] = (int16_t)clamp(t->p[P_SDIV] + s, 0, (int32_t)NDIV_STEP - 1);   /* (up to 2BAR) */
            } else if (k == 2u) {
                t->p[P_SSWING] = (int16_t)clamp(t->p[P_SSWING] + accel(EN_K3, s, 100), 0, 100);
            } else {
                t->p[P_SLEN] = (int16_t)clamp(t->p[P_SLEN] + accel(EN_K4, s, 63), 1, NSTEP);
                if ((uint32_t)ui.step_page * 16u >= trk_len(t))
                    ui.step_page = (uint8_t)((trk_len(t) - 1u) / 16u);
            }
            break;
        case LY_SCALE:
            if (k == 0u) {
                if (!is_drum(t))
                    t->p[P_CHORD] = (int16_t)clamp(t->p[P_CHORD] + s, 0, 5);
            } else if (k == 1u) {
                uint32_t i;
                int16_t v = (int16_t)clamp(trk[0].p[P_SCALE] + s, 0, NSCALES - 1);
                for (i = 0; i < NPART; i++)
                    trk[i].p[P_SCALE] = v;
            } else if (k == 2u) {
                if (!is_drum(t))
                    t->p[P_QUANT] = (int16_t)clamp(t->p[P_QUANT] + s, 0, 2);
            } else if (!is_drum(t)) {
                t->p[P_TRANS] = (int16_t)clamp(t->p[P_TRANS] + s, -24, 24);
            }
            break;
        case LY_MIX: {
            if (SMK_MESH_BUILD && k == TRK_DRUM)
                break;
            int16_t *lv = k == TRK_DRUM ? &song.g[G_DRLVL] : &trk[k].p[P_LEVEL];
            *lv = (int16_t)clamp(*lv + accel(EN_K1 + k, s, 127), 0, 127);
            break;
        }
        default:
            break;
        }
    }
#if BOARD_SMK37
    if (layer == LY_FX && knob_of(EN_MASTER) == 4u) {  /* K5 (the SMK layout's volume knob, held here: pk_hold): what the
                                                        * keys play, FX (the punch-ins) <-> T1 .. T4 (that track, selected) */
        int32_t d = fm1_enc_take(smk_master_enc % FM1_NENC) * smk_master_dir;
        if (d) {
            int32_t pos = pk_keys ? 1 + (int32_t)(song.sel % NTRK) : 0;
            pos = clamp(pos + (d > 0 ? 1 : -1), 0, (int32_t)NTRK);
            pk_keys = (uint8_t)(pos != 0);
            if (pos)
                track_select((uint32_t)pos - 1u);
            ui.layer_used = 1;
        }
    }
#endif
    if (layer == LY_FX && (s = panel_enc(EN_SELECT)) != 0) {   /* (2.7.2) SELECT: the punch-in FX fade (GLO > ... ), not the
                                                               * tempo while FX is held; shown top right (layer_screen_draw) */
        song.g[G_FXFADE] = (int16_t)clamp(song.g[G_FXFADE] + s, 0, 15);
        ui.layer_used = 1;
    }
}

/* --------------------------------------------------------- drawing --- */
/* 16 tiles (the white keys, 4 x 4) under a title band, the knobs' dials at the bottom */
typedef struct {
    char lab[8];
    uint16_t bg, fg, top;        /* fill, text, the 3-pixel top band (0 = none) */
    uint8_t marks;               /* small marks under the label (a ratchet), 0 = none */
    uint8_t tag;                 /* a dot in the top right corner (a nudge or a lock on the step), 0 = none */
    uint8_t cond;                /* top left: the step's fill condition (FC_FILL an "F", FC_NOFILL an "x"), 0 = none */
} tile_t;

UI_SMALL static void tiles_draw(const tile_t *tl, uint32_t *cache)
{
    uint32_t r, c, sig = 7u;
    for (r = 0; r < 16u; r++)
        sig = studio_hash(sig * 31u + tl[r].bg * 3u + tl[r].fg * 5u + tl[r].top * 7u + tl[r].marks + tl[r].tag * 11u + tl[r].cond * 13u,
                          tl[r].lab);
    if (!ui.force && sig == *cache)
        return;
    *cache = sig;
    for (r = 0; r < 4u; r++) {
        cv_begin(240, 36, C_BLACK);
        for (c = 0; c < 4u; c++) {
            const tile_t *t = &tl[r * 4u + c];
            int32_t x = 2 + (int32_t)c * 60;
            uint32_t m;
            cv_rect(x, 2, 56, 32, t->bg);
            if (t->top)
                cv_rect(x, 2, 56, 3, t->top);
            te_text_c(x + 28, 9, t->lab, t->fg);
            for (m = 0; m < t->marks; m++)
                cv_rect(x + 22 + (int32_t)m * 5, 27, 3, 3, t->fg);
            if (t->tag)
                cv_rect(x + 50, 7, 3, 3, t->fg);
            if (t->cond == FC_FILL) {                   /* an F, 5 x 7: plays in a fill only */
                cv_rect(x + 4, 7, 2, 7, t->fg);
                cv_rect(x + 4, 7, 5, 2, t->fg);
                cv_rect(x + 4, 10, 4, 2, t->fg);
            } else if (t->cond == FC_NOFILL) {          /* an x, 7 x 7: silent in a fill */
                int32_t d;
                for (d = 0; d < 6; d++) {
                    cv_rect(x + 4 + d, 7 + d, 2, 2, t->fg);
                    cv_rect(x + 9 - d, 7 + d, 2, 2, t->fg);
                }
            }
        }
        cv_blit(0, 40 + r * 36);
    }
}

/* the punch layer (2.6): the 27 keys as a keyboard, four rows of four white keys (as the other layers' 16
 * tiles) with the black keys over them, between the white keys they sit between (the one after the
 * row's last white key at its right end); a held effect lit white */
#define PT_BW 52                                        /* a black key's tile */
UI_SMALL static void punch_tiles_draw(const tile_t *tl, uint32_t *cache)
{
    uint32_t r, c, i, sig = 11u;
    for (i = 0; i < PUNCH_NFX; i++)
        sig = studio_hash(sig * 31u + tl[i].bg * 3u + tl[i].fg * 5u + tl[i].top * 7u, tl[i].lab);
    if (!ui.force && sig == *cache)
        return;
    *cache = sig;
    for (r = 0; r < 4u; r++) {
        cv_begin(240, 36, C_BLACK);
        for (c = 0; c < 4u; c++) {                      /* the white keys */
            const tile_t *t = &tl[r * 4u + c];
            int32_t x = 2 + (int32_t)c * 60;
            cv_rect(x, 19, 56, 17, t->bg);
            if (t->top)
                cv_rect(x, 19, 56, 2, t->top);
            te_text_c(x + 28, 20, t->lab, t->fg);
        }
        for (i = 16u; i < PUNCH_NFX; i++) {             /* the black keys of this row */
            const tile_t *t = &tl[i];
            int32_t w = punch_key(PUNCH_BLACK[i - 16u] - 1u), x;   /* the white key before it */
            if ((uint32_t)w / 4u != r)
                continue;
            x = w % 4 < 3 ? 60 * (w % 4 + 1) - PT_BW / 2 : 238 - PT_BW;
            if (t->bg == C_BLACK)
                cv_rect(x, 0, PT_BW, 17, TE_G2);         /* an outline: a black key on the black screen */
            cv_rect(x + 1, 1, PT_BW - 2, 15, t->bg);
            te_text_c(x + PT_BW / 2, 1, t->lab, t->fg);
        }
        cv_blit(0, 40 + r * 36);
    }
}

#if SMK_MESH_BUILD
static void mz_fit_s(char *o, const char *t, int32_t w)   /* t cut to w pixels of FONT_S, at the last whole word */
{
    uint32_t n;
    str_cpy(o, t, 40);
    n = str_len(o);
    if (text_w(&FONT_S, o) <= w)
        return;
    while (n && text_w(&FONT_S, o) > w) {
        while (n && o[n - 1u] != ' ')
            n--;
        while (n && o[n - 1u] == ' ')
            n--;
        o[n] = 0;
    }
}
#endif
static char hdr_r[12] = "";                              /* (2.7.2) a value shown top right of a layer's header (FX: the fade) */
UI_SMALL static void layer_title(const char *name, const char *sub, uint16_t col, uint32_t *cache)
{
    uint32_t locked = ly_lock != LY_PLAY;
#if BOARD_SMK37
    uint32_t sig = studio_hash(studio_hash(col, name), sub) + (ui.msg_t ? studio_hash(3u, ui.msg) : 0u) + locked * 7919u +
                   studio_hash(104729u, hdr_r) + (ui.layer == LY_FX) * (pk_keys * 31u + song.sel + 1u) * 6007u;
#else
    uint32_t sig = studio_hash(studio_hash(col, name), sub) + (ui.msg_t ? studio_hash(3u, ui.msg) : 0u) + locked * 7919u +
                   (locked ? 0u : studio_hash(104729u, hdr_r));
#endif
    if (!ui.force && sig == *cache)
        return;
    *cache = sig;
    cv_begin(240, 40, C_BLACK);
#if SMK_MESH_BUILD
    {   /* (mesh-ui-spec.md 1a) the name a tag in the layer's colour, LOCK a white tag beside it, the readout right
         * (Medium, its label Regular), the sub line (or a message) under them */
        const char *v = hdr_r, *p;
        int32_t x = (int32_t)text_w(&FONT_M, name) + 10;
        char lab[12];
        cv_rect(0, 0, x, 20, col);
        cv_text(5, 1, &FONT_M, name, C_BLACK);
        if (locked) {
            int32_t w = (int32_t)text_w(&FONT_M, "LOCK") + 10;
            cv_rect(x + 4, 0, w, 20, C_WHITE);
            cv_text(x + 9, 1, &FONT_M, "LOCK", C_BLACK);
            x += w + 4;
        }
        if (ui.layer == LY_FX) {                          /* the punch page: what the keys play (K5) */
            char tb[3] = {'T', (char)('1' + song.sel % NTRK), 0};
            const char *bt = pk_keys ? tb : "FX";
            int32_t w = (int32_t)text_w(&FONT_M, bt) + 10;
            cv_rect(x + 4, 0, w, 20, pk_keys ? TE_COL[song.sel & 3u] : TE_G4);
            cv_text(x + 9, 1, &FONT_M, bt, C_BLACK);
        }
        if (hdr_r[0]) {
            int32_t w;
            for (p = hdr_r; *p; p++)
                if (*p == ' ')
                    v = p + 1;
            str_cpy(lab, hdr_r, v > hdr_r ? (uint32_t)(v - hdr_r) : 1u);
            w = (int32_t)text_w(&FONT_M, v);
            cv_text(236 - w, 1, &FONT_M, v, col);
            if (lab[0])
                cv_text(236 - w - 5 - (int32_t)text_w(&FONT_S, lab), 1, &FONT_S, lab, TE_G3);
        }
        {
            char sb[40];
            mz_fit_s(sb, ui.msg_t ? ui.msg : sub, 232);
            cv_text(4, 21, ui.msg_t ? &FONT_M : &FONT_S, sb, ui.msg_t ? C_WHITE : TE_G3);
        }
    }
#else
    cv_text(4, 2, &FONT_L, name, col);
#endif
#if SMK_MESH_BUILD
#elif BOARD_SMK37
    {   /* the line beside the name stops short of the readout (2026-11-11: the stem punch-in page's ran under FADE) */
        const char *t = ui.msg_t ? ui.msg : sub, *p;
        int32_t xs = 4 + (int32_t)text_w(&FONT_L, name) + 10, xr = 240, w;
        char sb[32];
        if (hdr_r[0]) {
            const char *v = hdr_r;
            char lab[12];
            for (p = hdr_r; *p; p++)
                if (*p == ' ')
                    v = p + 1;
            str_cpy(lab, hdr_r, v > hdr_r ? (uint32_t)(v - hdr_r) : 1u);
            xr = 236 - (int32_t)text_w(&FONT_L, v) - (lab[0] ? 6 + (int32_t)text_w(&FONT_S, lab) : 0);
        }
        w = (xr - 6 - xs) / 8;                            /* (FONT_S: 8 wide) */
        str_cpy(sb, t, w <= 0 ? 1u : w + 1 > (int32_t)sizeof sb ? (uint32_t)sizeof sb : (uint32_t)w + 1u);
        for (p = sb; *p; p++)
            ;
        if (t[p - sb]) {                                  /* (cut: at the last word that fits whole) */
            char *q = sb + (p - sb);
            while (q > sb && *q != ' ')
                q--;
            while (q > sb && q[-1] == ' ')
                q--;
            *q = 0;
        }
        cv_text(xs, 18, &FONT_S, sb, ui.msg_t ? C_WHITE : TE_G3);
    }
#else
    cv_text(4 + text_w(&FONT_L, name) + 10, 18, &FONT_S, ui.msg_t ? ui.msg : sub, ui.msg_t ? C_WHITE : TE_G3);
#endif
#if SMK_MESH_BUILD
#elif BOARD_SMK37
    /* SMK-37: the readout (FX: the fade) large in the layer's colour, its label small beside it, and LOCK a badge at the
     * top centre, so a locked layer still shows the readout (the owner: the fade was too easy to miss under LOCK) */
    if (hdr_r[0]) {
        const char *v = hdr_r, *p;
        char lab[12];
        int32_t w;
        for (p = hdr_r; *p; p++)
            if (*p == ' ')
                v = p + 1;                                /* (the value: after the last space) */
        str_cpy(lab, hdr_r, v > hdr_r ? (uint32_t)(v - hdr_r) : 1u);   /* (the label: before it, the space dropped) */
        w = (int32_t)text_w(&FONT_L, v);
        cv_text(236 - w, 4, &FONT_L, v, col);
        if (lab[0])
            cv_text(236 - w - 6 - (int32_t)text_w(&FONT_S, lab), 4, &FONT_S, lab, TE_G3);
    }
    if (locked) {                                         /* locked open: any button lets it go */
        int32_t w = (int32_t)text_w(&FONT_S, "LOCK") + 8;
        cv_rect(120 - w / 2, 1, w, 16, C_WHITE);
        cv_text(124 - w / 2, 1, &FONT_S, "LOCK", C_BLACK);
    }
    if (ui.layer == LY_FX) {                              /* the punch page: what the keys play (K5), beside LOCK */
        char tb[3] = {'T', (char)('1' + song.sel % NTRK), 0};
        const char *bt = pk_keys ? tb : "FX";
        int32_t w = (int32_t)text_w(&FONT_S, bt) + 8, x = locked ? 120 + ((int32_t)text_w(&FONT_S, "LOCK") + 8) / 2 + 4
                                                                     : 120 - w / 2;
        cv_rect(x, 1, w, 16, pk_keys ? TE_COL[song.sel & 3u] : col);
        cv_text(x + 4, 1, &FONT_S, bt, C_BLACK);
    }
#else
    if (locked) {                                         /* locked open (HOME): any button lets it go */
        int32_t w = (int32_t)text_w(&FONT_S, "LOCK") + 8;
        cv_rect(236 - w, 4, w, 15, C_WHITE);
        cv_text(240 - w, 4, &FONT_S, "LOCK", C_BLACK);
    } else if (hdr_r[0]) {                                /* (2.7.2) a right-aligned readout (FX: the fade), like a knob's */
        cv_text(236 - text_w(&FONT_S, hdr_r), 4, &FONT_S, hdr_r, TE_G3);
    }
#endif
    cv_rect(0, 38, 240, 1, TE_G1);
    cv_blit(0, 0);
}

UI_SMALL static const char *lock_label(const track_t *t, uint32_t id)   /* the lock parameter's name, lower case */
{
    static char b[8];
    te_lower(b, track_desc(t, id % P_COUNT)->label, 8);
    return b;
}

static uint8_t layer_shown;                              /* the screen holds a layer (or a hold) */
static const char *layer_sub_shown = "";                 /* the sub line last drawn (the host tests read it) */
#if BOARD_SMK37
/* page 2's screen (the owner's layout, 2026-11-20, second round): the header (BEAT REPEAT, LOCK and the keys' track as
 * the punch page shows them, the knobs' track), K1..K8 as printed in two rows of four (the K tag in the knob's colour,
 * the one turned last outlined), the pads as they sit in two rows of eight: PUNCH and REPEAT on top, KNOBS SET and MUTE
 * below, each a shaded cell (a REPEAT cell white while it repeats, a short grey pulse each INTERVAL). Each band redrawn
 * only when what it shows changes */
static uint8_t pg2_vis;                                 /* page 2 is what the screen holds */
static void pg2_val(char *b, uint32_t si, const uint8_t *s)
{
    static const char *const GN[9] = {"1/4", "1/6", "1/8", "1/12", "1/16", "1/24", "1/32", "1/48", "1/64"};
    b[0] = 0;
    switch (si) {
    case BR_OFS: fmt_int(b, s[BR_OFS]); str_cpy(b + str_len(b), "/16", 4); break;
    case BR_IVAL: str_cpy(b, BR_IVN[s[BR_IVAL] & 7u], 8); break;
    case BR_GRID: str_cpy(b, GN[s[BR_GRID] % 9u], 6); break;
    case BR_CHANCE: case BR_DECAY: fmt_int(b, s[si]); str_cpy(b + str_len(b), " %", 3); break;
    case BR_GATE: fmt_int(b, s[BR_GATE]); str_cpy(b + str_len(b), "/16", 4); break;
    case BR_PITCH: if (s[BR_PITCH]) b[0] = '-', b[1] = 0; fmt_int(b + str_len(b), s[BR_PITCH]); str_cpy(b + str_len(b), " st", 4); break;
    default: fmt_int(b, s[si]); break;
    }
}
UI_SMALL static void pg2_screen(void)
{
    static uint32_t sig_h, sig_k[8], sig_p, sig_c[16];
    static const char *const NAME[8] = {"INTVL", "OFFSET", "GRID", "CHANCE", "GATE", "DECAY", "PITCH", "WET/DRY"};
    static const char *const TN[NTRK] = {"T1", "T2", "T3", "DR"};
    uint32_t k = br_ksel % NTRK, i, all = (pg2_hold >> k) & 1u, locked = ly_lock != LY_PLAY, sig;
    const uint8_t *s = br_s[k];
    char v[12];
    uint16_t col = TE_COL[k];
    if (!pg2_vis) {                                     /* (just opened: everything anew) */
        lcd_fill(0, 0, 240, 240, C_BLACK);
        sig_h = sig_p = 0;
        memset(sig_k, 0, sizeof sig_k), memset(sig_c, 0, sizeof sig_c);
        pg2_vis = 1;
    }
    /* the header: BEAT REPEAT, LOCK and the keys' track at the centre (as the punch page), the knobs' track right */
    sig = k * 7u + all * 131u + col + locked * 7919u + (pk_keys * 31u + song.sel + 1u) * 6007u;
    if (sig != sig_h) {
        char tb[3] = {'T', (char)('1' + song.sel % NTRK), 0};
        const char *bt = pk_keys ? tb : "FX", *tr = all ? "ALL" : k == TRK_DRUM ? "DRUMS" : TN[k];
        int32_t w = (int32_t)text_w(&FONT_S, bt) + 8, x = locked ? 120 + ((int32_t)text_w(&FONT_S, "LOCK") + 8) / 2 + 4
                                                                     : 120 - w / 2;
        sig_h = sig;
        cv_begin(240, 24, C_BLACK);
        cv_text(4, 3, &FONT_S, "REPEAT", C_HI);
        if (locked) {
            int32_t lw = (int32_t)text_w(&FONT_S, "LOCK") + 8;
            cv_rect(120 - lw / 2, 2, lw, 16, C_WHITE);
            cv_text(124 - lw / 2, 2, &FONT_S, "LOCK", C_BLACK);
        }
        cv_rect(x, 2, w, 16, pk_keys ? TE_COL[song.sel & 3u] : TE_DRUM);
        cv_text(x + 4, 2, &FONT_S, bt, C_BLACK);
        cv_text(236 - (int32_t)text_w(&FONT_S, tr), 3, &FONT_S, tr, all ? C_WHITE : col);
        cv_rect(0, 22, 240, 1, TE_G1);
        cv_blit(0, 0);
    }
    /* K1..K8: two rows of four cells, 60 x 54 (25 .. 132); each redrawn alone, when its own content changes */
    for (i = 0; i < 8u; i++) {
        uint32_t lit = PG2_K[i] == pg2_last;
        int32_t x = (int32_t)(i % 4u) * 60;
        char kt[3] = {'K', (char)('1' + i), 0};
        pg2_val(v, PG2_K[i], s);
        sig = studio_hash(i * 977u + lit * 101u + (lit ? col : 0u) + 1u, v);
        if (sig == sig_k[i])
            continue;
        sig_k[i] = sig;
        cv_begin(60, 54, C_BLACK);
        cv_rect(1, 0, 58, 53, lit ? col : TE_G2);              /* (the outline: the cell's edge) */
        cv_rect(2, 1, 56, 51, lit ? TE_G2 : TE_G1);
        cv_rect(4, 3, 20, 15, TE_COL[i & 3u]);                 /* the K tag in the knob's colour */
        cv_text(6, 2, &FONT_S, kt, C_BLACK);
        cv_text(5, 18, &FONT_S, NAME[i], lit ? C_WHITE : C_AMB);
        cv_text(5, 34, &FONT_S, v, lit ? C_WHITE : C_HI);
        cv_blit((uint32_t)x, 25u + (i / 4u) * 54u);
    }
    /* the pads, as they sit: two rows of eight cells 30 x 30 (each alone), the groups named above and below */
    if (!sig_p) {
        sig_p = 1;
        cv_begin(240, 16, C_BLACK);
        cv_text(60 - (int32_t)text_w(&FONT_S, "PUNCH") / 2, 0, &FONT_S, "PUNCH", C_AMB);
        cv_text(180 - (int32_t)text_w(&FONT_S, "REPEAT") / 2, 0, &FONT_S, "REPEAT", C_AMB);
        cv_blit(0, 134);
        cv_begin(240, 16, C_BLACK);
        cv_text(60 - (int32_t)text_w(&FONT_S, "KNOBS SET") / 2, 0, &FONT_S, "KNOBS SET", C_AMB);
        cv_text(180 - (int32_t)text_w(&FONT_S, "MUTE") / 2, 0, &FONT_S, "MUTE", C_AMB);
        cv_blit(0, 222);
    }
    for (i = 0; i < 16u; i++) {
        uint32_t q = i & 3u, row = i / 8u, grp = (i / 4u) & 1u;
        uint32_t on = (br_on >> q) & 1u, run = on && br_ready && br[q].phase;
        uint32_t pulse = on && br_ready && !run && (uint32_t)(fm1_ms - br[q].pulse_ms) < 90u;
        uint16_t f = TE_G1, tc = C_DIM;
        if (!row && !grp && ((tp_sel >> q) & 1u))
            f = TE_COL[q], tc = C_BLACK;                           /* PUNCH: the stem punched */
        else if (!row && grp && (run || on))
            f = run ? C_WHITE : TE_COL[q], tc = C_BLACK;           /* REPEAT: on; white while it repeats */
        else if (!row && grp && pulse)
            f = TE_G4, tc = C_BLACK;                               /* (an INTERVAL) */
        else if (row && !grp && q == k)
            f = TE_COL[q], tc = C_BLACK;                           /* KNOBS SET: this track */
        else if (row && grp && ((br_mute >> q) & 1u))
            f = TE_RED, tc = C_WHITE;                              /* MUTE */
        sig = (uint32_t)f * 65537u + tc + 2u;       /* (never 0, the "not drawn" mark: + 1 made white on black 0, so a
                                                     * REPEAT cell repeating as the page opened stayed black) */
        if (sig == sig_c[i])
            continue;
        sig_c[i] = sig;
        cv_begin(30, 30, C_BLACK);
        cv_rect(1, 0, 28, 30, TE_G2);
        cv_rect(2, 1, 26, 28, f);
        cv_text(15 - (int32_t)text_w(&FONT_S, TN[q]) / 2, 7, &FONT_S, TN[q], tc);
        cv_blit((i % 8u) * 30u, 152u + row * 34u);
    }
}
#endif
UI_SMALL static void layer_screen_draw(void)
{
    static uint32_t head, tiles, foot;
    static tile_t tl[PUNCH_NFX];                        /* 16 (the punch layer: 27) */
    static char v[4][10], sub[24];
    const char *lab[4] = {"", "", "", ""}, *val[4] = {v[0], v[1], v[2], v[3]};
    int32_t ratio[4] = {-1, -1, -1, -1};
    uint32_t i, layer = ui.layer, sel = song.sel;
    track_t *t = TSEL;
    uint16_t col = TE_COL[sel & 3u];
#if SMK_MESH_BUILD
    if (layer == LY_FX) {                               /* (Mesh: both punch pages in its own look, mesh_ui.c) */
        layer_shown = 1;
        pg2_vis = 0;
        mesh_punch_draw();
        return;
    }
#endif
#if BOARD_SMK37
    if (layer == LY_FX && pg2_on) {                     /* page 2: its own screen */
        layer_shown = 1;
        pg2_screen();
        return;
    }
    if (pg2_vis) {                                      /* (back from page 2: the page anew) */
        pg2_vis = 0;
        layer_shown = 0;
    }
#endif
    if (!layer_shown) {
        lcd_fill(0, 0, 240, 240, C_BLACK);
        ui.force = 1;
        layer_shown = 1;
    }
    for (i = 0; i < 4u; i++)
        v[i][0] = 0;
    hdr_r[0] = 0;                                        /* (2.7.2) no header readout unless a layer sets one (FX: the fade) */
    memset(tl, 0, sizeof tl);
    for (i = 0; i < 16u; i++) {
        tl[i].bg = TE_G1;
        tl[i].fg = TE_G3;
    }
    str_cpy(sub, "track ", sizeof sub);
    sub[6] = (char)('1' + sel);
    sub[7] = 0;
    switch (layer) {
    case LY_FX:                                         /* the 27 punch-in effects: 16 white keys, 11 black */
        col = TE_DRUM;
#if BOARD_SMK37
        if (pg2_on) {                                   /* page 2 (smk_brep.h) */
            static const char *const TN[NTRK] = {"T1", "T2", "T3", "drums"};
            static const char *const GN[9] = {"1/4", "1/6", "1/8", "1/12", "1/16", "1/24", "1/32", "1/48", "1/64"};
            const uint8_t *bs = br_s[br_ksel % NTRK];
            uint32_t k = br_ksel % NTRK;
            for (i = 0; i < NTRK; i++) {
                int on = (br_on >> i) & 1u, run = on && br_ready && br[i].phase;
                str_cpy(tl[i].lab, TN[i], 8);
                tl[i].bg = (tp_sel >> i) & 1u ? TE_COL[i] : TE_G1;
                tl[i].fg = (tp_sel >> i) & 1u ? C_BLACK : TE_G3;
                str_cpy(tl[4u + i].lab, "rpt ", 8);
                str_cpy(tl[4u + i].lab + 4, i == TRK_DRUM ? "dr" : TN[i], 4);
                tl[4u + i].bg = run ? C_WHITE : on ? TE_COL[i] : TE_G1;
                tl[4u + i].fg = run || on ? C_BLACK : TE_G3;
                str_cpy(tl[8u + i].lab, "set ", 8);
                str_cpy(tl[8u + i].lab + 4, i == TRK_DRUM ? "dr" : TN[i], 4);
                tl[8u + i].bg = i == k ? TE_COL[i] : TE_G1;
                tl[8u + i].fg = i == k ? C_BLACK : TE_G3;
                str_cpy(tl[12u + i].lab, (br_mute >> i) & 1u ? "muted" : "mute", 8);
                tl[12u + i].bg = (br_mute >> i) & 1u ? TE_RED : TE_G1;
                tl[12u + i].fg = (br_mute >> i) & 1u ? C_WHITE : TE_G3;
            }
            str_cpy(sub, BR_IVN[bs[BR_IVAL] & 7u], sizeof sub);   /* ALGORITHM, PRESETS, the volume knob, SELECT */
            str_cpy(sub + str_len(sub), " ", 2);
            str_cpy(sub + str_len(sub), GN[bs[BR_GRID] % 9u], 6);
            str_cpy(sub + str_len(sub), " -", 3);
            fmt_int(sub + str_len(sub), bs[BR_PITCH]);
            str_cpy(sub + str_len(sub), "st +", 5);
            fmt_int(sub + str_len(sub), bs[BR_OFS]);
            str_cpy(sub + str_len(sub), "/16", 4);
            str_cpy(hdr_r, "rpt ", sizeof hdr_r);
            str_cpy(hdr_r + 4, k == TRK_DRUM ? "drums" : TN[k], 6);
            lab[0] = "chance", lab[1] = "gate", lab[2] = "decay", lab[3] = "wet";
            fmt_int(v[0], bs[BR_CHANCE]);
            fmt_int(v[1], bs[BR_GATE]);
            str_cpy(v[1] + str_len(v[1]), "/16", 4);
            fmt_int(v[2], bs[BR_DECAY]);
            fmt_int(v[3], bs[BR_WD]);
            ratio[0] = bs[BR_CHANCE] * 10, ratio[1] = bs[BR_GATE] * 1000 / 64;
            ratio[2] = bs[BR_DECAY] * 10, ratio[3] = bs[BR_WD] * 10;
            col = TE_COL[k];
            break;
        }
#endif
        str_cpy(sub, thr_req == 3u ? "rev + echo throw" : thr_req == 2u ? "echo throw" : thr_req ? "rev throw" : "hold + key",
                sizeof sub);
#if BOARD_SMK37
        if (!thr_req)
            sub[0] = 0;                                 /* (the fade's readout, not a standing hint) */
#endif
#if BOARD_SMK37
        if (tp_page_ui()) {                             /* SMK-37 STEM FX: the effects on the stems, by kind */
            static const char *const TSHORT[TP_PAGE_N] = {"loop 4", "loop 8", "loop16", "loop32", "stutt", "rev",
                                                          "stop", "half", "loop8t", "gate", "rewind", "freeze"};
            static const char *const LBS[SQ_LB_N] = {"2bar", "1bar", "1/2b", "1/4", "1/8", "1/16"};
            static const char *const GRS[SQ_GRID_N] = {"4", "8", "16", "4.", "8.", "16."};
            if (!thr_req)
                sub[0] = 0;                             /* (the owner: no standing line here, it covered the fade) */
            if (sq_tempo_shown()) {                     /* a RAMP held: the tempo it is at */
                str_cpy(sub, "ramp ", sizeof sub);
                fmt_int(sub + 5, (int32_t)sq_tempo_shown());
                str_cpy(sub + str_len(sub), " bpm", 5);
            }
            for (i = 0; i < 16u; i++) {
                const uint8_t *k;
                int on;
                if (i >= TP_PAGE_N) {                   /* row 4: FLIP, LOOP BACK, RAMP UP / DOWN with their settings */
                    uint32_t q = i - TP_PAGE_N;
                    k = TP_KIND_RGB[TPK_SEQ];
                    on = (sq_held >> q) & 1u;
                    if (q == SQ_FLIP) {
                        str_cpy(tl[i].lab, "flip", 8);
                    } else if (q == SQ_LOOPBK) {
                        str_cpy(tl[i].lab, "lb ", 8);
                        str_cpy(tl[i].lab + 3, LBS[sq_lb % SQ_LB_N], 5);
                    } else {
                        str_cpy(tl[i].lab, q == SQ_UP ? "up " : "dn ", 8);
                        str_cpy(tl[i].lab + 3, GRS[sq_grid % SQ_GRID_N], 5);
                    }
                    tl[i].bg = on ? C_WHITE : RGB(k[0] * 3u >> 3, k[1] * 3u >> 3, k[2] * 3u >> 3);
                    tl[i].fg = on ? C_BLACK : C_WHITE;
                    tl[i].top = on ? 0 : RGB(k[0], k[1], k[2]);
                    continue;
                }
                k = TP_KIND_RGB[TP_PAGE_K[i]];
                on = punch.req == (int8_t)TP_PAGE[i];
                str_cpy(tl[i].lab, TSHORT[i], 8);
                tl[i].bg = on ? C_WHITE : RGB(k[0] * 3u >> 3, k[1] * 3u >> 3, k[2] * 3u >> 3);
                tl[i].fg = on ? C_BLACK : C_WHITE;
                tl[i].top = on ? 0 : RGB(k[0], k[1], k[2]);
            }
        } else
#endif
        for (i = 0; i < PUNCH_NFX; i++) {
            static const char *const PSHORT[PUNCH_NFX] = {"loop 4", "loop 8", "loop16", "loop32", "stutt", "rev", "stop",
                                                          "half", "low", "high", "phone", "crush", "alias", "gate", "echo",
                                                          "wobble", "k low", "k mid", "k high", "rewind", "oct up", "flange",
                                                          "pan", "freeze", "loop8t", "mono", "fade"};
            int on = punch.req == (int8_t)i, black = i >= 16u;
            str_cpy(tl[i].lab, PSHORT[i], 8);
            tl[i].bg = on ? C_WHITE : black ? C_BLACK : TE_G1;
            tl[i].fg = on ? C_BLACK : black ? TE_G3 : TE_G4;
            tl[i].top = on || black ? 0 : TE_DIM[i / 4u];
        }
        lab[0] = "filter", lab[1] = "dust", lab[2] = "duck", lab[3] = "trk flt";
        str_cpy(hdr_r, "fade ", sizeof hdr_r);          /* (2.7.2) SELECT sets the fade; shown top right */
        fmt_int(hdr_r + 5, song.g[G_FXFADE]);
        {
            const char *u;
            param_format(&GP[G_FILT], song.g[G_FILT], v[0], &u);
            te_lower(v[0], v[0], 8);
            fmt_int(v[1], song.g[G_DUST] * 100 / 127);
            fmt_int(v[2], song.g[G_DUCK] * 100 / 127);
            param_format(&TP[P_TFLT], t->p[P_TFLT], v[3], &u);
            te_lower(v[3], v[3], 8);
        }
        ratio[0] = (song.g[G_FILT] + 64) * 1000 / 127;
        ratio[1] = song.g[G_DUST] * 1000 / 127;
        ratio[2] = song.g[G_DUCK] * 1000 / 127;
        ratio[3] = (t->p[P_TFLT] + 64) * 1000 / 127;
        break;
    case LY_ERASE:
    case LY_ROLL: {                                     /* the keys' sounds: lit = held */
        uint32_t held = fm1_in.notes;
        int mute = layer == LY_ERASE && is_drum(t) && er_mute;   /* (2.6) EDIT + a black key: the mutes */
        col = layer == LY_ERASE ? TE_RED : col;
        str_cpy(sub, mute ? "mute: key = sound" : layer == LY_ERASE ? (song.playing ? "as it plays" : "every step") : "hold + key", sizeof sub);
        for (i = 0; i < 16u; i++) {
            uint32_t k = key_of_white(i), down = (held >> k) & 1u, present = 0, j;
            if (is_drum(t)) {
                str_cpy(tl[i].lab, LANE_SHORT[i], 8);
                for (j = 0; j < trk_len(t); j++)
                    present |= dstep_has(&t->dstep[j], i);
            } else {
                uint32_t n = kb_map(t, k);
                if (n == KB_SILENT) {
                    str_cpy(tl[i].lab, "-", 8);
                } else {
                    note_name(tl[i].lab, n);
                    for (j = 0; j < trk_len(t); j++)
                        if (t->step[j].time == ST_NOTE) {
                            uint32_t q;
                            for (q = 0; q < t->step[j].n; q++)
                                present |= t->step[j].note[q] == n;
                        }
                }
            }
            tl[i].bg = down ? (layer == LY_ERASE ? TE_RED : C_WHITE) : TE_G1;
            tl[i].fg = down ? C_BLACK : present ? C_WHITE : TE_G3;
            tl[i].top = present && !down ? (layer == LY_ERASE ? TE_RED : col) : 0;
            if (mute) {                                 /* MUTE: a muted sound white on red, "off" */
                uint32_t off = (drum_mute >> i) & 1u;
                tl[i].bg = off ? TE_RED : TE_G1;
                tl[i].fg = off ? C_WHITE : present ? C_WHITE : TE_G3;
                tl[i].top = 0;
                if (off)
                    str_cpy(tl[i].lab, "off", 8);
            }
        }
        if (layer == LY_ERASE && is_drum(t) && !mute && !undo.valid)
            str_cpy(sub, "black key: mute", sizeof sub);
        if (layer == LY_ERASE) {
            lab[0] = "shift", lab[1] = "length", lab[2] = is_drum(t) ? "" : "transp";
            str_cpy(v[0], "<  >", 8);
            fmt_int(v[1], t->p[P_SLEN]);
            str_cpy(v[2], is_drum(t) ? "" : "-  +", 8);
            if (!mute)
                str_cpy(sub, undo.valid ? (undo.undone ? "oct+ redo" : "oct- undo") : sub, sizeof sub);
        } else {
            lab[0] = "rate";
            str_cpy(v[0], N_ROLL[clamp(song.g[G_ROLL], 0, 4)], 8);
            ratio[0] = song.g[G_ROLL] * 250;
        }
        break;
    }
    case LY_STEP: {                                     /* the 16 steps of the page */
        uint32_t len = trk_len(t), page = ui.step_page;
        for (i = 0; i < 16u; i++) {
            uint32_t idx = page * 16u + i, on, lv = LV_NORM, rt = 0;
            if (idx >= len) {
                tl[i].bg = C_BLACK;
                continue;
            }
            if (is_drum(t)) {
                const dstep_t *d = &t->dstep[idx];
                on = dstep_has(d, pen_lane);
                if (on) {
                    lv = dstep_lvl(d, pen_lane);
                    rt = dstep_rat(d, pen_lane);
                }
            } else {
                const step_t *st = &t->step[idx];
                on = step_on(st);
                if (on) {
                    lv = st->lvl & 3u;
                    rt = st->rat & 3u;
                    note_name(tl[i].lab, st->note[0]);
                } else if (st->time == ST_TIE) {
                    str_cpy(tl[i].lab, "--", 8);
                }
            }
            if (!tl[i].lab[0])
                fmt_int(tl[i].lab, (int32_t)idx + 1);
            tl[i].bg = on ? (lv == LV_GHOST ? TE_DIM[sel & 3u] : lv == LV_SOFT ? TE_MID[sel & 3u] : lv == LV_HARD ? C_WHITE : col)
                          : TE_G1;
            tl[i].fg = on ? C_BLACK : TE_G3;
            tl[i].marks = (uint8_t)(on ? rt : 0u);
            tl[i].tag = (uint8_t)step_locked(t, idx);   /* a nudge or a lock on it */
            tl[i].cond = (uint8_t)(step_fill(t, idx) % 3u);   /* its fill condition */
            if (song.playing && idx == t->seq_idx)
                tl[i].top = C_WHITE;
            if ((ui.step_held >> i) & 1u)
                tl[i].top = TE_RED;
        }
        if (len > 16u) {
            char p[4] = {'1', '/', '1', 0};
            p[0] = (char)('1' + page);
            p[2] = (char)('0' + (len + 15u) / 16u);
            str_cpy(sub, "page ", sizeof sub);
            str_cpy(sub + 5, p, 4);
            if (is_drum(t))
                str_cpy(sub + 8, "  oct: page", sizeof sub - 8u);   /* (2.7.1: the black keys are the sounds) */
        } else if (is_drum(t)) {
            str_cpy(sub, "black keys: sound", sizeof sub);
        }
        lab[0] = is_drum(t) ? "sound" : "note";
        if (is_drum(t))
            str_cpy(v[0], LANE_SHORT[pen_lane], 8);
        else
            note_name(v[0], pen_note[0]);
        ratio[0] = is_drum(t) ? pen_lane * 1000 / 15 : pen_note[0] * 1000 / 127;
        if (ui.step_held) {                             /* the first step held: its nudge; the title: its lock */
            uint32_t id = ui.lock_par % P_COUNT, w, idx;
            int k;
            for (w = 0; w < 16u && !((ui.step_held >> w) & 1u); w++)
                ;
            idx = (page * 16u + w) % NSTEP;
            lab[1] = is_drum(t) ? "level" : "vel", lab[2] = "ratchet", lab[3] = "nudge";
            str_cpy(v[1], "-  +", 8);
            if (!is_drum(t)) {                          /* (2.6) the first held step's velocity */
                const step_t *st = &t->step[idx];
                if (step_on(st)) {
                    fmt_int(v[1], (int32_t)step_vel_shown(st));
                    ratio[1] = (int32_t)step_vel_shown(st) * 1000 / 127;
                } else {
                    str_cpy(v[1], "--", 8);
                }
            }
            str_cpy(v[2], "x1 x4", 8);
            {
                int32_t m = t->micro[idx];
                if (m > 0) {
                    v[3][0] = '+';
                    fmt_int(v[3] + 1, m);
                } else {
                    fmt_int(v[3], m);
                }
                ratio[3] = (m - MICRO_MIN) * 1000 / (MICRO_MAX - MICRO_MIN);
            }
            str_cpy(sub, "lock ", sizeof sub);          /* "lock flt +12" / "lock flt --" (PRESETS, ALGORITHM) */
            str_cpy(sub + 5, lock_label(t, id), 8);
            str_cpy(sub + str_len(sub), " ", 2);
            k = lock_find(t, idx, id, 0);
            if (k >= 0) {
                const char *u;
                char b[8];
                param_format(lock_desc(t, id), t->lock[k].val, b, &u);
                te_lower(sub + str_len(sub), b, 8);
            } else {
                str_cpy(sub + str_len(sub), "--", 3);
            }
        } else {
            lab[1] = "div", lab[2] = "swing", lab[3] = "steps";
            str_cpy(v[1], N_SDIV[t->p[P_SDIV] % NDIV_STEP], 8);
            swing_str(v[2], t->p[P_SSWING]);
            fmt_int(v[3], t->p[P_SLEN]);
            ratio[1] = t->p[P_SDIV] * 1000 / (NDIV_STEP - 1);
            ratio[2] = t->p[P_SSWING] * 10;
            ratio[3] = (t->p[P_SLEN] - 1) * 1000 / 63;
        }
        break;
    }
    case LY_SCALE: {                                    /* the white keys' notes / chords; the root lit */
        uint32_t root = (uint32_t)trk[0].p[P_ROOT] % 12u, mask = SCALE_MASK[clamp(trk[0].p[P_SCALE], 0, NSCALES - 1)];
        col = TE_COL[1];
        str_cpy(sub, "key: ", sizeof sub);
        str_cpy(sub + 5, N_NOTE[root], 4);
        str_cpy(sub + str_len(sub), " ", 2);
        te_lower(sub + str_len(sub), N_SCALE[clamp(trk[0].p[P_SCALE], 0, NSCALES - 1)], 8);
        for (i = 0; i < 16u; i++) {
            uint32_t k = key_of_white(i), pc = (53u + k) % 12u, in = (mask >> ((pc + 12u - root) % 12u)) & 1u;
            if (!is_drum(t) && t->p[P_CHORD]) {       /* chord mode: the chord this key plays (the i chord lit) */
                uint8_t c[4];
                uint32_t n = kb_map(t, k), m;
                if (n != KB_SILENT && (m = chord_notes(t, n, c)) != 0u) {
                    uint32_t third = m > 1u ? (uint32_t)(c[1] - c[0]) : 4u;
                    str_cpy(tl[i].lab, N_NOTE[c[0] % 12u], 8);
                    if (t->p[P_CHORD] == 5)
                        str_cpy(tl[i].lab + str_len(tl[i].lab), "5", 2);
                    else if (third == 3u)
                        str_cpy(tl[i].lab + str_len(tl[i].lab), "m", 2);
                    pc = c[0] % 12u;
                    in = 1;
                }
            } else {
                str_cpy(tl[i].lab, N_NOTE[pc], 8);
            }
            tl[i].bg = pc == root ? col : TE_G1;
            tl[i].fg = pc == root ? C_BLACK : in ? C_WHITE : TE_G2;
        }
        lab[0] = "chord", lab[1] = "scale", lab[2] = "keys", lab[3] = "transp";
        te_lower(v[0], N_CHORD[clamp(t->p[P_CHORD], 0, 5)], 8);
        te_lower(v[1], N_SCALE[clamp(trk[0].p[P_SCALE], 0, NSCALES - 1)], 8);
        te_lower(v[2], N_QUANT[clamp(t->p[P_QUANT], 0, 2)], 8);
        fmt_int(v[3], t->p[P_TRANS]);
        if (is_drum(t))
            v[0][0] = v[2][0] = v[3][0] = 0;
        ratio[0] = t->p[P_CHORD] * 200;
        ratio[1] = trk[0].p[P_SCALE] * 1000 / (NSCALES - 1);
        ratio[2] = t->p[P_QUANT] * 500;
        ratio[3] = (t->p[P_TRANS] + 24) * 1000 / 48;
        break;
    }
    case LY_MIX: {                                      /* mute 1..4, solo 1..4, fill / fill bar, tap */
        col = C_WHITE;
        str_cpy(sub, "mute  solo  fill  tap", sizeof sub);
        for (i = 0; i < 4u; i++) {
            int m = trk[i].p[P_MUTE] != 0, so = (song.solo >> i) & 1u;
            str_cpy(tl[i].lab, "mute 1", 8);
            tl[i].lab[5] = (char)('1' + i);
            tl[i].bg = m ? TE_G2 : TE_COL[i];
            tl[i].fg = m ? TE_G3 : C_BLACK;
            str_cpy(tl[4 + i].lab, "solo 1", 8);
            tl[4 + i].lab[5] = (char)('1' + i);
            tl[4 + i].bg = so ? C_WHITE : TE_G1;
            tl[4 + i].fg = so ? C_BLACK : TE_G3;
            tl[4 + i].top = TE_DIM[i];
        }
#if SMK_MESH_BUILD
        tl[3].lab[0] = tl[7].lab[0] = 0;                /* (no drum track) */
        tl[3].bg = tl[7].bg = TE_G1, tl[7].top = 0;
#endif
        str_cpy(tl[8].lab, "fill", 8);                  /* key 9: held = a fill; key 10: the next bar is one */
        tl[8].bg = fill_now ? C_WHITE : TE_G1;
        tl[8].fg = fill_now ? C_BLACK : TE_G4;
        str_cpy(tl[9].lab, "bar", 8);
        tl[9].bg = fill_bar_on ? C_WHITE : TE_G1;
        tl[9].fg = fill_bar_on ? C_BLACK : TE_G4;
        tl[9].top = fill_arm ? C_WHITE : 0;
        fmt_int(tl[15].lab, song.g[G_BPM]);
        tl[15].bg = song.playing && clk_pos < BEAT_U / 4u ? C_WHITE : TE_G2;
        tl[15].fg = tl[15].bg == C_WHITE ? C_BLACK : C_WHITE;
        str_cpy(tl[14].lab, "tap>", 8);
        tl[14].bg = C_BLACK;
        for (i = 0; i < 4u; i++) {
            uint32_t lv = trk_level(i);
            static const char *const L[4] = {"1", "2", "3", "4"};
            lab[i] = L[i];
            fmt_int(v[i], (int32_t)lv * 100 / 127);
            ratio[i] = (int32_t)lv * 1000 / 127;
        }
#if SMK_MESH_BUILD
        lab[3] = "", v[3][0] = 0, ratio[3] = -1;
#endif
        break;
    }
    case LY_SONG: {                                     /* A..D (playing lit, next one framed), store, modes */
        uint32_t ready = arrangement_ready();
        static const char *const SL[4] = {"A", "B", "C", "D"};
        col = C_WHITE;
        if (srec == 2u) {
            char b[8];
            str_cpy(sub, "rec ", sizeof sub);
            str_cpy(sub + 4, SL[srec_e[srec_n ? srec_n - 1u : 0u].scene & 3u], 2);
            str_cpy(sub + str_len(sub), " bar ", 6);
            fmt_int(b, srec_n ? srec_e[srec_n - 1u].bars + 1 : 1);
            str_cpy(sub + str_len(sub), b, 6);
        } else if (chain_taps >= 2u || chain_n) {
            chain_sub(sub, sizeof sub);                 /* "chain A B B C" */
        } else {
            str_cpy(sub, arrangement_enabled ? "song mode" : srec ? "rec armed" : "play  store", sizeof sub);
        }
        for (i = 0; i < 4u; i++) {                      /* (the chain's next entry framed as the one asked for) */
            int used = (ready >> i) & 1u, playing = live_sec == (int8_t)i && !arrangement_clock.running;
            int next = live_req == (int8_t)i ||
                       (chain_n && live_req < 0 && (chain_sec[((chain_i + 1u) % chain_n) % CHAIN_MAX] & 3u) == i);
            str_cpy(tl[i].lab, SL[i], 8);
            tl[i].bg = used ? (playing ? TE_COL[i] : TE_DIM[i]) : TE_G1;
            tl[i].fg = used ? C_BLACK : TE_G3;
            tl[i].top = next ? C_WHITE : 0;
            str_cpy(tl[4 + i].lab, "save A", 8);
            tl[4 + i].lab[5] = (char)('A' + i);
            tl[4 + i].bg = sec_armed == i + 1u ? TE_RED : TE_G1;
            tl[4 + i].fg = sec_armed == i + 1u ? C_BLACK : TE_G4;
            tl[4 + i].top = TE_DIM[i];
        }
        str_cpy(tl[12].lab, arrangement_enabled ? "song" : "loop", 8);
        tl[12].bg = arrangement_enabled ? C_WHITE : TE_G2;
        tl[12].fg = arrangement_enabled ? C_BLACK : C_WHITE;
        str_cpy(tl[13].lab, "rec", 8);
        tl[13].bg = srec == 2u ? TE_RED : TE_G1;
        tl[13].fg = srec == 2u ? C_BLACK : TE_RED;
        tl[13].top = srec == 1u ? TE_RED : 0;
        str_cpy(tl[15].lab, "chain", 8);
        tl[15].bg = TE_G1;
        tl[15].fg = TE_G4;
        break;
    }
    default:
        break;
    }
    layer_sub_shown = sub;
    layer_title(LAYER_NAME[layer % LY_COUNT], sub, col, &head);
    if (layer == LY_FX
#if BOARD_SMK37
        && !tp_page_ui() && !pg2_on                     /* (the stem page, page 2: tiles of the 16) */
#endif
       )
        punch_tiles_draw(tl, &tiles);
    else
        tiles_draw(tl, &tiles);
    {   /* (a message shows in the title: the dials stay) */
        uint8_t m = ui.msg_t;
        ui.msg_t = 0;
        te_dials(184, lab, val, ratio, layer * 7919u, &foot);
        ui.msg_t = m;
    }
}

/* HOLD to confirm: a ring fills while REC (clear the track) or SAVE (save the project) is held */
#define HOLD_CLEAR_MS 1300u                             /* after the 0.7 s that make REC a hold */
#define HOLD_SAVE_MS 1000u
UI_SMALL static void hold_screen_draw(void)
{
    static uint32_t cache;
    uint32_t span = ui.hold_kind == 1u ? HOLD_CLEAR_MS : HOLD_SAVE_MS, el = fm1_ms - ui.hold_t0;
    int32_t ratio = el >= span ? 1000 : (int32_t)(el * 1000u / span);
    uint32_t sig = ui.hold_kind * 7u + (uint32_t)ratio / 20u + ui.hold_trk * 131u;
    char b[24];
    if (!layer_shown) {
        lcd_fill(0, 0, 240, 240, C_BLACK);
        layer_shown = 1;
        cache = ~sig;
    }
    if (sig == cache && !ui.force)
        return;
    cache = sig;
    cv_begin(240, 124, C_BLACK);
    cv_text(120 - text_w(&FONT_L, ui.hold_kind == 1u ? "clear" : "save") / 2, 4, &FONT_L,
            ui.hold_kind == 1u ? "clear" : "save", ui.hold_kind == 1u ? TE_RED : C_WHITE);
    {   /* the ring: 36 px, 7 thick, filling clockwise from the top */
        int32_t a, rr, end = ratio * 1024 / 1000;
        for (a = 0; a < 1024; a += 2) {
            int32_t co = SINE[((uint32_t)a + 768u) & 1023u], si = SINE[(uint32_t)a & 1023u];   /* from 12 o'clock */
            uint16_t c = a <= end ? (ui.hold_kind == 1u ? TE_RED : C_WHITE) : TE_G2;
            for (rr = 30; rr <= 36; rr++)
                cv_pset(120 + ((si * rr) >> 15), 80 + ((co * rr) >> 15), c);
        }
    }
    cv_blit(0, 20);
    cv_begin(240, 60, C_BLACK);
    if (ui.hold_kind == 1u) {
        str_cpy(b, "track 1", sizeof b);
        b[6] = (char)('1' + ui.hold_trk);
    } else {
        str_cpy(b, "section A", sizeof b);
        b[8] = (char)('A' - 1 + clamp(song.g[G_SLOT], 1, 4));
    }
    te_text_c(120, 4, b, TE_G4);
    te_text_c(120, 30, "keep holding", TE_G3);
    cv_blit(0, 160);
}
