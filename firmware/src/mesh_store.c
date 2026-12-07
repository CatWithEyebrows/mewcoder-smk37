/* SPDX-License-Identifier: GPL-3.0-only */
/* Mewcoder Mesh: its own store (mesh-ui-spec.md §8; the clean break). SLOOP's store (FL_DATA's objects, the sample
 * slots) is never written by Mesh: fm1_flash_map.h's FL_STORE_OK is Mesh's windows only in this build, so a unit going
 * back to Mewcoder / Mewcoder + Harmoniser finds its projects as they were. Mesh's objects (storage.c st_sector):
 *   OBJ_MSET   0xB9000 / 0xBA000  the settings (panel, lights, the SMK-37 menu's, the wheels), the 8 user MS patches,
 *                                 PERFORM's assignments
 *   OBJ_MWORK  0xF3000 / 0xFE000  the working project (autosave: A / B, a power cut mid-save leaves the other whole)
 *   OBJ_MPROJ0 0xEB000 .. 0xF2FFF the 4 projects (A / B each)
 * A Mesh project: the globals, tracks 1 and 3 (the harmoniser's, the carrier's: SLOOP's track records until SEQ MS /
 * SEQ HARM, build 5), the Mesh IDs' own values (both patches inside), the vocoder's and harmoniser's settings. The first
 * boot takes SLOOP's settings and calibration (read only); never a SLOOP project. Included after project.c. */
#if !SMK_MESH_BUILD
#error "mesh_store.c: the Mesh build only"
#endif

#define MESH_SET_MAGIC 0x5445534Du                     /* "MSET" */
#define MESH_PRJ_MAGIC 0x314A504Du                     /* "MPJ1" */
typedef struct {
    char name[10];
    int16_t v[MID_MS_N];
} mesh_patch_t;
typedef struct {
    uint32_t magic, size;
    persist_t persist;
    smkset_t smk;
    smk_wcal_t wcal;
    mesh_patch_t pat[MESH_NPAT];
    uint8_t used;                                      /* bit k: user patch k saved */
    uint8_t perf[4], msperf[8], rsv[3];
    uint32_t sum;
} mesh_set_t;
typedef struct {
    uint32_t magic, size;
    char name[10];
    uint8_t sel, rsv;
    int16_t g[PROJ_NG];
    proj_trk_t t[2];                                   /* tracks 1 and 3 */
    int16_t mv[MESH_NV];
    char pname[2][10];                                 /* the CARRIER's and the LINE's names */
    vocset_t voc;
    ma_lane_t arp[2];                                  /* (build 3: the ARP's two lanes, their bars and PLAYED) */
    uint32_t sum;
} mesh_proj_t;
typedef struct {                                       /* a build 1 / 2 project (no ARP): read, the ARP at its defaults */
    uint32_t magic, size;
    char name[10];
    uint8_t sel, rsv;
    int16_t g[PROJ_NG];
    proj_trk_t t[2];
    int16_t mv[MESH_NV];
    char pname[2][10];
    vocset_t voc;
    uint32_t sum;
} mesh_proj1_t;
#define MPRJ_OLD ((uint32_t)sizeof(mesh_proj1_t))
#define MPRJ_REV 3u                                    /* mesh_proj_t.rsv: 1 = item 14's MS LEVEL (mprj_ok converts 0);
                                                         * 2 = item 8's slots, SWEEP FOLLOWS (before: 0s, defaults now);
                                                         * 3 = item 11's MAIN OUT (WET) */
_Static_assert(sizeof(mesh_set_t) <= ST_PAYLOAD_MAX && sizeof(mesh_proj_t) <= ST_PAYLOAD_MAX, "Mesh: one sector each");

static mesh_set_t mset __attribute__((section(".pool")));
static mesh_proj_t mprj __attribute__((section(".pool")));   /* (a capture / a load's staging) */
static uint32_t mset_hash, mwork_hash, mstore_ms, mstore_chk;
static uint8_t mset_dirty;
static uint8_t mprj_used;                              /* bit k: project k saved (read at boot) */
static char mz_pname[2][10] = {"INIT MS-20", "LINE FILTR"};   /* the open patches' names */

