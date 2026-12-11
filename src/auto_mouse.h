/* SPDX-License-Identifier: MIT */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* mode: 0 = OFF, 1 = 800ms auto-timeout, 2 = no timeout (exit on transparent key) */
void cleave_auto_mouse_on_motion(uint8_t mode, int64_t now);
