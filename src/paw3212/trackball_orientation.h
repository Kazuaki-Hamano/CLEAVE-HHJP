/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

struct cleave_trackball_orient_state {
    uint32_t generation;
    int32_t remainder[2];
};

/* Applies the runtime mirror/rotation to one motion packet in place. */
void cleave_trackball_orient(struct cleave_trackball_orient_state *st, int32_t *x, int32_t *y);

/* Writes the sensor's per-axis CPI (608-2394, rounded to 38 CPI steps).
 * Provided by the PAW3212 driver; returns -ENODEV if no sensor is ready. */
int cleave_paw3212_set_cpi(uint16_t cpi_x, uint16_t cpi_y);
