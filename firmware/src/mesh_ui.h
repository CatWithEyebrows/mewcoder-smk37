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
