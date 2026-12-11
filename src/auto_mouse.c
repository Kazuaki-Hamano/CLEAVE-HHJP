/* SPDX-License-Identifier: MIT */
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>
#include <zmk/behavior.h>
#include <zmk/event_manager.h>
#include <zmk/events/position_state_changed.h>
#include <zmk/keymap.h>
#include "auto_mouse.h"

#define CLEAVE_AUTO_MOUSE_LAYER 2
#define CLEAVE_AUTO_MOUSE_TIMEOUT_MS 800
#define CLEAVE_AUTO_MOUSE_PRIOR_IDLE_MS 200

static struct k_spinlock auto_mouse_lock;
static bool auto_mouse_active;
static uint8_t auto_mouse_mode;
static int64_t auto_mouse_last_key_ms;

static bool is_excluded_position(uint32_t pos) {
    /* Keep modifiers and trackball scroll key excluded even when transparent. */
    switch (pos) {
    case 29: /* LCTRL */
    case 42: /* LSHFT */
    case 55: /* RSHFT */
    case 57: /* LGUI */
    case 58: /* Trackball Scroll */
    case 59: /* LALT */
    case 65: /* RALT */
        return true;
    default:
        break;
    }

    /* Any non-transparent binding on the auto-mouse layer (including DYA Studio edits)
     * keeps the layer active instead of deactivating it. */
    const struct zmk_behavior_binding *binding =
        zmk_keymap_get_layer_binding_at_idx(CLEAVE_AUTO_MOUSE_LAYER, (uint16_t)pos);
    if (binding && binding->behavior_dev &&
        strcmp(binding->behavior_dev, DEVICE_DT_NAME(DT_NODELABEL(trans))) != 0) {
        return true;
    }
    return false;
}

static void auto_mouse_deactivate(void) {
    bool was_active;
    k_spinlock_key_t key = k_spin_lock(&auto_mouse_lock);
    was_active = auto_mouse_active;
    auto_mouse_active = false;
    k_spin_unlock(&auto_mouse_lock, key);
    if (was_active) {
        zmk_keymap_layer_deactivate(CLEAVE_AUTO_MOUSE_LAYER, false);
    }
}

static void auto_mouse_timeout_cb(struct k_work *work) {
    ARG_UNUSED(work);
    auto_mouse_deactivate();
}

static K_WORK_DELAYABLE_DEFINE(auto_mouse_work, auto_mouse_timeout_cb);

void cleave_auto_mouse_on_motion(uint8_t mode, int64_t now) {
    if (mode == 0) {
        k_spinlock_key_t key = k_spin_lock(&auto_mouse_lock);
        auto_mouse_mode = 0;
        k_spin_unlock(&auto_mouse_lock, key);
        k_work_cancel_delayable(&auto_mouse_work);
        auto_mouse_deactivate();
        return;
    }

    bool need_activate = false;
    k_spinlock_key_t key = k_spin_lock(&auto_mouse_lock);
    auto_mouse_mode = mode;
    if (!auto_mouse_active) {
        if (auto_mouse_last_key_ms != 0 &&
            (now - auto_mouse_last_key_ms) < CLEAVE_AUTO_MOUSE_PRIOR_IDLE_MS) {
            k_spin_unlock(&auto_mouse_lock, key);
            return;
        }
        auto_mouse_active = true;
        need_activate = true;
    }
    k_spin_unlock(&auto_mouse_lock, key);

    if (need_activate) {
        zmk_keymap_layer_activate(CLEAVE_AUTO_MOUSE_LAYER, false);
    }
    if (mode == 1) {
        k_work_reschedule(&auto_mouse_work, K_MSEC(CLEAVE_AUTO_MOUSE_TIMEOUT_MS));
    } else {
        k_work_cancel_delayable(&auto_mouse_work);
    }
}

static int auto_mouse_position_listener(const zmk_event_t *eh) {
    const struct zmk_position_state_changed *ev = as_zmk_position_state_changed(eh);
    if (!ev || !ev->state) {
        return ZMK_EV_EVENT_BUBBLE;
    }

    if (is_excluded_position(ev->position)) {
        k_spinlock_key_t key = k_spin_lock(&auto_mouse_lock);
        bool active = auto_mouse_active;
        uint8_t mode = auto_mouse_mode;
        k_spin_unlock(&auto_mouse_lock, key);
        if (active && mode == 1) {
            k_work_reschedule(&auto_mouse_work, K_MSEC(CLEAVE_AUTO_MOUSE_TIMEOUT_MS));
        }
        return ZMK_EV_EVENT_BUBBLE;
    }

    k_spinlock_key_t key = k_spin_lock(&auto_mouse_lock);
    auto_mouse_last_key_ms = k_uptime_get();
    bool was_active = auto_mouse_active;
    auto_mouse_active = false;
    k_spin_unlock(&auto_mouse_lock, key);

    if (was_active) {
        k_work_cancel_delayable(&auto_mouse_work);
        zmk_keymap_layer_deactivate(CLEAVE_AUTO_MOUSE_LAYER, false);
    }
    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(cleave_auto_mouse, auto_mouse_position_listener);
ZMK_SUBSCRIPTION(cleave_auto_mouse, zmk_position_state_changed);