static uint32_t mst_sum(const void *p, uint32_t n) { return proj_hash(p, n - 4u); }

/* ------------------------------------------------------------------ patches --- */
/* the templates (§8: starting points, no factory library): the defaults with these set */
typedef struct { const char *name; uint8_t n; uint8_t id[6]; int8_t v[6]; } mesh_tpl_t;
static const mesh_tpl_t MESH_TPL[] = {
    {"INIT MS-20", 6, {MID_V2LVL, MID_HPCUT, MID_LPCUT, MID_LPPEAK, MID_LPEG, MID_E2SUS}, {90, 10, 70, 50, 50, 100}},
    {"INIT MS-10", 5, {MID_TYPE, MID_LPCUT, MID_LPPEAK, MID_LPEG, MID_E2SUS}, {1, 60, 70, 60, 90}},
    {"VSM201 SAW", 6, {MID_V1WAVE, MID_V1SCALE, MID_LPCUT, MID_LPPEAK, MID_E2SUS, MID_UNISON}, {1, 2, 127, 0, 127, 2}},
    {"LINE FILTR", 5, {MID_PATH, MID_VCAMODE, MID_EXTLVL, MID_LPCUT, MID_LPPEAK}, {1, 0, 100, 80, 60}},
    {"LINE FOLLW", 3, {MID_PATH, MID_VCAMODE, MID_ESPTHR}, {3, 1, 40}},
};
#define MESH_NTPL (sizeof MESH_TPL / sizeof MESH_TPL[0])
_Static_assert(MESH_NTPL == MESH_NTPL_N, "mesh_ui.h MESH_NTPL_N");
static void mesh_patch_get(mesh_patch_t *p, uint32_t base)      /* the open patch (base 0 CARRIER, MID_LINE) */
{
    uint32_t i;
    for (i = 0; i < MID_MS_N; i++)
        p->v[i] = (int16_t)mesh_get(base + i);
    str_cpy(p->name, mz_pname[base ? 1 : 0], sizeof p->name);
}
static void mesh_patch_put(const mesh_patch_t *p, uint32_t base)
{
    uint32_t i;
    for (i = 0; i < MID_MS_N; i++)
        mesh_set(base + i, p->v[i]);
    str_cpy(mz_pname[base ? 1 : 0], p->name, sizeof mz_pname[0]);
}
static void mesh_tpl_get(mesh_patch_t *p, uint32_t k)
{
    const mesh_tpl_t *t = &MESH_TPL[k % MESH_NTPL];
    uint32_t i;
    for (i = 0; i < MID_MS_N; i++)
        p->v[i] = MESH_MS[i].d.def;
    for (i = 0; i < t->n; i++)
        p->v[t->id[i]] = t->v[i];
    str_cpy(p->name, t->name, sizeof p->name);
}

/* ------------------------------------------------------------------ settings --- */
static void mset_fill(void)
{
    mset.magic = MESH_SET_MAGIC, mset.size = sizeof mset;
    persist_fill(&mset.persist);
    smkset_fill(&mset.smk);
    mset.wcal = wcal;
    memcpy(mset.perf, mesh_perf, sizeof mset.perf);
    memcpy(mset.msperf, mz_perf_ms, sizeof mset.msperf);
    mset.rsv[0] = (uint8_t)(0xA0u | (mesh_pcust & 1u));   /* (§11.6: AUTO / CUSTOM, CUSTOM's pairs; 0xA_ marks them, an
                                                         * older record's 0s read as AUTO, the default pairs) */
    mset.rsv[1] = (uint8_t)((mesh_pair[0] % PS_N) | (mesh_pair[1] % PS_N) << 4);
    mset.rsv[2] = (uint8_t)(mesh_pair[2] % PS_N);
    mset.sum = mst_sum(&mset, sizeof mset);
}
static void mset_apply(void)
{
    const persist_t *p = &mset.persist;
    if (p->magic == PERSIST_MAGIC) {
        settings.magic = SETTINGS_MAGIC;
        settings.palette = p->palette, settings.lowcut = p->lowcut, settings.zoom = p->zoom;
        if (p->panel.magic == PANEL_MAGIC)
            panel = p->panel;
        lights_from_word(p->lights);
        persist_saved = *p;
    }
    (void)smkset_take((const uint8_t *)&mset.smk, sizeof mset.smk);
    if (mset.wcal.magic == SMK_WCAL_MAGIC)
        wcal = mset.wcal;
    memcpy(mesh_perf, mset.perf, sizeof mesh_perf);
    memcpy(mz_perf_ms, mset.msperf, sizeof mz_perf_ms);
    if ((mset.rsv[0] & 0xF0u) == 0xA0u) {
        mesh_pcust = (uint8_t)(mset.rsv[0] & 1u);
        mesh_pair[0] = (uint8_t)((mset.rsv[1] & 15u) % PS_N), mesh_pair[1] = (uint8_t)((mset.rsv[1] >> 4) % PS_N);
        mesh_pair[2] = (uint8_t)((mset.rsv[2] & 15u) % PS_N);
    }
}
static void mset_save(void)
{
    mset_fill();
    if (mset.sum != mset_hash && st_save(OBJ_MSET, &mset, sizeof mset) == 0)
        mset_hash = mset.sum;
    mset_dirty = 0;
}

