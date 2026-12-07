/* SPDX-License-Identifier: GPL-3.0-only */
/* Mewcoder Mesh: the shell's entry points (mesh_ui.c), for the kept UI files included before it (felucca.c) */
#pragma once
enum { MZ_NONE, MZ_HOME, MZ_MS, MZ_CHORD, MZ_FX, MZ_SAVE, MZ_BROWSE, MZ_ARP };
#define MESH_NTPL_N 5u                  /* the MS patch templates (mesh_store.c MESH_TPL) */
#define MESH_NPAT 8u                    /* user MS patches */
#define MESH_NPRJ 4u                    /* projects */
static int mesh_shown(void);
static void mesh_go(uint32_t scr);
static void mesh_leave(void);                   /* a kept page opened (open_family): the Mesh screen goes */
static int mesh_back(uint32_t fam);             /* its button again: back to the Mesh screen it came from (1) */
static void mesh_fix(void);                     /* the TRACKS screen never shows: HOME instead */
static void mesh_draw(void);
static int mesh_left(void);
static int mesh_kept_draw(void);
static void mesh_punch_draw(void);
static int mesh_punch_leds(void);                /* the punch pages' pad lights (0: not up) */               /* the punch pages (FX held / PERFORM): the effects, page 2 */                 /* the kept pages (ARP, SCALE, GLOBAL ...) in the Mesh look: 0 not one */
static void mesh_buttons(uint32_t *pressed, uint32_t *home);
static void mesh_hold_badge(int32_t l, int32_t r);   /* the selected lane's ARP HOLD, centred in the header's gap
                                                 * l .. r (the pages, the menu: the owner, 2026-12-06) */
static uint32_t mesh_ly_used;                    /* layer buttons the shell used this press (ui_input.c layers_input: no tap) */
static void mesh_knobs(void);
static void mesh_perf_knobs(void);
static int32_t vp_knob(uint32_t k);                 /* (ui_vpage.c: a printed knob's turn this pass) */
static void mesh_pads(uint32_t h);
static int mesh_pads_taken(void);
static uint16_t mesh_pads_mask(void);
static void mesh_leds(void);
static void mesh_init(void);
static uint8_t mesh_perf_up(void);               /* PARA held / locked: MS PERFORM over the page */
static uint32_t mesh_patch_base(void);           /* the open patch's ID base: 0 CARRIER, MID_LINE */
/* the store (mesh_store.c, after project.c) */
static void mesh_store_boot(void);
static void mesh_store_save_now(void);
static void mesh_proj_save(uint32_t k);
static void mesh_proj_load(uint32_t k);
static int mesh_proj_used(uint32_t k);
static void mesh_proj_new(void);
static void mesh_pat_name(uint32_t k, char *b);
static int mesh_pat_used(uint32_t k);
static void mesh_pat_load(uint32_t k, uint32_t base);
static void mesh_pat_save(uint32_t slot, uint32_t base);
static char mz_pname[2][10];
/* USB LAYOUT as Mesh offers it (§11.6): 0 STEREO, 1 WET/DRY/FX, 2 WET/DRY/SYN, 3 AUTO, 4 CUSTOM (AUTO and CUSTOM: usb.c
 * UL_DRY, one descriptor, so between them no re-plug; main.c re-plugs for the others) */
static uint32_t mesh_ulay(void) { return usb_layout % UL_N == UL_DRY ? 3u + (mesh_pcust & 1u) : usb_layout % UL_N; }
static void mesh_ulay_set(uint32_t v)
{
    v = v > 4u ? 4u : v;
    if (v >= 3u)
        usb_layout = UL_DRY, mesh_pcust = (uint8_t)(v - 3u);
    else
        usb_layout = (uint8_t)v;
}
/* a pair's source (PAIRS 1-2 / 3-4 / 5-6): CUSTOM's setting, else what it carries; set, it makes the layout CUSTOM from
 * what the pairs carry now */
static int32_t mesh_pair_now(uint32_t p) { p %= 3u; return (usb_layout % UL_N == UL_DRY && mesh_pcust ? mesh_pair[p] : mo_now[p]) % PS_N; }
static void mesh_pair_put(uint32_t p, uint32_t v)
{
    if (!(usb_layout % UL_N == UL_DRY && mesh_pcust))
        mesh_pair[0] = mo_now[0], mesh_pair[1] = mo_now[1], mesh_pair[2] = mo_now[2], mesh_ulay_set(4u);
    mesh_pair[p % 3u] = (uint8_t)(v < PS_N ? v : PS_N - 1u);
}
