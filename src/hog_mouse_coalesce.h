/* SPDX-License-Identifier: MIT */
#pragma once

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* Pure C coalescing queue for BLE HOG mouse reports.
 * While a notification is in flight, consecutive movement/scroll reports with
 * identical button state are accumulated into a single pending report so slow
 * or congested BLE links (e.g. HFP/eSCO headset coexistence) never build up
 * multi-packet cursor lag. Button state transitions are preserved in order. */

#define CLEAVE_MOUSE_QUEUE_CAP 8

struct cleave_mouse_report {
    uint8_t buttons;
    int16_t d_x;
    int16_t d_y;
    int16_t d_scroll_y;
    int16_t d_scroll_x;
};

struct cleave_mouse_queue {
    struct cleave_mouse_report items[CLEAVE_MOUSE_QUEUE_CAP];
    uint8_t head;
    uint8_t count;
};

static inline int16_t cleave_sat_add_i16(int16_t a, int16_t b) {
    int32_t sum = (int32_t)a + (int32_t)b;
    if (sum > INT16_MAX) {
        return INT16_MAX;
    }
    if (sum < INT16_MIN) {
        return INT16_MIN;
    }
    return (int16_t)sum;
}

static inline void cleave_mouse_queue_clear(struct cleave_mouse_queue *q) {
    q->head = 0;
    q->count = 0;
}

static inline void cleave_mouse_queue_push(struct cleave_mouse_queue *q,
                                           const struct cleave_mouse_report *r) {
    if (q->count > 0) {
        uint8_t tail_idx = (uint8_t)((q->head + q->count - 1u) % CLEAVE_MOUSE_QUEUE_CAP);
        struct cleave_mouse_report *tail = &q->items[tail_idx];
        if (tail->buttons == r->buttons) {
            tail->d_x = cleave_sat_add_i16(tail->d_x, r->d_x);
            tail->d_y = cleave_sat_add_i16(tail->d_y, r->d_y);
            tail->d_scroll_y = cleave_sat_add_i16(tail->d_scroll_y, r->d_scroll_y);
            tail->d_scroll_x = cleave_sat_add_i16(tail->d_scroll_x, r->d_scroll_x);
            return;
        }
    }

    if (q->count == CLEAVE_MOUSE_QUEUE_CAP) {
        q->head = (uint8_t)((q->head + 1u) % CLEAVE_MOUSE_QUEUE_CAP);
        q->count--;
    }

    uint8_t insert_idx = (uint8_t)((q->head + q->count) % CLEAVE_MOUSE_QUEUE_CAP);
    q->items[insert_idx] = *r;
    q->count++;
}

static inline bool cleave_mouse_queue_pop(struct cleave_mouse_queue *q,
                                          struct cleave_mouse_report *out) {
    if (q->count == 0) {
        return false;
    }
    *out = q->items[q->head];
    q->head = (uint8_t)((q->head + 1u) % CLEAVE_MOUSE_QUEUE_CAP);
    q->count--;
    return true;
}