/* ------------------------------------------------------------------ projects --- */
static void mprj_capture(void)
{
    project_t *p = &autosave_buf;                      /* (SLOOP's autosave buffer: Mesh does not use it otherwise) */
    uint32_t i;
    proj_capture(p);
    memset(&mprj, 0, sizeof mprj);
    mprj.magic = MESH_PRJ_MAGIC, mprj.size = sizeof mprj;
    memcpy(mprj.g, p->g, sizeof mprj.g);
    mprj.sel = p->sel;
    mprj.t[0] = p->t[0], mprj.t[1] = p->t[VOC_TRK];
    for (i = 0; i < MESH_NV; i++)
        mprj.mv[i] = (int16_t)(mesh_id(i) ? mesh_get(i) : 0);
    memcpy(mprj.pname, mz_pname, sizeof mprj.pname);
    vocset_fill();
    mprj.voc = vocset;
    memcpy(mprj.arp, mal, sizeof mprj.arp);
    mprj.rsv = MPRJ_REV;
    mprj.sum = mst_sum(&mprj, sizeof mprj);
}
static int mprj_ok(void)
{
    int ok;
    if (mprj.magic == MESH_PRJ_MAGIC && mprj.size == MPRJ_OLD &&      /* (an older Mesh project: the ARP at its defaults) */
        ((const mesh_proj1_t *)(const void *)&mprj)->sum == mst_sum(&mprj, MPRJ_OLD)) {
        uint32_t l;
        for (l = 0; l < 2u; l++) {
            ma_defaults(l);
            mprj.arp[l] = mal[l];
        }
        mprj.size = sizeof mprj;
        mprj.sum = mst_sum(&mprj, sizeof mprj);
    }
    ok = mprj.magic == MESH_PRJ_MAGIC && mprj.size == sizeof mprj && mprj.sum == mst_sum(&mprj, sizeof mprj);
    if (ok && mprj.rsv < 1u) {                         /* (before item 14 MS LEVEL did nothing, saved at 100: the dry MS
                                                         * voice off beside the vocoder; VOC off, the voice it was, at VOC's
                                                         * level. LINE's 100 is track 2's LEVEL as it was) */
        mprj.mv[MID_LMS] = mprj.mv[MID_VOCON] ? 0 : mprj.mv[MID_LVOC];
        mprj.rsv = 1u;
    }
    if (ok && mprj.rsv < 2u) {                         /* (before item 8 the slots' IDs were nothing, saved as 0: LP CUT 0
                                                         * would shut a slot once placed) */
        uint32_t i;
        for (i = 0; i < MSL_N; i++)
            mprj.mv[MSL_ID(0, i)] = MESH_SL[i].d.def, mprj.mv[MSL_ID(1, i)] = MESH_SL[i].d.def;
        mprj.mv[MID_SWFOL] = 0;
        mprj.rsv = 2u;
    }
    if (ok && mprj.rsv < 3u) {                         /* (before item 11: MAIN OUT nothing; WET, the mix as it was) */
        mprj.mv[MID_MAIN] = 0;
        mprj.rsv = MPRJ_REV;
    }
    if (ok && mprj.rsv == MPRJ_REV)                    /* (converted or not: the sum as it now is) */
        mprj.sum = mst_sum(&mprj, sizeof mprj);
    return ok;
}
static void mprj_apply(int boot)                       /* mprj into the working project (a load: as SLOOP's, project_apply) */
{
    project_t *p = &autosave_buf;
    uint32_t i, f;
    proj_capture(p);                                   /* (what Mesh does not keep stays as it is) */
    memcpy(p->g, mprj.g, sizeof mprj.g);
    p->sel = mprj.sel;
    p->t[0] = mprj.t[0], p->t[VOC_TRK] = mprj.t[1];
    p->sum = proj_sum(p);
    if (boot) {                                        /* (at power-on: nothing plays yet, as autosave_resume) */
        f = irq_save();
        proj_apply(p, 1);
        irq_restore(f);
    } else {
        project_apply(p);                              /* (the transport stops, what sounds is released) */
    }
    song.sel = (uint8_t)(p->sel < NTRK ? p->sel : VOC_TRK);
    for (i = 0; i < MESH_NV; i++)
        if (mesh_id(i))
            mesh_set(i, mprj.mv[i]);
    memcpy(mz_pname, mprj.pname, sizeof mz_pname);
    mz_pname[0][9] = mz_pname[1][9] = 0;
    memcpy(mal, mprj.arp, sizeof mal);                 /* (after the IDs: the lanes whole, not only the selected one's) */
    (void)vocset_take((const uint8_t *)&mprj.voc, sizeof mprj.voc);
    ui.force = 1;
}
static int mprj_read(uint32_t obj)
{
    int n = st_load(obj, &mprj, sizeof mprj);
    return (n == (int)sizeof mprj || n == (int)MPRJ_OLD) && mprj_ok();
}
static int mesh_proj_used(uint32_t k) { return (mprj_used >> (k % MESH_NPRJ)) & 1u; }
static void mesh_proj_save(uint32_t k)
{
    if (song.playing || transport_req) {
        ui_message("STOP BEFORE SAVE");
        return;
    }
    mprj_capture();
    if (!flash_ok || st_save(OBJ_MPROJ0 + k % MESH_NPRJ, &mprj, sizeof mprj)) {
        ui_message("SAVE ERROR");
        return;
    }
    mprj_used |= (uint8_t)(1u << (k % MESH_NPRJ));
    {
        char b[4] = {(char)('1' + k % MESH_NPRJ), 0};
        ui_say("SAVED PROJECT ", b);
    }
}
static void mesh_proj_load(uint32_t k)
{
    char b[4] = {(char)('1' + k % MESH_NPRJ), 0};
    if (song.playing || transport_req) {
        ui_message("STOP BEFORE LOAD");
        return;
    }
    if (!flash_ok || !mprj_read(OBJ_MPROJ0 + k % MESH_NPRJ)) {
        ui_say("EMPTY PROJECT ", b);
        return;
    }
    mprj_apply(0);
    ui_say("LOADED PROJECT ", b);
}
static void mesh_proj_new(void)                        /* NEW: Mesh's defaults, the templates in both patches */
{
    mesh_patch_t t;
    mesh_defaults();
    mesh_tpl_get(&t, 2u);                              /* (CARRIER: VSM201 SAW, the plain carrier) */
    mesh_patch_put(&t, 0u);
    mesh_tpl_get(&t, 3u);                              /* (LINE: LINE FILTER) */
    mesh_patch_put(&t, MID_LINE);
    ui_message("NEW PROJECT");
}
/* the working project: saved when it changed, stopped, quiet, the panel idle (as SLOOP's autosave); BT held saves it
 * at once (stopped) */
