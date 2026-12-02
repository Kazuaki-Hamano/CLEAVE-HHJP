/* SPDX-License-Identifier: MIT
 *
 * Runtime tuning for the right-half trackball: mounting rotation in whole
 * degrees plus an optional X mirror, applied on the half that owns the sensor
 * so X and Y are rotated as one packet, and the sensor's per-axis CPI.
 *
 * Studio only lists settings registered on the central, so the settings live
 * there (next to the right trackpad tuning) and are pushed to the right half
 * with the same live/saved/ACK relay pattern as the awake LED brightness.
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

#include <errno.h>
#include <string.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zmk/event_manager.h>
#include <zmk/events/split_peripheral_status_changed.h>
#include <zmk/split/bluetooth/peripheral.h>
#include <cormoran/zmk/custom_settings.h>
#include "../peer_work.h"
#if IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
#include <cleave_split_status.h>
#endif

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

enum tb_kind { TB_REQUEST, TB_UPDATE, TB_ACK };
struct zmk_tb_orient {
    uint32_t sequence;
    int16_t live_deg, saved_deg;
    uint16_t live_cpi_x, live_cpi_y, saved_cpi_x, saved_cpi_y;
    uint8_t live_mirror, saved_mirror, kind, source;
};
#define TB_CPI_MIN 608
#define TB_CPI_MAX 2394
#define TB_CPI_DEFAULT 1026
ZMK_EVENT_DECLARE(zmk_tb_orient);
ZMK_EVENT_IMPL(zmk_tb_orient);
ZMK_RELAY_EVENT_HANDLE(zmk_tb_orient, tbo, source);
ZMK_RELAY_EVENT_CENTRAL_TO_PERIPHERAL(zmk_tb_orient, tbo, source);
ZMK_RELAY_EVENT_PERIPHERAL_TO_CENTRAL(zmk_tb_orient, tbo, source);

static bool cpi_ok(uint16_t cpi) { return cpi >= TB_CPI_MIN && cpi <= TB_CPI_MAX; }
static bool valid(const struct zmk_tb_orient *ev) {
    return ev->live_deg >= 0 && ev->live_deg < 360 && ev->saved_deg >= 0 &&
           ev->saved_deg < 360 && ev->live_mirror <= 1 && ev->saved_mirror <= 1 &&
           cpi_ok(ev->live_cpi_x) && cpi_ok(ev->live_cpi_y) && cpi_ok(ev->saved_cpi_x) &&
           cpi_ok(ev->saved_cpi_y);
}
static bool same_values(const struct zmk_tb_orient *a, const struct zmk_tb_orient *b) {
    return a->sequence == b->sequence && a->live_deg == b->live_deg &&
           a->saved_deg == b->saved_deg && a->live_mirror == b->live_mirror &&
           a->saved_mirror == b->saved_mirror && a->live_cpi_x == b->live_cpi_x &&
           a->live_cpi_y == b->live_cpi_y && a->saved_cpi_x == b->saved_cpi_x &&
           a->saved_cpi_y == b->saved_cpi_y;
}

static struct zmk_tb_orient state;
static bool ready, pending;
K_MUTEX_DEFINE(tb_lock);
static void tb_sync_work(struct k_work *work);
K_WORK_DELAYABLE_DEFINE(tb_work, tb_sync_work);
static void schedule_sync(int delay_ms) {
    k_work_reschedule_for_queue(&cleave_peer_work_q, &tb_work, K_MSEC(delay_ms));
}

#if IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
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

static int tb_registry_event(const zmk_event_t *event) {
    const struct zmk_custom_setting_changed *changed = as_zmk_custom_setting_changed(event);
    bool init = as_zmk_custom_settings_initialized(event) != NULL;
    if (!init &&
        (!changed || (changed->setting != &tb_rotation && changed->setting != &tb_mirror &&
                      changed->setting != &tb_cpi_x && changed->setting != &tb_cpi_y))) {
        return ZMK_EV_EVENT_BUBBLE;
    }
    int16_t deg = CLAMP(read_int(&tb_rotation, 0), 0, 359);
    uint8_t mirror = read_int(&tb_mirror, 0) != 0;
    uint16_t cpi_x = CLAMP(read_int(&tb_cpi_x, TB_CPI_DEFAULT), TB_CPI_MIN, TB_CPI_MAX);
    uint16_t cpi_y = CLAMP(read_int(&tb_cpi_y, TB_CPI_DEFAULT), TB_CPI_MIN, TB_CPI_MAX);
    k_mutex_lock(&tb_lock, K_FOREVER);
    ready = true;
    state.live_deg = deg;
    state.live_mirror = mirror;
    state.live_cpi_x = cpi_x;
    state.live_cpi_y = cpi_y;
    if (init || changed->kind == ZMK_CUSTOM_SETTING_CHANGED_SAVED ||
        changed->kind == ZMK_CUSTOM_SETTING_CHANGED_RESET) {
        state.saved_deg = deg;
        state.saved_mirror = mirror;
        state.saved_cpi_x = cpi_x;
        state.saved_cpi_y = cpi_y;
    }
    state.sequence++;
    pending = true;
    k_mutex_unlock(&tb_lock);
    schedule_sync(0);
    return ZMK_EV_EVENT_BUBBLE;
}
ZMK_LISTENER(cleave_tb_settings, tb_registry_event);
ZMK_SUBSCRIPTION(cleave_tb_settings, zmk_custom_settings_initialized);
ZMK_SUBSCRIPTION(cleave_tb_settings, zmk_custom_setting_changed);
#else
/* The right keeps the saved pair so it boots in the mounted orientation
 * before the left connects. Live previews never touch this record. */
