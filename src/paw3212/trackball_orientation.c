/* SPDX-License-Identifier: MIT
 *
 * Runtime tuning for the right-half trackball: mounting rotation in whole
 * degrees plus an optional X mirror, and the sensor's per-axis CPI.
 *
 * Both the Studio custom settings and the PAW3212 sensor live on the right
 * central, so setting updates apply directly without any split relay.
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

static __maybe_unused void set_orientation(int32_t deg, bool mirror) {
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

#if IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zmk/event_manager.h>
#include <cormoran/zmk/custom_settings.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#define TB_CPI_MIN 608
#define TB_CPI_MAX 2394
#define TB_CPI_DEFAULT 1026

#define TB_INT(name, key, initial, lo, hi)                                                       \
    BUILD_ASSERT(sizeof("custom_settings/cleave_right_trackpad/" key) <= SETTINGS_MAX_NAME_LEN,  \
                 "Trackball setting storage name exceeds Zephyr settings buffer");             \
    ZMK_CUSTOM_SETTING_DEFINE(name, "cleave_right_trackpad", key,                               \
        ZMK_CUSTOM_SETTING_VALUE_TYPE_INT32, ZMK_CUSTOM_SETTING_VALUE_INT32(initial),           \
        ZMK_CUSTOM_SETTING_CONFIDENTIALITY_RPC_PUBLIC,                                          \
        ZMK_CUSTOM_SETTING_PERMISSION_UNSECURE, ZMK_CUSTOM_SETTING_PERMISSION_UNSECURE,          \
        ZMK_CUSTOM_SETTING_RANGE_INT32(lo, hi))

/* Rotation is counter-clockwise in host coordinates; mirror flips X first. */
TB_INT(tb_rotation, "rotation_deg", 0, 0, 359);
TB_INT(tb_mirror, "mirror_x", 0, 0, 1);
/* Sensor resolution; the PAW3212 rounds to 38 CPI steps. */
TB_INT(tb_cpi_x, "cpi_x", TB_CPI_DEFAULT, TB_CPI_MIN, TB_CPI_MAX);
TB_INT(tb_cpi_y, "cpi_y", TB_CPI_DEFAULT, TB_CPI_MIN, TB_CPI_MAX);

static int32_t read_int(const struct zmk_custom_setting *setting, int32_t fallback) {
    struct zmk_custom_setting_value value;
    if (zmk_custom_setting_read(setting, &value) < 0 ||
        value.type != ZMK_CUSTOM_SETTING_VALUE_TYPE_INT32) {
        return fallback;
    }
    return value.int32_value;
}

static bool cpi_applied;
static uint16_t applied_cpi_x, applied_cpi_y;

static void apply_cpi(uint16_t x, uint16_t y, bool force) {
    if (!force && cpi_applied && x == applied_cpi_x && y == applied_cpi_y) {
        return;
    }
#if IS_ENABLED(CONFIG_CLEAVE_INPUT_PAW3212)
    int ret = cleave_paw3212_set_cpi(x, y);
    if (ret < 0) {
        LOG_WRN("Trackball CPI %u/%u not applied: %d", x, y, ret);
        return;
    }
    cpi_applied = true;
    applied_cpi_x = x;
    applied_cpi_y = y;
#else
    ARG_UNUSED(x);
    ARG_UNUSED(y);
#endif
}

static int tb_registry_event(const zmk_event_t *event) {
    const struct zmk_custom_setting_changed *changed = as_zmk_custom_setting_changed(event);
    bool init = as_zmk_custom_settings_initialized(event) != NULL;
    if (!init &&
        (!changed || (changed->setting != &tb_rotation && changed->setting != &tb_mirror &&
                      changed->setting != &tb_cpi_x && changed->setting != &tb_cpi_y))) {
        return ZMK_EV_EVENT_BUBBLE;
    }
    int16_t deg = CLAMP(read_int(&tb_rotation, 0), 0, 359);
    bool mirror = read_int(&tb_mirror, 0) != 0;
    uint16_t cpi_x = CLAMP(read_int(&tb_cpi_x, TB_CPI_DEFAULT), TB_CPI_MIN, TB_CPI_MAX);
    uint16_t cpi_y = CLAMP(read_int(&tb_cpi_y, TB_CPI_DEFAULT), TB_CPI_MIN, TB_CPI_MAX);
    set_orientation(deg, mirror);
    apply_cpi(cpi_x, cpi_y, init);
    return ZMK_EV_EVENT_BUBBLE;
}
ZMK_LISTENER(cleave_tb_settings, tb_registry_event);
ZMK_SUBSCRIPTION(cleave_tb_settings, zmk_custom_settings_initialized);
ZMK_SUBSCRIPTION(cleave_tb_settings, zmk_custom_setting_changed);
#endif