static void mesh_work_save(int now)
{
    mprj_capture();
    if (!now && mprj.sum == mwork_hash)
        return;
    if (st_save(OBJ_MWORK, &mprj, sizeof mprj) == 0) {
        mwork_hash = mprj.sum;
        if (now)
            ui_message("PROJECT SAVED");
    } else if (now) {
        ui_message("SAVE ERROR");
    }
    mstore_ms = fm1_ms;
}
static void mesh_store_tick(void)                      /* main loop (in autosave_tick's place) */
{
    uint32_t now = fm1_ms;
    if (!flash_ok || song.playing || transport_req || rec_wait || ft_on || ui.menu ||
        now - ui_input_ms < AUTOSAVE_IDLE || now - mstore_ms < AUTOSAVE_GAP || now - mstore_chk < 1000u)
        return;
    mstore_chk = now;
    if (!audio_quiet())
        return;
    mset_fill();
    if (mset.sum != mset_hash || mset_dirty)
        mset_save();
    mesh_work_save(0);
}
static void mesh_store_save_now(void)                  /* BT held */
{
    if (song.playing || transport_req) {
        ui_message("STOP BEFORE SAVE");
        return;
    }
    mset_save();
    mesh_work_save(1);
}

/* ------------------------------------------------------------------ boot --- */
static void mesh_store_boot(void)                      /* after persist_boot (SLOOP's settings read, never written) */
{
    ms_init();                                          /* (the MS voice's states: .pool, not cleared at boot) */
    uint32_t k;
    mesh_init();
    mesh_proj_new();
    ui.msg_t = 0;
    if (!flash_ok)
        return;
    if (st_load(OBJ_MSET, &mset, sizeof mset) == (int)sizeof mset && mset.magic == MESH_SET_MAGIC &&
        mset.sum == mst_sum(&mset, sizeof mset)) {
        mset_apply();
        mset_hash = mset.sum;
    } else {                                           /* (the first boot: SLOOP's settings, now Mesh's) */
        memset(&mset, 0, sizeof mset);
        mset_dirty = 1;
    }
    for (k = 0; k < MESH_NPRJ; k++)
        if (mprj_read(OBJ_MPROJ0 + k))
            mprj_used |= (uint8_t)(1u << k);
    if (mprj_read(OBJ_MWORK)) {
        mprj_apply(1);
        mwork_hash = mprj.sum;
    }
    for (k = 0; k < NPART; k++)
        trk[k].engine = trk[k].eng_req;
}