static int32_t stored = 0; /* deg | mirror << 16 */
static int32_t stored_cpi = TB_CPI_DEFAULT | (TB_CPI_DEFAULT << 16); /* x | y << 16 */
static void apply_packed(int32_t packed) {
    set_orientation(packed & 0xFFFF, (packed >> 16) & 1);
}
static void apply_cpi(uint16_t x, uint16_t y) {
#if IS_ENABLED(CONFIG_CLEAVE_INPUT_PAW3212)
    int ret = cleave_paw3212_set_cpi(x, y);
    if (ret < 0) { LOG_WRN("Trackball CPI %u/%u not applied: %d", x, y, ret); }
#else
    ARG_UNUSED(x); ARG_UNUSED(y);
#endif
}
static int tb_load(const char *name, size_t len, settings_read_cb cb, void *arg) {
    bool is_cpi = !strcmp(name, "cpi");
    if (!is_cpi && strcmp(name, "saved")) { return -ENOENT; }
    int32_t value;
    if (len != sizeof(value)) { return -EINVAL; }
    int ret = cb(arg, &value, sizeof(value));
    if (ret != sizeof(value)) { return ret < 0 ? ret : -EINVAL; }
    if (is_cpi) {
        if (!cpi_ok(value & 0xFFFF) || !cpi_ok((uint32_t)value >> 16)) { return -EINVAL; }
        stored_cpi = value;
        return 0;
    }
    if ((value & 0xFFFF) >= 360 || (value >> 17)) { return -EINVAL; }
    stored = value;
    return 0;
}
SETTINGS_STATIC_HANDLER_DEFINE(cleave_tb_saved, "cleave_tb", NULL, tb_load, NULL, NULL);
static int tb_peripheral_init(const zmk_event_t *event) {
    k_mutex_lock(&tb_lock, K_FOREVER);
    ready = true;
    state.live_deg = state.saved_deg = stored & 0xFFFF;
    state.live_mirror = state.saved_mirror = (stored >> 16) & 1;
    state.live_cpi_x = state.saved_cpi_x = stored_cpi & 0xFFFF;
    state.live_cpi_y = state.saved_cpi_y = (uint32_t)stored_cpi >> 16;
    state.kind = TB_REQUEST; /* Ask central for its current pair. */
    pending = true;
    k_mutex_unlock(&tb_lock);
    apply_packed(stored);
    apply_cpi(stored_cpi & 0xFFFF, (uint32_t)stored_cpi >> 16);
    schedule_sync(0);
    return ZMK_EV_EVENT_BUBBLE;
}
ZMK_LISTENER(cleave_tb_peripheral_init, tb_peripheral_init);
ZMK_SUBSCRIPTION(cleave_tb_peripheral_init, zmk_custom_settings_initialized);
static int tb_connection_event(const zmk_event_t *event) {
    k_mutex_lock(&tb_lock, K_FOREVER);
    if (ready) { state.kind = TB_REQUEST; pending = true; schedule_sync(0); }
    k_mutex_unlock(&tb_lock);
    return ZMK_EV_EVENT_BUBBLE;
}
ZMK_LISTENER(cleave_tb_connection, tb_connection_event);
ZMK_SUBSCRIPTION(cleave_tb_connection, zmk_split_peripheral_status_changed);
#endif

