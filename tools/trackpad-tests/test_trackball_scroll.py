"""Compile and run production trackball_scroll.c + trackpad_pointer.c with WSL gcc.

Verifies:
- Trackball Scroll behavior refcount (hold, double-hold, extra-release safety)
- Pointer mode stays normal when not held
- Scroll direction: roll UP (REL_Y < 0) -> WHEEL > 0 (scroll up),
  roll RIGHT (REL_X > 0) -> HWHEEL > 0 (scroll right)
- Dominant-axis lock (vertical preference against thumb arc, horizontal lock,
  off-axis suppression, idle unlock >= 180 ms to switch axes within one hold)
- Vertical-only mode (scroll_vertical_only = 1 suppresses all horizontal scroll)
- Scroll speed scaling, fractional remainder accumulation, and zero-packet suppression
- Clean state reset on entering/exiting scroll mode
"""
from pathlib import Path
import re
import subprocess

scroll_src = Path("src/trackball_scroll.c").read_text(encoding="utf-8")
scroll_src = re.sub(r'^#include .*$', '', scroll_src, flags=re.M)
scroll_src = scroll_src[:scroll_src.index("static const struct behavior_driver_api")]

pointer_src = Path("src/trackpad_pointer.c").read_text(encoding="utf-8")
pointer_src = re.sub(r'^#include .*$', '', pointer_src, flags=re.M)
pointer_src = pointer_src[:pointer_src.index("static const struct zmk_input_processor_driver_api pointer_api")]

stub = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include "trackpad_settings.h"
#include "trackpad_math.h"
#include "trackball_scroll.h"

static void cleave_auto_mouse_on_motion(bool enabled, int64_t now) {
    (void)enabled;
    (void)now;
}

#define ARG_UNUSED(x) ((void)(x))
#define CLAMP(val, lo, hi) ((val) < (lo) ? (lo) : ((val) > (hi) ? (hi) : (val)))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define ZMK_BEHAVIOR_OPAQUE 0
#define ZMK_INPUT_PROC_CONTINUE 0
#define ZMK_INPUT_PROC_STOP 1
#define INPUT_EV_REL 2
#define INPUT_REL_X 0
#define INPUT_REL_Y 1
#define INPUT_REL_WHEEL 8
#define INPUT_REL_HWHEEL 6

struct k_spinlock { int unused; };
typedef int k_spinlock_key_t;
static int k_spin_lock(struct k_spinlock *p) { ARG_UNUSED(p); return 0; }
static void k_spin_unlock(struct k_spinlock *p, int k) { ARG_UNUSED(p); ARG_UNUSED(k); }
typedef int32_t atomic_t;
static int32_t atomic_get(const atomic_t *a) { return *a; }
static int32_t atomic_set(atomic_t *a, int32_t v) { int32_t old = *a; *a = v; return old; }

struct zmk_behavior_binding { int unused; };
struct zmk_behavior_binding_event { int unused; };
struct zmk_input_processor_state { int unused; };
struct input_event { uint8_t type; uint16_t code; int32_t value; bool sync; };
struct device { void *data; };

static int64_t fake_now = 1000;
static int64_t k_uptime_get(void) { return fake_now; }

static struct cleave_trackpad_config fake_cfg = {200, 0, 300, 1, 100, 100, 100, 0, 1};
static uint32_t fake_gen = 1;
void cleave_trackpad_get(struct cleave_trackpad_config *cfg, uint32_t *generation) {
    *cfg = fake_cfg;
    if (generation) { *generation = fake_gen; }
}
void cleave_trackpad_get_scroll(struct cleave_trackpad_config *cfg, uint32_t *generation) {
    *cfg = fake_cfg;
    if (generation) { *generation = fake_gen; }
}
"""

test = r"""
struct report {
    int32_t x, y, wheel, hwheel;
    int sends;
};

static struct report send_packet(struct device *dev, int32_t dx, int32_t dy, int64_t dt_ms) {
    fake_now += dt_ms;
    struct report r = {0};
    struct input_event ev_x = {.type = INPUT_EV_REL, .code = INPUT_REL_X, .value = dx, .sync = false};
    struct input_event ev_y = {.type = INPUT_EV_REL, .code = INPUT_REL_Y, .value = dy, .sync = true};
    int32_t pending_x = 0, pending_y = 0, pending_w = 0, pending_hw = 0;

    if (pointer_process(dev, &ev_x, 0, 0, NULL) == ZMK_INPUT_PROC_CONTINUE) {
        if (ev_x.code == INPUT_REL_X) pending_x = ev_x.value;
        else if (ev_x.code == INPUT_REL_Y) pending_y = ev_x.value;
        else if (ev_x.code == INPUT_REL_WHEEL) pending_w = ev_x.value;
        else if (ev_x.code == INPUT_REL_HWHEEL) pending_hw = ev_x.value;
    }
    if (pointer_process(dev, &ev_y, 0, 0, NULL) == ZMK_INPUT_PROC_CONTINUE) {
        if (ev_y.code == INPUT_REL_X) pending_x = ev_y.value;
        else if (ev_y.code == INPUT_REL_Y) pending_y = ev_y.value;
        else if (ev_y.code == INPUT_REL_WHEEL) pending_w = ev_y.value;
        else if (ev_y.code == INPUT_REL_HWHEEL) pending_hw = ev_y.value;
        r.x = pending_x;
        r.y = pending_y;
        r.wheel = pending_w;
        r.hwheel = pending_hw;
        r.sends = 1;
    }
    return r;
}

