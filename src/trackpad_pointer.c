/* SPDX-License-Identifier: MIT */
#include <zephyr/kernel.h>
#include <drivers/input_processor.h>
#include "trackpad_settings.h"
#include "trackpad_math.h"
#include "trackball_scroll.h"
#include "auto_mouse.h"
#include <zmk/keymap.h>
#include <zephyr/sys/atomic.h>
#include "trackpad_navigation.h"

#define TB_SCROLL_AXIS_NONE 0u
#define TB_SCROLL_AXIS_V 1u
#define TB_SCROLL_AXIS_H 2u
#define TB_SCROLL_LOCK_THRESHOLD 16
#define TB_SCROLL_UNLOCK_IDLE_MS 180

/* Both axes in a packet use the same gain, derived from the preceding packet.
 * This adds one sample of smoothing without changing the pointer's direction. */
struct pointer_state {
    int32_t x, y, remainder[2];
    int64_t last;
    uint32_t velocity, gain, generation;
    bool packet;
    bool scrolling;
    bool scroll_packet_sent;
    uint8_t scroll_axis;
    int32_t lock_x, lock_y;
    int32_t scroll_rem[2];
    int64_t scroll_last;
};
static struct pointer_state remote_pointer;
static int32_t native_remainder;
static uint32_t native_generation;

static int pointer_scroll_process(struct pointer_state *pointer,
                                  const struct cleave_trackpad_config *cfg,
                                  struct input_event *event, int64_t now) {
    bool is_y = event->code == INPUT_REL_Y;

    if (cfg->tb_scroll_v_only) {
        if (!is_y) {
            if (!event->sync) {
                return ZMK_INPUT_PROC_STOP;
            }
            if (!pointer->scroll_packet_sent) {
                return ZMK_INPUT_PROC_STOP;
            }
            event->code = INPUT_REL_HWHEEL;
            event->value = 0;
            pointer->scroll_packet_sent = false;
            return ZMK_INPUT_PROC_CONTINUE;
        }
        int32_t vw = trackball_scroll(event->value, cfg->tb_scroll, &pointer->scroll_rem[1]);
        if (vw != 0) {
            event->code = INPUT_REL_WHEEL;
            event->value = vw;
            if (event->sync) {
                pointer->scroll_packet_sent = false;
            } else {
                pointer->scroll_packet_sent = true;
            }
            return ZMK_INPUT_PROC_CONTINUE;
        }
        if (event->sync && pointer->scroll_packet_sent) {
            event->code = INPUT_REL_WHEEL;
            event->value = 0;
            pointer->scroll_packet_sent = false;
            return ZMK_INPUT_PROC_CONTINUE;
        }
        return ZMK_INPUT_PROC_STOP;
    }

    /* Dominant-axis lock mode: unlock after a brief pause so the user can
     * switch between vertical and horizontal scrolling within a single hold. */
    if (event->value != 0) {
        if (pointer->scroll_last != 0 && now - pointer->scroll_last >= TB_SCROLL_UNLOCK_IDLE_MS) {
            pointer->scroll_axis = TB_SCROLL_AXIS_NONE;
            pointer->lock_x = 0;
            pointer->lock_y = 0;
            pointer->scroll_rem[0] = 0;
            pointer->scroll_rem[1] = 0;
        }
        pointer->scroll_last = now;
    }

    if (pointer->scroll_axis == TB_SCROLL_AXIS_NONE) {
        if (is_y) {
            pointer->lock_y += event->value;
        } else {
            pointer->lock_x += event->value;
        }
        if (!event->sync) {
            return ZMK_INPUT_PROC_STOP;
        }
        int32_t ax = pointer->lock_x < 0 ? -pointer->lock_x : pointer->lock_x;
        int32_t ay = pointer->lock_y < 0 ? -pointer->lock_y : pointer->lock_y;
        if (ax < TB_SCROLL_LOCK_THRESHOLD && ay < TB_SCROLL_LOCK_THRESHOLD) {
            return ZMK_INPUT_PROC_STOP;
        }
        /* Favor vertical slightly (|dx| >= 1.5 * |dy| for horizontal) so natural
         * thumb arcs while scrolling vertically do not lock horizontally. */
        if (2 * ax >= 3 * ay) {
            pointer->scroll_axis = TB_SCROLL_AXIS_H;
            int32_t hw = trackball_scroll(-pointer->lock_x, cfg->tb_scroll, &pointer->scroll_rem[0]);
            pointer->lock_x = 0;
            pointer->lock_y = 0;
            if (hw == 0) {
                return ZMK_INPUT_PROC_STOP;
            }
            event->code = INPUT_REL_HWHEEL;
            event->value = hw;
            pointer->scroll_packet_sent = false;
            return ZMK_INPUT_PROC_CONTINUE;
        }
        pointer->scroll_axis = TB_SCROLL_AXIS_V;
        int32_t vw = trackball_scroll(pointer->lock_y, cfg->tb_scroll, &pointer->scroll_rem[1]);
        pointer->lock_x = 0;
        pointer->lock_y = 0;
        if (vw == 0) {
            return ZMK_INPUT_PROC_STOP;
        }
        event->code = INPUT_REL_WHEEL;
        event->value = vw;
        pointer->scroll_packet_sent = false;
        return ZMK_INPUT_PROC_CONTINUE;
    }

    if (pointer->scroll_axis == TB_SCROLL_AXIS_V) {
        if (!is_y) {
            if (!event->sync || !pointer->scroll_packet_sent) {
                return ZMK_INPUT_PROC_STOP;
            }
            event->code = INPUT_REL_HWHEEL;
            event->value = 0;
            pointer->scroll_packet_sent = false;
            return ZMK_INPUT_PROC_CONTINUE;
        }
        int32_t vw = trackball_scroll(event->value, cfg->tb_scroll, &pointer->scroll_rem[1]);
        if (vw != 0) {
            event->code = INPUT_REL_WHEEL;
            event->value = vw;
            if (event->sync) {
                pointer->scroll_packet_sent = false;
            } else {
                pointer->scroll_packet_sent = true;
            }
            return ZMK_INPUT_PROC_CONTINUE;
        }
        if (event->sync && pointer->scroll_packet_sent) {
            event->code = INPUT_REL_WHEEL;
            event->value = 0;
            pointer->scroll_packet_sent = false;
            return ZMK_INPUT_PROC_CONTINUE;
        }
        return ZMK_INPUT_PROC_STOP;
    }

    /* TB_SCROLL_AXIS_H */
    if (is_y) {
        if (!event->sync || !pointer->scroll_packet_sent) {
            return ZMK_INPUT_PROC_STOP;
        }
        event->code = INPUT_REL_WHEEL;
        event->value = 0;
        pointer->scroll_packet_sent = false;
        return ZMK_INPUT_PROC_CONTINUE;
    }
    int32_t hw = trackball_scroll(-event->value, cfg->tb_scroll, &pointer->scroll_rem[0]);
    if (hw != 0) {
        event->code = INPUT_REL_HWHEEL;
        event->value = hw;
        if (event->sync) {
            pointer->scroll_packet_sent = false;
        } else {
            pointer->scroll_packet_sent = true;
        }
        return ZMK_INPUT_PROC_CONTINUE;
    }
    if (event->sync && pointer->scroll_packet_sent) {
        event->code = INPUT_REL_HWHEEL;
        event->value = 0;
        pointer->scroll_packet_sent = false;
        return ZMK_INPUT_PROC_CONTINUE;
    }
    return ZMK_INPUT_PROC_STOP;
}

