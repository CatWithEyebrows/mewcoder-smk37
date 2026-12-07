/* SPDX-License-Identifier: GPL-3.0-only */
/* Mewcoder Mesh: the editor's protocol (mesh-ui-spec.md §9.1-9.2; web/MESH_PROTOCOL.md). Mesh's own: SLOOP's command
 * set is not carried over.
 *   F0 7D 4D 53 cmd args.. F7     (7D = non-commercial ID, "MS")
 * Values are 14 bit, two 7-bit bytes LSB first, offset by 8192 (ed_v / ed_rv); a Mesh ID is two bytes (id & 127,
 * id >> 7). The editor is driven by the ID table: DESC describes every ID (name, range, names, group, page, built), so
 * a new ID reaches the editor with no editor rewrite. Every SET goes through mesh_set, the knobs' path. Replies leave
 * on the port the request came from (usb.c, cable 1: the editor's port); CHANGED pushes on the WATCH's port.
 * Included by editor.c in the Mesh build (after mesh_ui.c, mesh_store.c). */
#if !SMK_MESH_BUILD
#error "mesh_proto.c: the Mesh build only"
#endif

enum { MP_INFO = 1, MP_DESC, MP_GET, MP_SET, MP_WATCH, MP_CHANGED, MP_PING,
       MP_PAT_LIST, MP_PAT_LOAD, MP_PAT_STORE, MP_PAT_GET, MP_PAT_PUT,          /* MS patches (the browser's) */
       MP_PRJ_LIST, MP_PRJ_LOAD, MP_PRJ_STORE,                                  /* projects */
       MP_PAT_RENAME, MP_PAT_ERASE,
       MP_LIVE, MP_MUTE };                                                      /* HOME / LIVE: the meters, MUTEs */
#define MP_OPEN 0x7Eu                                     /* PAT_GET: 0x7E the open CARRIER, 0x7F the open LINE */
#define MP_PROTO 1u                                       /* the protocol version INFO carries */

/* the editor's groups (its pages, §9.3): every ID belongs to one; web/test_mesh_editor.mjs checks that the editor
 * has a page for each name here (the CI coverage check, §9.1) */
enum { MPG_CARRIER, MPG_LINE, MPG_HOME, MPG_LEVELS, MPG_VOC, MPG_HARM, MPG_INPUT, MPG_SENDS, MPG_FX, MPG_STAGE,
       MPG_PERFORM, MPG_CHORD, MPG_SLOTS, MPG_ARP, MPG_OUT, MPG_N };
static const char *const MP_GROUP_NAME[MPG_N] = {"CARRIER", "LINE", "HOME", "LEVELS", "VOC", "HARM", "INPUT", "SENDS",
                                                 "FX", "STAGE", "PERFORM", "CHORD", "SLOTS", "ARP", "OUTPUTS"};
static const uint8_t MP_GROUP_GL[MID_GL_END - MID_GSWEEP] = {
    MPG_HOME,                                             /* GSWEEP */
    MPG_LEVELS, MPG_LEVELS, MPG_LEVELS, MPG_LEVELS,       /* LVOC LHARM LMS LLINE */
    MPG_VOC, MPG_VOC, MPG_VOC, MPG_VOC,                   /* VBYP VBRG VADD VFX */
    MPG_HARM, MPG_HARM, MPG_HARM, MPG_HARM,               /* HMIX HFB HVIN HFX */
    MPG_HARM, MPG_HARM, MPG_HARM,                         /* HMIC1-3 */
    MPG_INPUT, MPG_INPUT, MPG_INPUT,                      /* TRIML TRIMR DRY */
    MPG_SENDS, MPG_SENDS, MPG_SENDS, MPG_SENDS,           /* SVOC SHARM SMS FXRET */
    MPG_SLOTS, MPG_SLOTS,                                 /* SLOTA SLOTB */
    MPG_PERFORM, MPG_PERFORM, MPG_PERFORM, MPG_PERFORM,   /* PFADE PXFADE MLEN UNDO */
    MPG_HOME, MPG_HOME, MPG_HOME, MPG_HOME,               /* VOCON HARMON CHAIN ORDER */
    MPG_PERFORM, MPG_PERFORM,                             /* LOOPLEN BRGRID */
    MPG_FX, MPG_FX, MPG_FX, MPG_FX,                       /* RSIZE RDAMP DTIME DFDBK */
    MPG_FX, MPG_HARM,                                     /* DMIX HPITCH */
    MPG_CHORD, MPG_CHORD, MPG_CHORD,                      /* CHORD STRUM VLEAD */
    MPG_INPUT,                                            /* INPAIR */
    MPG_STAGE, MPG_STAGE, MPG_STAGE, MPG_STAGE,           /* SMODE STIME SLOW SHIGH */
    MPG_STAGE, MPG_STAGE,                                 /* SLIM SRATE */
    MPG_FX, MPG_HARM,                                     /* RRET HREV */
};
_Static_assert(sizeof MP_GROUP_GL == MID_GL_END - MID_GSWEEP, "MP_GROUP_GL: one group an ID (mesh_id.h MESH_GL)");

