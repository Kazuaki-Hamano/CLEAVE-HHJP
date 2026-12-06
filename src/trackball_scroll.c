/* SPDX-License-Identifier: MIT */
#define DT_DRV_COMPAT cleave_behavior_trackball_scroll

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/sys/atomic.h>
#include <drivers/behavior.h>
#include <zmk/behavior.h>
#include "trackball_scroll.h"

static struct k_spinlock scroll_lock;
static int32_t scroll_hold_count;
static atomic_t scroll_active;

bool cleave_trackball_scroll_active(void) {
    return atomic_get(&scroll_active) != 0;
}

static int trackball_scroll_pressed(struct zmk_behavior_binding *binding,
                                    struct zmk_behavior_binding_event event) {
    ARG_UNUSED(binding);
    ARG_UNUSED(event);
    k_spinlock_key_t key = k_spin_lock(&scroll_lock);
    scroll_hold_count++;
    atomic_set(&scroll_active, 1);
    k_spin_unlock(&scroll_lock, key);
    return ZMK_BEHAVIOR_OPAQUE;
}

static int trackball_scroll_released(struct zmk_behavior_binding *binding,
                                     struct zmk_behavior_binding_event event) {
    ARG_UNUSED(binding);
    ARG_UNUSED(event);
    k_spinlock_key_t key = k_spin_lock(&scroll_lock);
    if (scroll_hold_count > 0) {
        scroll_hold_count--;
    }
    atomic_set(&scroll_active, scroll_hold_count > 0 ? 1 : 0);
    k_spin_unlock(&scroll_lock, key);
    return ZMK_BEHAVIOR_OPAQUE;
}

static const struct behavior_driver_api trackball_scroll_api = {
    .binding_pressed = trackball_scroll_pressed,
    .binding_released = trackball_scroll_released,
#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA)
    .get_parameter_metadata = zmk_behavior_get_empty_param_metadata,
#endif
};

BEHAVIOR_DT_INST_DEFINE(0, NULL, NULL, NULL, NULL, POST_KERNEL,
                        CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &trackball_scroll_api);