static void hold_scroll(void) {
    assert(trackball_scroll_pressed(NULL, (struct zmk_behavior_binding_event){0}) == 0);
}
static void release_scroll(void) {
    assert(trackball_scroll_released(NULL, (struct zmk_behavior_binding_event){0}) == 0);
}

int main(void) {
    struct device dev = {.data = &remote_pointer};

    /* 1. Behavior refcount & underflow safety */
    assert(!cleave_trackball_scroll_active());
    release_scroll(); /* Extra release must not underflow */
    assert(!cleave_trackball_scroll_active());
    hold_scroll();
    assert(cleave_trackball_scroll_active());
    hold_scroll(); /* Second key pressed */
    release_scroll();
    assert(cleave_trackball_scroll_active()); /* Still held by first key */
    release_scroll();
    assert(!cleave_trackball_scroll_active());

    /* 2. Normal pointer mode when not held */
    struct report r = send_packet(&dev, 10, -20, 10);
    assert(r.sends == 1 && r.x == 20 && r.y == -40 && r.wheel == 0 && r.hwheel == 0);

    /* 3. Scroll UP (roll ball UP => REL_Y < 0 => WHEEL > 0), with diagonal thumb arc suppressed */
    hold_scroll();
    /* Sub-threshold packet: buffered, no HID report sent */
    r = send_packet(&dev, 4, -10, 10);
    assert(r.sends == 0);
    /* Second packet pushes |lock_y|=32 >= 16, |lock_x|=12 (2*12=24 < 3*32=96 => Vertical lock!) */
    r = send_packet(&dev, 8, -22, 10);
    assert(r.sends == 1 && r.x == 0 && r.y == 0 && r.wheel == 1 && r.hwheel == 0);
    /* Once locked vertical, even large X wobble is completely suppressed */
    r = send_packet(&dev, 40, -32, 10);
    assert(r.sends == 1 && r.wheel == 1 && r.hwheel == 0);
    /* Roll DOWN => REL_Y > 0 => WHEEL < 0 */
    r = send_packet(&dev, -30, 64, 10);
    assert(r.sends == 1 && r.wheel == -2 && r.hwheel == 0);
    /* Sub-tick vertical motion suppresses empty BLE packet, then accumulates across packets */
    r = send_packet(&dev, 0, -16, 10);
    assert(r.sends == 0);
    r = send_packet(&dev, 0, -16, 10);
    assert(r.sends == 1 && r.wheel == 1 && r.hwheel == 0);

    /* 4. Pause >= 180 ms while still holding unlocks axis -> switch to Horizontal */
    r = send_packet(&dev, 32, 4, 200);
    /* 2*32=64 >= 3*4=12 => Horizontal lock! Roll RIGHT (REL_X > 0) => HWHEEL > 0 */
    assert(r.sends == 1 && r.wheel == 0 && r.hwheel == 1);
    /* While locked horizontal, Y wobble is suppressed and HWHEEL continues cleanly */
    r = send_packet(&dev, -64, 40, 10);
    assert(r.sends == 1 && r.wheel == 0 && r.hwheel == -2);
    /* Sub-tick H motion sends nothing, next packet completes tick */
    r = send_packet(&dev, 16, 0, 10);
    assert(r.sends == 0);
    r = send_packet(&dev, 16, 0, 10);
    assert(r.sends == 1 && r.wheel == 0 && r.hwheel == 1);

    /* 5. Vertical-only mode via DYA setting */
    fake_cfg.tb_scroll_v_only = 1;
    fake_gen++;
    /* Pure horizontal roll emits nothing */
    r = send_packet(&dev, 100, 0, 10);
    assert(r.sends == 0);
    /* Vertical roll works immediately without lock threshold */
    r = send_packet(&dev, 100, -32, 10);
    assert(r.sends == 1 && r.wheel == 1 && r.hwheel == 0);

    /* 6. Scroll speed scaling (200% => 16 counts per tick) */
    fake_cfg.tb_scroll = 200;
    fake_gen++;
    r = send_packet(&dev, 0, -16, 10);
    assert(r.sends == 1 && r.wheel == 1 && r.hwheel == 0);

    /* 7. Release scroll -> clean pointer resumption with zero remainder leak */
    r = send_packet(&dev, 0, -8, 10); /* Leaves half-tick remainder in scroll state */
    assert(r.sends == 0);
    release_scroll();
    r = send_packet(&dev, 5, 5, 10);
    assert(r.sends == 1 && r.x == 10 && r.y == 10 && r.wheel == 0 && r.hwheel == 0);

    puts("Trackball scroll behavior, axis lock, vertical-only mode, direction, speed & reset: PASS");
    return 0;
}
"""

subprocess.run(
    ["wsl", "--", "bash", "-lc",
     "gcc -std=c11 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -I src -x c -o /tmp/cleave-tb-scroll - && /tmp/cleave-tb-scroll"],
    input=(stub + scroll_src + pointer_src + test).encode(),
    check=True,
)