static uint32_t mp_group(uint32_t id)
{
    if (id < MID_LINE + MID_MS_N)
        return id >= MID_LINE ? MPG_LINE : MPG_CARRIER;
    if (id == MID_MSHARM)                                 /* (§11: the HARM page, and HOME ROUTING) */
        return MPG_HARM;
    if (id >= MID_ULAY && id < MID_RT_END)                /* (§11.6: USB LAYOUT, the pairs: OUTPUTS) */
        return MPG_OUT;
    if (id >= MID_IN1 && id < MID_RT_END)                 /* (the routes: INPUT, and the editor's HOME ROUTING) */
        return MPG_INPUT;
    if (id >= MID_ARP && id < MID_ARP + MA_N)
        return MPG_ARP;
    if (id >= MID_SLA0 && id < MID_END)                   /* the filter slots (item 8): A, B, SWEEP FOLLOWS */
        return MPG_SLOTS;
    if (id == MID_MAIN || id == MID_SPUNCH)               /* (item 11: the outputs, the pairs' punches) */
        return MPG_OUT;
    if (id >= MID_HI0)
        return MPG_SLOTS;
    return MP_GROUP_GL[(id - MID_GSWEEP) % (MID_GL_END - MID_GSWEEP)];
}
static uint32_t mp_page(uint32_t id)                      /* MS: its section (VOICE .. PATH / ESP, 7: SWEEP); ARP: 4 a page */
{
    if (id < MID_LINE + MID_MS_N)
        return (id & 0x3Fu) / 8u;
    if (id >= MID_ARP && id < MID_ARP + MA_N)
        return (id - MID_ARP) / 4u;
    if (id >= MID_SLA0 && id < MID_END)                   /* SLOTS: 0 slot A, 1 slot B, 2 the rest (SWEEP FOLLOWS) */
        return 0;
    if (id == MID_MAIN || id == MID_SPUNCH)               /* (OUTPUTS: one page) */
        return 0;
    if (id >= MID_SLB0 && id < MID_SLB0 + MSL_N)
        return 1;
    if (id >= MID_HI0)
        return 2;
    return 0;
}

/* an ARP ID's value on either lane (0 MS, 1 HARM), not only the selected track's */
static int32_t mp_get(uint32_t id, uint32_t lane)
{
    const mesh_id_t *m = mesh_id(id);
    if (m && m->kind == MK_ARP)
        return *mesh_arp_lref(lane & 1u, id - MID_ARP);
    return mesh_get(id);
}
static void mp_text(uint32_t id, uint32_t lane, char *b, uint32_t n)
{
    const mesh_id_t *m = mesh_id(id);
    if (m && m->kind == MK_ARP) {
        int32_t v = clamp(mp_get(id, lane), m->d.min, m->d.max);
        const char *unit;
        char t[16];
        if (m->d.fmt == F_ENUM && m->d.names) {
            str_cpy(b, m->d.names[v - m->d.min], n);
            return;
        }
        param_format(&m->d, v, t, &unit);
        str_cpy(b, t, n);
        if (unit && *unit && str_len(b) + str_len(unit) < n)
            str_cpy(b + str_len(b), unit, n - str_len(b));
        return;
    }
    mesh_text(id, b, n);
}

/* WATCH: the values last sent, so only a change is pushed (lane 0 in mp.v, the HARM lane's ARP in mp.v1) */
static struct {
    uint8_t on, cab;
    uint32_t pos, last_ms, run_ms, resets;
    int16_t v[MESH_NV], v1[MA_N];
} mp __attribute__((section(".pool")));
#define MP_NW (MESH_NV + MA_N)
static int16_t *mp_shadow(uint32_t k, uint32_t *id, uint32_t *lane)
{
    *id = k < MESH_NV ? k : MID_ARP + (k - MESH_NV);
    *lane = k < MESH_NV ? 0u : 1u;
    return k < MESH_NV ? &mp.v[k] : &mp.v1[k - MESH_NV];
}
static void mp_snapshot(void)
{
    uint32_t k, id, lane;
    for (k = 0; k < MP_NW; k++) {
        int16_t *s = mp_shadow(k, &id, &lane);
        *s = mesh_id(id) ? (int16_t)mp_get(id, lane) : 0;
    }
}

