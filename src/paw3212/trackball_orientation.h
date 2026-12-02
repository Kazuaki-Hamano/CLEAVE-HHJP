/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

struct cleave_trackball_orient_state {
    uint32_t generation;
    int32_t remainder[2];
};

/* Applies the runtime mirror/rotation to one motion packet in place. */
void cleave_trackball_orient(struct cleave_trackball_orient_state *st, int32_t *x, int32_t *y);
