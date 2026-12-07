"""Host C regression tests for BLE HOG mouse report coalescing."""

from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]

HARNESS = r"""
#include <assert.h>
#include <stdio.h>
#include "hog_mouse_coalesce.h"

int main(void) {
    struct cleave_mouse_queue q = {0};
    struct cleave_mouse_report out = {0};

    /* 1. Empty pop returns false. */
    assert(!cleave_mouse_queue_pop(&q, &out));

    /* 2. Consecutive movement/scroll with same button state coalesce into one. */
    struct cleave_mouse_report r1 = {.buttons = 0, .d_x = 10, .d_y = -5, .d_scroll_y = 1, .d_scroll_x = 0};
    struct cleave_mouse_report r2 = {.buttons = 0, .d_x = 15, .d_y = -7, .d_scroll_y = 2, .d_scroll_x = -3};
    cleave_mouse_queue_push(&q, &r1);
    cleave_mouse_queue_push(&q, &r2);
    assert(q.count == 1);
    assert(cleave_mouse_queue_pop(&q, &out));
    assert(out.buttons == 0);
    assert(out.d_x == 25);
    assert(out.d_y == -12);
    assert(out.d_scroll_y == 3);
    assert(out.d_scroll_x == -3);
    assert(q.count == 0);

    /* 3. Button press/release transitions are preserved in order; moves after each coalesce. */
    struct cleave_mouse_report m1 = {.buttons = 0, .d_x = 4, .d_y = 0};
    struct cleave_mouse_report down = {.buttons = 1, .d_x = 0, .d_y = 0};
    struct cleave_mouse_report drag1 = {.buttons = 1, .d_x = 3, .d_y = 2};
    struct cleave_mouse_report drag2 = {.buttons = 1, .d_x = 5, .d_y = -1};
    struct cleave_mouse_report up = {.buttons = 0, .d_x = 0, .d_y = 0};
    cleave_mouse_queue_push(&q, &m1);
    cleave_mouse_queue_push(&q, &down);
    cleave_mouse_queue_push(&q, &drag1);
    cleave_mouse_queue_push(&q, &drag2);
    cleave_mouse_queue_push(&q, &up);
    assert(q.count == 3);

    assert(cleave_mouse_queue_pop(&q, &out));
    assert(out.buttons == 0 && out.d_x == 4 && out.d_y == 0);
    assert(cleave_mouse_queue_pop(&q, &out));
    assert(out.buttons == 1 && out.d_x == 8 && out.d_y == 1);
    assert(cleave_mouse_queue_pop(&q, &out));
    assert(out.buttons == 0 && out.d_x == 0 && out.d_y == 0);
    assert(!cleave_mouse_queue_pop(&q, &out));

    /* 4. 16-bit signed saturation prevents wrap-around. */
    struct cleave_mouse_report big_pos = {.buttons = 0, .d_x = 30000, .d_y = -30000};
    struct cleave_mouse_report big_add = {.buttons = 0, .d_x = 10000, .d_y = -10000};
    cleave_mouse_queue_push(&q, &big_pos);
    cleave_mouse_queue_push(&q, &big_add);
    assert(cleave_mouse_queue_pop(&q, &out));
    assert(out.d_x == INT16_MAX);
    assert(out.d_y == INT16_MIN);

    /* 5. Overflow drops oldest entry when alternating button states fill capacity. */
    for (int i = 0; i < CLEAVE_MOUSE_QUEUE_CAP + 2; i++) {
        struct cleave_mouse_report alt = {.buttons = (uint8_t)(i & 1), .d_x = (int16_t)i};
        cleave_mouse_queue_push(&q, &alt);
    }
    assert(q.count == CLEAVE_MOUSE_QUEUE_CAP);
    assert(cleave_mouse_queue_pop(&q, &out));
    assert(out.d_x == 2);

    /* 6. Clear resets queue state. */
    cleave_mouse_queue_clear(&q);
    assert(q.count == 0);
    assert(!cleave_mouse_queue_pop(&q, &out));

    puts("BLE HOG mouse coalescing queue: PASS");
    return 0;
}
"""

subprocess.run(
    [
        "wsl",
        "--",
        "bash",
        "-lc",
        "gcc -std=c11 -Wall -Wextra -Werror -I src -x c -o /tmp/cleave-hog-coalesce - && /tmp/cleave-hog-coalesce",
    ],
    input=HARNESS.encode("utf-8"),
    check=True,
)