static void mp_id(uint32_t id) { ed_b(id & 127u), ed_b(id >> 7); }
static void mp_value(uint32_t id, uint32_t lane)          /* id, lane, value, the device's text */
{
    char t[20];
    mp_id(id);
    ed_b(lane);
    ed_v(mp_get(id, lane));
    mp_text(id, lane, t, sizeof t);
    ed_str(t, 16);
}

UI_SMALL static void mp_handle(const uint8_t *p, uint32_t n)
{
    uint32_t cmd = p[3], na = n - 4u, id = 0, i;
    const uint8_t *a = p + 4;
    const mesh_id_t *m = 0;
    if (cmd == MP_DESC || cmd == MP_GET || cmd == MP_SET) {
        if (na < 2u)
            return;
        id = (a[0] & 127u) | (uint32_t)(a[1] & 1u) << 7;
        m = mesh_id(id);
    }
    ed_begin(cmd);
    switch (cmd) {
    case MP_INFO:
        ed_str("mewcoder-mesh-" SMK_BUILD_ID, 32);
        ed_b(MP_PROTO);
        ed_b((uint32_t)mesh_v[MID_TYPE]);                 /* 0 MS-20, 1 MS-10 */
        ed_v(FS / 100);                                   /* the rate, 100 Hz */
        ed_b(3u | (mesh_v[MID_VOCON] ? 4u : 0u) | (mesh_v[MID_HARMON] ? 8u : 0u));   /* built: the vocoder, the harmoniser;
                                                           * on now */
        ed_b(MID_MS_N), ed_b(MID_LINE);                   /* the table: MS IDs (CARRIER 0.., LINE MID_LINE..), */
        mp_id(MID_GSWEEP), mp_id(MID_END);                /* the rest, */
        mp_id(MID_ARP), ed_b(MA_N);                       /* the ARP's */
        ed_b(MPG_N);
        for (i = 0; i < MPG_N; i++)
            ed_str(MP_GROUP_NAME[i], 10);
        break;
    case MP_DESC: {                                       /* id, first name: flags, the range, group, page, label, */
        uint32_t first = na >= 3u ? a[2] : 0u, nn;        /* unit, the names from 'first' (as many as fit: ask again) */
        mp_id(id);
        if (!m) {
            ed_b(0);                                      /* (no such ID: the editor walks 0..255) */
            break;
        }
        ed_b(1u | (mesh_live(id) ? 2u : 0u) | (m->kind == MK_ARP ? 4u : 0u) | (mesh_line(id) ? 8u : 0u));
        ed_b(m->d.fmt);
        ed_v(m->d.min), ed_v(m->d.max), ed_v(m->d.def);
        ed_b(mp_group(id)), ed_b(mp_page(id));
        ed_str(m->d.label, 12);
        ed_str(m->d.unit, 8);
        nn = m->d.fmt == F_ENUM && m->d.names ? (uint32_t)(m->d.max - m->d.min + 1) : 0u;
        ed_b(nn), ed_b(first);
        for (i = first; i < nn && ed_n < 150u; i++)
            ed_str(m->d.names[i], 12);
        break;
    }
    case MP_SET:
        if (!m || na < 4u)
            return;
        if (m->kind == MK_ARP)
            mesh_arp_lput(na >= 5u ? a[4] & 1u : 0u, id - MID_ARP, clamp(ed_rv(a + 2), m->d.min, m->d.max));
        else if (id != MID_UNDO && id != MID_LINE + MID_INPUT)   /* (UNDO an action; the LINE's INPUT a view of the menu's) */
            mesh_set(id, ed_rv(a + 2));
        if (id == MID_VOCON || id == MID_HARMON)
            mz_units_apply();                             /* (as pads 5 / 6) */
        ui.force = 1;
        {
            uint32_t k = m->kind == MK_ARP && na >= 5u && (a[4] & 1u) ? MESH_NV + (id - MID_ARP) : id, sid, sl;
            *mp_shadow(k, &sid, &sl) = (int16_t)mp_get(id, m->kind == MK_ARP && na >= 5u ? a[4] & 1u : 0u);   /* the
                                                           * editor's own change: no push */
        }
        mp_value(id, m->kind == MK_ARP && na >= 5u ? a[4] & 1u : 0u);
        break;
    case MP_GET:
        if (!m)
            return;
        mp_value(id, m->kind == MK_ARP && na >= 3u ? a[2] & 1u : 0u);
        break;
    case MP_WATCH:
        mp.on = na >= 1u && a[0];
        mp.cab = sx_tx_cab;
        mp.resets = usb.resets;
        mp.pos = 0;
        if (mp.on)
            mp_snapshot();
        ed_b(mp.on);
        break;
    case MP_PING:
        break;
    case MP_PAT_LIST:                                     /* the templates, the user slots (used, name); the open two */
        ed_b(MESH_NBR_PAT), ed_b(MESH_NTPL);
        for (i = 0; i < MESH_NBR_PAT; i++) {
            char b[12];
            mesh_pat_name(i, b);
            ed_b(mesh_pat_used(i) ? 1u : 0u);
            ed_str(b, 10);
        }
        ed_str(mz_pname[0], 10), ed_str(mz_pname[1], 10);
        break;
    case MP_PAT_LOAD:                                     /* k, side (0 CARRIER, 1 LINE) */
        if (na < 2u || a[0] >= MESH_NBR_PAT)
            return;
        mesh_pat_load(a[0], a[1] ? MID_LINE : 0u);
        ui.force = 1;
        ed_b(a[0]), ed_b(a[1] ? 1u : 0u), ed_b(mesh_pat_used(a[0]) ? 1u : 0u);
        break;
    case MP_PAT_STORE:                                    /* slot 0..7, side: the open patch into a user slot */
        if (na < 2u || a[0] >= MESH_NPAT)
            return;
        mesh_pat_save(a[0], a[1] ? MID_LINE : 0u);
        ed_b(a[0]), ed_b(a[1] ? 1u : 0u);
        break;
    case MP_PAT_GET: {                                    /* k (or MP_OPEN + side): used, name, the MS values */
        mesh_patch_t t;
        uint32_t k = na ? a[0] : 0u, used = 1;
        if (k >= MP_OPEN)
            mesh_patch_get(&t, k == MP_OPEN ? 0u : MID_LINE);
        else if (k < MESH_NTPL)
            mesh_tpl_get(&t, k);
        else if (k < MESH_NBR_PAT && mesh_pat_used(k))
            t = mset.pat[k - MESH_NTPL];
        else
            used = 0, t.name[0] = 0;
        ed_b(k), ed_b(used), ed_b(MID_MS_N);
        ed_str(t.name, 10);
        for (i = 0; used && i < MID_MS_N; i++)
            ed_v(t.v[i]);
        break;
    }
    case MP_PAT_PUT: {                                    /* side, name, MID_MS_N values: into the open patch (as a load) */
        mesh_patch_t t;
        uint32_t j = 1, c;
        if (na < 2u)
            return;
        for (i = 0; i < MID_MS_N; i++)
            t.v[i] = MESH_MS[i].d.def;
        for (i = 0; j < na && a[j]; j++)
            if (i < sizeof t.name - 1u) {
                c = a[j];
                t.name[i++] = (char)(c >= 'a' && c <= 'z' ? c - 32u : c >= 32u && c < 127u ? c : '-');
            }
        t.name[i] = 0, j++;
        for (i = 0; i < MID_MS_N && j + 1u < na; i++, j += 2u)
            t.v[i] = (int16_t)clamp(ed_rv(a + j), MESH_MS[i].d.min, MESH_MS[i].d.max);
        mesh_patch_put(&t, a[0] ? MID_LINE : 0u);
        ui.force = 1;
        ed_b(a[0] ? 1u : 0u), ed_b(i);
        break;
    }
    case MP_PAT_RENAME:                                   /* slot 0..7, name */
    case MP_PAT_ERASE: {                                  /* slot 0..7 */
        uint32_t k = na ? a[0] : MESH_NPAT, c;
        if (k >= MESH_NPAT || !mesh_pat_used(MESH_NTPL + k))
            return;
        if (cmd == MP_PAT_ERASE) {
            mset.used &= (uint8_t)~(1u << k);
        } else {
            char *nm = mset.pat[k].name;
            for (i = 0; i + 1u < na && a[i + 1u] && i < sizeof mset.pat[0].name - 1u; i++) {
                c = a[i + 1u];
                nm[i] = (char)(c >= 'a' && c <= 'z' ? c - 32u : c >= 32u && c < 127u ? c : '-');
            }
            if (!i)
                return;
            nm[i] = 0;
        }
        mset_save();
        ed_b(k), ed_b(mesh_pat_used(MESH_NTPL + k) ? 1u : 0u);
        break;
    }
    case MP_PRJ_LIST:                                     /* 4 projects: saved bits; playing (no LOAD / STORE then) */
        ed_b(MESH_NPRJ), ed_b(mprj_used), ed_b(song.playing ? 1u : 0u);
        break;
    case MP_PRJ_LOAD:
    case MP_PRJ_STORE:
        if (!na || a[0] >= MESH_NPRJ)
            return;
        if (song.playing || transport_req) {
            ed_b(a[0]), ed_b(0);                          /* refused: stop first (as the device says) */
            break;
        }
        if (cmd == MP_PRJ_LOAD) {
            if (!mesh_proj_used(a[0])) {
                ed_b(a[0]), ed_b(0);
                break;
            }
            mesh_proj_load(a[0]);
        } else {
            mesh_proj_save(a[0]);
        }
        ui.force = 1;
        ed_b(a[0]), ed_b(1);
        break;
    case MP_LIVE: {                                       /* playing, BPM, the lanes' peaks (0..127 of full) and MUTEs,
                                                           * the LINE's peak */
        static const uint8_t LN[3] = {LN_VOC, LN_HARM, LN_MS};
        ed_b(song.playing ? 1u : 0u);
        ed_v(song.g[G_BPM]);
        for (i = 0; i < 3u; i++) {
            int32_t pk = mz_lane_pk(LN[i]);
            ed_b((uint32_t)clamp(pk * 127 / MZ_FS, 0, 127));
            ed_b(mz_muted(LN[i]) ? 1u : 0u);
        }
        ed_b((uint32_t)clamp(trk[1].peak * 127 / MZ_FS, 0, 127));
        break;
    }
    case MP_MUTE:                                         /* lane 0 VOC, 1 HARM, 2 MS; on */
        if (na < 2u || a[0] > 2u)
            return;
        mz_mute_set(a[0] == 0 ? LN_VOC : a[0] == 1 ? LN_HARM : LN_MS, a[1] ? 1 : 0);
        ui.force = 1;
        ed_b(a[0]), ed_b(a[1] ? 1u : 0u);
        break;
    default:
        return;
    }
    ed_send();
}

