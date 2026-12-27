#pragma once
/* Minimal HID report-descriptor parser: finds the bit that says "finger down"
   (Digitizer Tip Switch), or mouse button 1 as a fallback. Host-testable. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    bool found;
    uint16_t bit;      /* offset inside the report, after the ID byte */
    uint8_t size;      /* bits */
    int32_t lmin, lmax;
} hid_axis_t;

typedef struct {
    bool found;
    bool is_tip;            /* true: digitizer tip switch, false: mouse button 1 */
    bool uses_report_ids;   /* reports start with a report-ID byte */
    uint8_t report_id;
    uint16_t bit_offset;    /* offset inside the report, after the ID byte */
    bool has_xy;            /* absolute X/Y in the same report (touchscreens) */
    hid_axis_t x, y;
    /* A second source in another report. Many touchscreens describe both a
       multi-touch digitizer and a mouse with absolute X/Y, then send only one
       of them (an ILITEK 222a:0001 sends only the mouse). Reports from either
       are read, matched by report ID. Only set when both have X/Y. */
    bool alt_found;
    uint8_t alt_report_id;
    uint16_t alt_bit_offset;
    hid_axis_t alt_x, alt_y;
    /* Feature reports to read once at start, as Windows and Linux do: Contact
       Count Maximum and the vendor certification blob. Reading them switches
       some touchscreens (an ILITEK 222a:0001) from mouse to multi-touch
       reports; in mouse mode a finger held still is released after ~0.6 s. */
    uint8_t n_features;
    uint8_t feature_ids[2];
} hid_touch_field_t;

bool hid_touch_parse(const uint8_t *desc, size_t len, hid_touch_field_t *out);

/* 1 = pressed, 0 = released, -1 = this report does not carry the field. */
int hid_touch_read(const hid_touch_field_t *f, const uint8_t *rep, size_t len);

/* Position normalised to 0..65535 on each axis. Returns false if not in this report. */
bool hid_touch_read_xy(const hid_touch_field_t *f, const uint8_t *rep, size_t len, uint16_t *x, uint16_t *y);

/* Tap = next page, long press = previous page. Pure logic, called every ~20 ms. */
typedef struct {
    int min_tap_ms, long_ms, lockout_ms;
    bool was_down, long_fired;
    int64_t t_down, t_last_change;
} touch_gesture_t;

void touch_gesture_init(touch_gesture_t *g, int min_tap_ms, int long_ms, int lockout_ms);
/* Returns +1 (next page), -1 (previous page) or 0. */
int touch_gesture_step(touch_gesture_t *g, bool down, int64_t now_ms);

/* From the reports to LVGL. The USB task feeds, LVGL reads when it has painted: a quick tap is over
   by then, so what happened waits in a queue: the press where it began (a swipe is measured from
   there), the newest position, the release. A contact shorter than TOUCH_BLIP_MS that nobody read is
   spray, not a finger. The caller locks.
   Release debounce: some controllers report a finger held still as a stream of short presses, each
   followed by one "released" report (an ILITEK 222a:0001 does it every 16-80 ms, back down 20-170 ms
   later). A long press then never builds up. A release counts only once it has lasted release_ms
   (0 = off). */
#define TOUCH_BLIP_MS 30
#define TOUCH_QUEUE   12         /* 4 taps */
typedef struct { uint16_t x, y; uint8_t kind; } touch_ev_t;
typedef struct {
    int release_ms;
    bool raw;                    /* the last report */
    bool down;                   /* the finger, debounced */
    bool lost;                   /* the queue was full when it came down */
    int64_t t_down, t_up;
    touch_ev_t q[TOUCH_QUEUE];
    int n;
    touch_ev_t cur;              /* what LVGL read last */
} touch_queue_t;

void touch_queue_init(touch_queue_t *t, int release_ms);
/* Feed every report, with its time. x, y: the last pressed position. */
void touch_queue_feed(touch_queue_t *t, bool raw_down, uint16_t x, uint16_t y, int64_t now_ms);
/* The next state for LVGL: true = pressed. *more: read again at once. */
bool touch_queue_read(touch_queue_t *t, int64_t now_ms, uint16_t *x, uint16_t *y, bool *more);