static int pointer_process(const struct device *dev, struct input_event *event,
                           uint32_t p1, uint32_t p2,
                           struct zmk_input_processor_state *state) {
    ARG_UNUSED(p1); ARG_UNUSED(p2); ARG_UNUSED(state);
    struct pointer_state *pointer = dev->data;
    if (event->type == INPUT_EV_REL && event->code == INPUT_REL_WHEEL) {
        struct cleave_trackpad_config cfg;
        uint32_t generation;
        cleave_trackpad_get(&cfg, &generation);
        if (generation != native_generation) {
            native_remainder = 0;
            native_generation = generation;
        }
        event->value = trackpad_scale(event->value, cfg.native_scroll, 100,
                                      &native_remainder);
        return ZMK_INPUT_PROC_CONTINUE;
    }
    if (event->type != INPUT_EV_REL ||
        (event->code != INPUT_REL_X && event->code != INPUT_REL_Y)) {
        return ZMK_INPUT_PROC_CONTINUE;
    }
    struct cleave_trackpad_config cfg;
    uint32_t generation;
    cleave_trackpad_get(&cfg, &generation);
    int64_t now = k_uptime_get();
    bool scrolling = cleave_trackball_scroll_active();
    if (generation != pointer->generation || scrolling != pointer->scrolling ||
        (!scrolling && now - pointer->last > 150)) {
        *pointer = (struct pointer_state){
            .generation = generation,
            .last = now,
            .scrolling = scrolling,
        };
    }
    if (event->value != 0) {
        cleave_auto_mouse_on_motion((uint8_t)cfg.auto_mouse, now);
    }
    if (scrolling) {
        return pointer_scroll_process(pointer, &cfg, event, now);
    }
    if (!pointer->packet) {
        pointer->gain = trackpad_gain(pointer->velocity, cfg.acceleration, cfg.maximum);
        pointer->packet = true;
    }
    bool is_y = event->code == INPUT_REL_Y;
    if (is_y) { pointer->y = event->value; } else { pointer->x = event->value; }
    event->value = trackpad_scale(event->value, cfg.speed, pointer->gain,
                                  &pointer->remainder[is_y]);
    if (event->sync) {
        uint32_t dt = CLAMP(now - pointer->last, 1, 100);
        uint32_t distance = trackpad_isqrt(pointer->x * pointer->x + pointer->y * pointer->y);
        uint32_t velocity = MIN(distance * 10u / dt, 1000u);
        pointer->velocity = (pointer->velocity + velocity) / 2;
        pointer->last = now;
        pointer->x = pointer->y = 0;
        pointer->packet = false;
    }
    return ZMK_INPUT_PROC_CONTINUE;
}
static const struct zmk_input_processor_driver_api pointer_api = {
    .handle_event = pointer_process,
};
DEVICE_DT_DEFINE(DT_NODELABEL(trackpad_speed), NULL, NULL, &remote_pointer, NULL,
                 POST_KERNEL, CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &pointer_api);