/* the pushes: round robin over every ID (nothing starves), at most 4 a pass, a pass every 10 ms, and only while the
 * SysEx queue has room (ed_room): a burst of knob turns is coalesced to the latest values, never queued behind */
#define MP_PUSH_MAX 4u
UI_SMALL static void mp_sync(void)
{
    uint32_t i, n = 0, now = fm1_ms;
    if (!mp.on || now - mp.run_ms < 10u)
        return;
    mp.run_ms = now;
    if (!usb.config || usb.resets != mp.resets || now - mp.last_ms > 3000u) {
        mp.on = 0;                                        /* no host, a USB reset, or 3 s without a request */
        return;
    }
    for (i = 0; i < MP_NW && n < MP_PUSH_MAX; i++) {
        uint32_t k = (mp.pos + i) % MP_NW, id, lane;
        int16_t *s = mp_shadow(k, &id, &lane), v;
        if (!mesh_id(id))
            continue;
        v = (int16_t)mp_get(id, lane);
        if (v == *s)
            continue;
        if (!ed_room())
            break;
        *s = v;
        sx_tx_cab = mp.cab;                               /* (on the WATCH's port) */
        ed_begin(MP_CHANGED);
        mp_value(id, lane);
        ed_send();
        n++;
        mp.pos = k + 1u;
    }
}

UI_SMALL static void mp_service(void)
{
    const uint8_t *p;
    uint32_t n;
    static uint8_t f[200];                                /* (PAT_PUT: a patch, ~130 bytes) */
    mp_sync();
    if (!ota_frame_get(&p, &n) || n < 4u || p[0] != ED_HDR0 || p[1] != ED_HDR1 || p[2] != ED_HDR2)
        return;
    mp.last_ms = fm1_ms;                                  /* any request keeps WATCH alive */
    n = n > sizeof f ? sizeof f : n;
    for (uint32_t i = 0; i < n; i++)
        f[i] = p[i];
    ota_frame_done();                                     /* free the frame buffer before replying */
    mp_handle(f, n);
}
