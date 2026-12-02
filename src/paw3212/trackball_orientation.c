/* SPDX-License-Identifier: MIT
 *
 * Runtime mounting orientation for the right-half trackball: rotation in
 * whole degrees plus an optional X mirror, applied on the half that owns the
 * sensor so X and Y are rotated as one packet. Registered as custom settings
 * on this half; Studio reaches them through the custom-settings split relay.
 */
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>
#include "trackball_orientation.h"

/* sin(d) * 16384 for d = 0..90. */
static const int16_t sin_q14[91] = {
    0, 286, 572, 857, 1143, 1428, 1713, 1997, 2280, 2563,
    2845, 3126, 3406, 3686, 3964, 4240, 4516, 4790, 5063, 5334,
    5604, 5872, 6138, 6402, 6664, 6924, 7182, 7438, 7692, 7943,
    8192, 8438, 8682, 8923, 9162, 9397, 9630, 9860, 10087, 10311,
    10531, 10749, 10963, 11174, 11381, 11585, 11786, 11982, 12176, 12365,
    12551, 12733, 12911, 13085, 13255, 13421, 13583, 13741, 13894, 14044,
    14189, 14330, 14466, 14598, 14726, 14849, 14968, 15082, 15191, 15296,
    15396, 15491, 15582, 15668, 15749, 15826, 15897, 15964, 16026, 16083,
    16135, 16182, 16225, 16262, 16294, 16322, 16344, 16362, 16374, 16382,
    16384,
};

static int32_t sin_deg(int32_t deg) {
    deg %= 360;
    if (deg < 0) { deg += 360; }
    if (deg <= 90) { return sin_q14[deg]; }
    if (deg <= 180) { return sin_q14[180 - deg]; }
    if (deg <= 270) { return -sin_q14[deg - 180]; }
    return -sin_q14[360 - deg];
}

static atomic_t rotation_deg;
static atomic_t mirror_x;
static atomic_t generation = ATOMIC_INIT(1);

static void set_orientation(int32_t deg, bool mirror) {
    bool changed = atomic_set(&rotation_deg, deg) != deg;
    changed |= atomic_set(&mirror_x, mirror) != mirror;
    if (changed) { atomic_inc(&generation); }
}

void cleave_trackball_orient(struct cleave_trackball_orient_state *st, int32_t *x, int32_t *y) {
    uint32_t gen = atomic_get(&generation);
    if (st->generation != gen) {
        *st = (struct cleave_trackball_orient_state){.generation = gen};
    }
    int32_t deg = atomic_get(&rotation_deg);
    int32_t in_x = atomic_get(&mirror_x) ? -*x : *x;
    int32_t in_y = *y;
    if (deg == 0) {
        *x = in_x;
        return;
    }
    int64_t c = sin_deg(deg + 90), s = sin_deg(deg);
    /* Keep sub-count remainders so slow motion is not lost at odd angles. */
    int64_t rx = (int64_t)in_x * c - (int64_t)in_y * s + st->remainder[0];
    int64_t ry = (int64_t)in_x * s + (int64_t)in_y * c + st->remainder[1];
    *x = (int32_t)(rx / 16384);
    *y = (int32_t)(ry / 16384);
    st->remainder[0] = (int32_t)(rx - (int64_t)*x * 16384);
    st->remainder[1] = (int32_t)(ry - (int64_t)*y * 16384);
}

#if IS_ENABLED(CONFIG_ZMK_CUSTOM_SETTINGS)
#include <zephyr/settings/settings.h>
#include <zmk/event_manager.h>
#include <cormoran/zmk/custom_settings.h>

#define TB_INT(name, key, initial, lo, hi)                                                       \
    BUILD_ASSERT(sizeof("custom_settings/cleave_right_trackball/" key) <= SETTINGS_MAX_NAME_LEN, \
                 "Trackball setting storage name exceeds Zephyr settings buffer");             \
    ZMK_CUSTOM_SETTING_DEFINE(name, "cleave_right_trackball", key,                              \
        ZMK_CUSTOM_SETTING_VALUE_TYPE_INT32, ZMK_CUSTOM_SETTING_VALUE_INT32(initial),           \
        ZMK_CUSTOM_SETTING_CONFIDENTIALITY_RPC_PUBLIC,                                          \
        ZMK_CUSTOM_SETTING_PERMISSION_UNSECURE, ZMK_CUSTOM_SETTING_PERMISSION_UNSECURE,          \
        ZMK_CUSTOM_SETTING_RANGE_INT32(lo, hi))

/* Rotation is counter-clockwise in host coordinates; mirror flips X first. */
TB_INT(tb_rotation, "rotation_deg", 0, 0, 359);
TB_INT(tb_mirror, "mirror_x", 0, 0, 1);

static int32_t read_int(const struct zmk_custom_setting *setting, int32_t fallback) {
    struct zmk_custom_setting_value value;
    if (zmk_custom_setting_read(setting, &value) < 0 ||
        value.type != ZMK_CUSTOM_SETTING_VALUE_TYPE_INT32) {
        return fallback;
    }
    return value.int32_value;
}

static int orientation_event(const zmk_event_t *event) {
    const struct zmk_custom_setting_changed *changed = as_zmk_custom_setting_changed(event);
    if (!as_zmk_custom_settings_initialized(event) &&
        !(changed && (changed->setting == &tb_rotation || changed->setting == &tb_mirror))) {
        return ZMK_EV_EVENT_BUBBLE;
    }
    int32_t deg = CLAMP(read_int(&tb_rotation, 0), 0, 359);
    set_orientation(deg, read_int(&tb_mirror, 0) != 0);
    return ZMK_EV_EVENT_BUBBLE;
}
ZMK_LISTENER(cleave_trackball_orientation, orientation_event);
ZMK_SUBSCRIPTION(cleave_trackball_orientation, zmk_custom_settings_initialized);
ZMK_SUBSCRIPTION(cleave_trackball_orientation, zmk_custom_setting_changed);
#endif