struct local_control_state {
    int32_t remainder[2], x, y;
    int64_t last_motion;
    uint32_t generation;
    bool fn, fired;
};
static struct local_control_state local_control;
static atomic_t local_reset;
void cleave_trackpad_reset_local(void) { atomic_set(&local_reset, 1); }
static int local_control_process(const struct device *dev, struct input_event *event,
                                  uint32_t p1, uint32_t p2,
                                  struct zmk_input_processor_state *state) {
    ARG_UNUSED(dev); ARG_UNUSED(p1); ARG_UNUSED(p2); ARG_UNUSED(state);
    bool fn = zmk_keymap_layer_active(1);
    int64_t now = k_uptime_get();
    struct cleave_trackpad_config cfg;
    uint32_t generation;
    cleave_trackpad_get_scroll(&cfg, &generation);
    if (atomic_clear(&local_reset) || fn != local_control.fn || generation != local_control.generation) {
        local_control = (struct local_control_state){.fn=fn, .generation=generation};
    }
    if (event->type != INPUT_EV_REL ||
        (event->code != INPUT_REL_X && event->code != INPUT_REL_Y)) {
        return ZMK_INPUT_PROC_CONTINUE;
    }
    if (event->value) {
        if (now - local_control.last_motion >= 180) {
            local_control.x = local_control.y = 0;
            local_control.fired = false;
            local_control.remainder[0] = local_control.remainder[1] = 0;
        }
        local_control.last_motion = now;
    }
    bool y = event->code == INPUT_REL_Y;
    if (!fn) {
        event->code = y ? INPUT_REL_WHEEL : INPUT_REL_HWHEEL;
        event->value = trackpad_scroll(y ? event->value : -event->value,
                                      cfg.scroll, &local_control.remainder[y]);
    } else {
        if (!local_control.fired) {
            /* Bound accumulated movement even for long vertical strokes. */
            if (y) { local_control.y = CLAMP(local_control.y + event->value, -4096, 4096); }
            else { local_control.x = CLAMP(local_control.x + event->value, -4096, 4096); }
            int32_t x = local_control.x < 0 ? -local_control.x : local_control.x;
            int32_t v = local_control.y < 0 ? -local_control.y : local_control.y;
            if (event->sync && x >= 64 && x >= 2 * v) {
                cleave_trackpad_navigate(local_control.x > 0);
                local_control.fired = true;
            }
        }
        event->value = 0;
    }
    return ZMK_INPUT_PROC_CONTINUE;
}
#if DT_NODE_EXISTS(DT_NODELABEL(trackpad_local_control))
static const struct zmk_input_processor_driver_api local_control_api = {
    .handle_event = local_control_process,
};
DEVICE_DT_DEFINE(DT_NODELABEL(trackpad_local_control), NULL, NULL, NULL, NULL,
                 POST_KERNEL, CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &local_control_api);
#endif
