/* SPDX-License-Identifier: GPL-3.0-only */
/* Mewcoder Mesh: the shell's entry points (mesh_ui.c), for the kept UI files included before it (felucca.c) */
#pragma once
enum { MZ_NONE, MZ_HOME, MZ_MS, MZ_CHORD, MZ_FX };
static int mesh_shown(void);
static void mesh_go(uint32_t scr);
static void mesh_leave(void);                   /* a kept page opened (open_family): the Mesh screen goes */
static int mesh_back(uint32_t fam);             /* its button again: back to the Mesh screen it came from (1) */
static void mesh_fix(void);                     /* the TRACKS screen never shows: HOME instead */
static void mesh_draw(void);
static int mesh_left(void);
static void mesh_buttons(uint32_t *pressed, uint32_t *home);
static void mesh_knobs(void);
static void mesh_perf_knobs(void);
static void mesh_pads(uint32_t h);
static int mesh_pads_taken(void);
static void mesh_leds(void);
static void mesh_init(void);
static uint8_t mesh_perf_up(void);               /* PARA held / locked: MS PERFORM over the page */
static uint32_t mesh_patch_base(void);           /* the open patch's ID base: 0 CARRIER, MID_LINE */