/* ------------------------------------------------------------------ the browser's lists --- */
/* patches: the templates, then the user slots; projects: 1 .. 4 */
#define MESH_NBR_PAT (MESH_NTPL + MESH_NPAT)
static int mesh_pat_used(uint32_t k) { return k < MESH_NTPL || ((mset.used >> (k - MESH_NTPL)) & 1u); }
static void mesh_pat_name(uint32_t k, char *b)
{
    if (k < MESH_NTPL) {
        str_cpy(b, MESH_TPL[k].name, 12);
    } else if (mesh_pat_used(k)) {
        str_cpy(b, mset.pat[k - MESH_NTPL].name, 11);
    } else {
        str_cpy(b, "USER 0 -", 12);
        b[5] = (char)('1' + (k - MESH_NTPL));
    }
}
static void mesh_pat_load(uint32_t k, uint32_t base)
{
    mesh_patch_t t;
    if (k < MESH_NTPL)
        mesh_tpl_get(&t, k);
    else if (mesh_pat_used(k))
        t = mset.pat[k - MESH_NTPL];
    else
        return;
    mesh_patch_put(&t, base);
}
static void mesh_pat_save(uint32_t slot, uint32_t base) /* the open patch into user slot 0..7 */
{
    slot %= MESH_NPAT;
    mesh_patch_get(&mset.pat[slot], base);
    if (!mset.pat[slot].name[0] || str_eq(mset.pat[slot].name, "INIT MS-20"))
        str_cpy(mset.pat[slot].name, "USER 0", 7), mset.pat[slot].name[5] = (char)('1' + slot);
    mset.used |= (uint8_t)(1u << slot);
    mset_save();
    {
        char b[4] = {(char)('1' + slot), 0};
        ui_say("SAVED PATCH ", b);
    }
}