static int tb_relay_event(const zmk_event_t *event) {
    const struct zmk_tb_orient *ev = as_zmk_tb_orient(event);
    if (!ev || ev->source == ZMK_RELAY_EVENT_SOURCE_SELF) { return ZMK_EV_EVENT_BUBBLE; }
    k_mutex_lock(&tb_lock, K_FOREVER);
#if IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
    if (ready && ev->source == 1) {
        if (ev->kind == TB_REQUEST) { pending = true; schedule_sync(0); }
        if (ev->kind == TB_ACK && valid(ev) && same_values(ev, &state)) {
            pending = false;
            k_work_cancel_delayable(&tb_work);
        }
    }
#else
    /* The pinned BLE receiver sets raw source 0; HANDLE increments it to 1. */
    if (ready && ev->source == 1 && ev->kind == TB_UPDATE && valid(ev)) {
        state = *ev;
        pending = true;
        schedule_sync(0);
    }
#endif
    k_mutex_unlock(&tb_lock);
    return ZMK_EV_EVENT_BUBBLE;
}
ZMK_LISTENER(cleave_tb_relay, tb_relay_event);
ZMK_SUBSCRIPTION(cleave_tb_relay, zmk_tb_orient);

static void tb_sync_work(struct k_work *work) {
    k_mutex_lock(&tb_lock, K_FOREVER);
    if (!ready || !pending) { k_mutex_unlock(&tb_lock); return; }
    struct zmk_tb_orient snapshot = state;
    struct zmk_tb_orient packet = snapshot;
    k_mutex_unlock(&tb_lock);
    packet.source = ZMK_RELAY_EVENT_SOURCE_SELF;
#if IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
    if (cleave_split_peripheral_connected()) {
        packet.kind = TB_UPDATE;
        raise_zmk_tb_orient(packet);
    }
#else
    if (packet.kind == TB_REQUEST) {
        if (zmk_split_bt_peripheral_is_connected()) { raise_zmk_tb_orient(packet); }
    } else {
        set_orientation(packet.live_deg, packet.live_mirror);
        apply_cpi(packet.live_cpi_x, packet.live_cpi_y);
        int32_t saved = packet.saved_deg | ((int32_t)packet.saved_mirror << 16);
        int32_t saved_cpi = packet.saved_cpi_x | ((int32_t)packet.saved_cpi_y << 16);
        int ret = 0;
        if (saved != stored) {
            ret = settings_save_one("cleave_tb/saved", &saved, sizeof(saved));
            if (ret == 0) { stored = saved; }
        }
        if (ret == 0 && saved_cpi != stored_cpi) {
            ret = settings_save_one("cleave_tb/cpi", &saved_cpi, sizeof(saved_cpi));
            if (ret == 0) { stored_cpi = saved_cpi; }
        }
        if (ret == 0) {
            packet.kind = TB_ACK;
            raise_zmk_tb_orient(packet);
            k_mutex_lock(&tb_lock, K_FOREVER);
            if (state.kind == TB_UPDATE && same_values(&state, &packet)) { pending = false; }
            k_mutex_unlock(&tb_lock);
        }
    }
#endif
    k_mutex_lock(&tb_lock, K_FOREVER);
    if (pending) {
        bool newer = !same_values(&state, &snapshot) || state.kind != snapshot.kind;
        schedule_sync(newer ? 0 : 5000);
    }
    k_mutex_unlock(&tb_lock);
}
