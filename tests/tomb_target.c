/* SPDX-License-Identifier: GPL-3.0-only */
/* The TOMB physics (firmware/src/smk_tomb.h) compiled for the target (pi32v2) by tests/tomb_sim.sh, so the object's
 * undefined symbols can be checked: the pi32v2 link has no 64-bit divide (smk_cem.h), and TOMB must call nothing.
 * Not linked: every function is reached from tomb_target_entry so none is dropped. */
#include "felucca_tables.h"
#include "smk_tomb.h"

tomb_t tomb_target_state;
uint32_t tomb_target_entry(const tomb_cfg_t *c, tomb_hit_t *h, uint32_t n);
uint32_t tomb_target_entry(const tomb_cfg_t *c, tomb_hit_t *h, uint32_t n)
{
    uint32_t nh;
    tomb_launch(&tomb_target_state, n);
    tomb_set_balls(&tomb_target_state, n + 1u);
    nh = tomb_step(&tomb_target_state, c, h);
    return nh ? tomb_note_index(h, c->sides & 1u, tomb_auto_sides(n)) : 0u;
}
