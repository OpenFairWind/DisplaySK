#include "hid_touch_desc.h"
#include <string.h>

#define USAGE_TIP_SWITCH  0x000D0042u   /* Digitizer page, Tip Switch */
#define USAGE_BUTTON_1    0x00090001u   /* Button page, Button 1 */
#define USAGE_X           0x00010030u   /* Generic Desktop X */
#define USAGE_Y           0x00010031u   /* Generic Desktop Y */
#define USAGE_MAX_COUNT   0x000D0055u   /* Digitizer, Contact Count Maximum (feature) */
#define USAGE_CERT_BLOB   0xFF0000C5u   /* Vendor, Windows touch certification blob (feature) */
#define MAX_USAGES        32
#define STACK_DEPTH       4

typedef struct { uint32_t page, size, count, id; int32_t lmin, lmax; uint8_t lmin_sz, lmax_sz; } globals_t;

static int32_t sext(uint32_t v, uint8_t sz)
{
    if (sz == 1) return (int8_t)v;
    if (sz == 2) return (int16_t)v;
    return (int32_t)v;
}

bool hid_touch_parse(const uint8_t *d, size_t len, hid_touch_field_t *out)
{
    memset(out, 0, sizeof(*out));
    hid_touch_field_t tip = {0}, btn = {0};
    /* X/Y per report ID: first absolute X and Y seen */
    static struct { hid_axis_t x, y; } ax[256];   /* static: keep it off the small USB task stack */
    memset(ax, 0, sizeof(ax));

    globals_t g = {0}, stack[STACK_DEPTH];
    int sp = 0;
    bool any_id = false;
    static uint32_t offset[256];     /* input bit offset per report ID */
    memset(offset, 0, sizeof(offset));

    uint32_t usages[MAX_USAGES];
    bool ext[MAX_USAGES];
    int nus = 0;
    uint32_t umin = 0, umax = 0;
    bool umin_ext = false, have_range = false;
    uint8_t feat[2];
    int nfeat = 0;

    size_t i = 0;
    while (i < len) {
        uint8_t b = d[i];
        if (b == 0xFE) {                       /* long item: skip */
            if (i + 1 >= len) break;
            i += 3 + d[i + 1];
            continue;
        }
        size_t sz = b & 3;
        if (sz == 3) sz = 4;
        uint8_t type = (b >> 2) & 3, tag = b >> 4;
        if (i + 1 + sz > len) break;
        uint32_t v = 0;
        for (size_t k = 0; k < sz; k++) v |= (uint32_t)d[i + 1 + k] << (8 * k);
        i += 1 + sz;

        if (type == 1) {                       /* global */
            switch (tag) {
            case 0: g.page = v; break;
            case 1: g.lmin = sext(v, sz); g.lmin_sz = sz; break;
            case 2: g.lmax = sext(v, sz); g.lmax_sz = sz; break;
            case 7: g.size = v; break;
            case 8: g.id = v & 0xFF; any_id = true; break;
            case 9: g.count = v; break;
            case 10: if (sp < STACK_DEPTH) stack[sp++] = g; break;
            case 11: if (sp > 0) g = stack[--sp]; break;
            default: break;
            }
        } else if (type == 2) {                /* local */
            if (tag == 0 && nus < MAX_USAGES) { usages[nus] = v; ext[nus++] = sz == 4; }
            else if (tag == 1) { umin = v; umin_ext = sz == 4; have_range = true; }
            else if (tag == 2) { umax = v; }
        } else if (type == 0) {                /* main */
            if (tag == 8) {                    /* Input */
                bool data_var = !(v & 1) && (v & 2);
                bool absolute = !(v & 4);
                for (uint32_t k = 0; k < g.count && data_var; k++) {
                    uint32_t u;
                    bool e;
                    if (nus > 0) {
                        int idx = k < (uint32_t)nus ? (int)k : nus - 1;
                        u = usages[idx];
                        e = ext[idx];
                    } else if (have_range) {
                        uint32_t lo = umin & (umin_ext ? 0xFFFF : 0xFFFFFFFF);
                        uint32_t hi = umax & (umin_ext ? 0xFFFF : 0xFFFFFFFF);
                        u = lo + k <= hi ? lo + k : hi;
                        if (umin_ext) u |= umin & 0xFFFF0000u;
                        e = umin_ext;
                    } else {
                        continue;
                    }
                    uint32_t full = e ? u : (g.page << 16) | (u & 0xFFFF);
                    uint32_t bit = offset[g.id] + k * g.size;
                    if ((full == USAGE_X || full == USAGE_Y) && absolute && g.size >= 4 && g.size <= 32) {
                        hid_axis_t *a = full == USAGE_X ? &ax[g.id].x : &ax[g.id].y;
                        if (!a->found) {
                            a->found = true;
                            a->bit = (uint16_t)bit;
                            a->size = (uint8_t)g.size;
                            a->lmin = g.lmin;
                            /* a max that looks negative is an unsigned value (e.g. 27 FF FF 00 00) */
                            a->lmax = (g.lmax < g.lmin && g.lmax_sz < 4) ? (int32_t)(g.lmax & ((1u << (8 * g.lmax_sz)) - 1)) : g.lmax;
                        }
                    }
                    hid_touch_field_t *f = full == USAGE_TIP_SWITCH ? &tip : full == USAGE_BUTTON_1 ? &btn : NULL;
                    if (f && !f->found && g.size == 1 && bit < 0xFFFF) {
                        f->found = true;
                        f->is_tip = f == &tip;
                        f->report_id = (uint8_t)g.id;
                        f->bit_offset = (uint16_t)bit;
                    }
                }
                offset[g.id] += g.size * g.count;
            } else if (tag == 11 && any_id && g.id != 0) {   /* Feature */
                for (int k = 0; k < nus; k++) {
                    uint32_t full = ext[k] ? usages[k] : (g.page << 16) | (usages[k] & 0xFFFF);
                    bool known = full == USAGE_MAX_COUNT || full == USAGE_CERT_BLOB;
                    bool dup = false;
                    for (int j = 0; j < nfeat; j++) dup |= feat[j] == g.id;
                    if (known && !dup && nfeat < 2) feat[nfeat++] = (uint8_t)g.id;
                }
            }
            nus = 0;                           /* main items clear locals */
            have_range = false;
        }
    }

    /* prefer a source with absolute X/Y; the digitizer before the mouse */
#define XY_OK(id) (ax[id].x.found && ax[id].y.found && ax[id].x.lmax > ax[id].x.lmin && ax[id].y.lmax > ax[id].y.lmin)
    bool tip_xy = tip.found && XY_OK(tip.report_id);
    bool btn_xy = btn.found && XY_OK(btn.report_id);
    const hid_touch_field_t *pri = tip_xy ? &tip : btn_xy ? &btn : tip.found ? &tip : &btn;
    const hid_touch_field_t *alt = tip_xy && btn_xy && btn.report_id != tip.report_id ? &btn : NULL;
    *out = *pri;
    out->uses_report_ids = any_id;
    if (pri->found && pri->is_tip) {   /* only a digitizer needs switching */
        out->n_features = (uint8_t)nfeat;
        memcpy(out->feature_ids, feat, (size_t)nfeat);
    }
    if (pri->found && XY_OK(pri->report_id)) {
        out->has_xy = true;
        out->x = ax[pri->report_id].x;
        out->y = ax[pri->report_id].y;
    }
    if (alt && any_id) {
        out->alt_found = true;
        out->alt_report_id = alt->report_id;
        out->alt_bit_offset = alt->bit_offset;
        out->alt_x = ax[alt->report_id].x;
        out->alt_y = ax[alt->report_id].y;
    }
#undef XY_OK
    return out->found;
}

/* Which source a report belongs to: 1 = main, 2 = alternative, 0 = neither. */
static int source_of(const hid_touch_field_t *f, const uint8_t *rep, size_t len)
{
    if (!f->found || len == 0) return 0;
    if (!f->uses_report_ids) return 1;
    if (rep[0] == f->report_id) return 1;
    if (f->alt_found && rep[0] == f->alt_report_id) return 2;
    return 0;
}

int hid_touch_read(const hid_touch_field_t *f, const uint8_t *rep, size_t len)
{
    int src = source_of(f, rep, len);
    if (!src) return -1;
    size_t bit = (f->uses_report_ids ? 8 : 0) + (src == 1 ? f->bit_offset : f->alt_bit_offset);
    if (bit / 8 >= len) return -1;
    return (rep[bit / 8] >> (bit % 8)) & 1;
}

static uint32_t bits(const uint8_t *rep, size_t len, size_t bit, uint8_t n, bool *ok)
{
    uint32_t v = 0;
    for (uint8_t k = 0; k < n; k++, bit++) {
        if (bit / 8 >= len) { *ok = false; return 0; }
        v |= (uint32_t)((rep[bit / 8] >> (bit % 8)) & 1) << k;
    }
    return v;
}

static uint16_t norm(const hid_axis_t *a, uint32_t raw)
{
    int64_t v = raw;
    if (a->lmin < 0 && a->size < 32 && (raw & (1u << (a->size - 1)))) v = (int64_t)raw - ((int64_t)1 << a->size);
    if (v < a->lmin) v = a->lmin;
    if (v > a->lmax) v = a->lmax;
    return (uint16_t)((v - a->lmin) * 65535 / (a->lmax - a->lmin));
}

bool hid_touch_read_xy(const hid_touch_field_t *f, const uint8_t *rep, size_t len, uint16_t *x, uint16_t *y)
{
    int src = source_of(f, rep, len);
    if (!src || !f->has_xy) return false;
    const hid_axis_t *ax = src == 1 ? &f->x : &f->alt_x, *ay = src == 1 ? &f->y : &f->alt_y;
    size_t base = f->uses_report_ids ? 8 : 0;
    bool ok = true;
    uint32_t rx = bits(rep, len, base + ax->bit, ax->size, &ok);
    uint32_t ry = bits(rep, len, base + ay->bit, ay->size, &ok);
    if (!ok) return false;
    *x = norm(ax, rx);
    *y = norm(ay, ry);
    return true;
}

void touch_gesture_init(touch_gesture_t *g, int min_tap_ms, int long_ms, int lockout_ms)
{
    memset(g, 0, sizeof(*g));
    g->min_tap_ms = min_tap_ms;
    g->long_ms = long_ms;
    g->lockout_ms = lockout_ms;
    g->t_last_change = -1000000;
}

int touch_gesture_step(touch_gesture_t *g, bool down, int64_t now)
{
    int r = 0;
    if (down && !g->was_down) {
        g->t_down = now;
        g->long_fired = false;
    } else if (down && !g->long_fired && now - g->t_down >= g->long_ms) {
        g->long_fired = true;
        g->t_last_change = now;
        r = -1;
    } else if (!down && g->was_down && !g->long_fired) {
        int64_t held = now - g->t_down;
        if (held >= g->min_tap_ms && now - g->t_last_change >= g->lockout_ms) {
            g->t_last_change = now;
            r = +1;
        }
    }
    g->was_down = down;
    return r;
}

enum { EV_UP = 0, EV_PRESS, EV_MOVE };

void touch_queue_init(touch_queue_t *t, int release_ms)
{
    memset(t, 0, sizeof(*t));
    t->release_ms = release_ms;
}

static void touch_queue_push(touch_queue_t *t, uint8_t kind, uint16_t x, uint16_t y)
{
    if (t->n < TOUCH_QUEUE) t->q[t->n++] = (touch_ev_t){ x, y, kind };
}

/* The finger is up once that has lasted release_ms. */
static void touch_queue_settle(touch_queue_t *t, int64_t now)
{
    if (!t->down || t->raw || now - t->t_up < t->release_ms) return;
    t->down = false;
    if (t->lost) return;
    int k = t->n - 1;                                      /* its press, when still unread */
    if (k >= 0 && t->q[k].kind == EV_MOVE) k--;
    if (k >= 0 && t->q[k].kind == EV_PRESS && t->t_up - t->t_down < TOUCH_BLIP_MS) t->n = k;
    else touch_queue_push(t, EV_UP, 0, 0);
}

void touch_queue_feed(touch_queue_t *t, bool raw_down, uint16_t x, uint16_t y, int64_t now)
{
    if (raw_down) {
        touch_queue_settle(t, now);                        /* lifted long enough: a new touch */
        if (!t->down) {
            t->down = true;
            t->t_down = now;
            t->lost = t->n + 3 > TOUCH_QUEUE;              /* always room for its move and release */
            if (!t->lost) touch_queue_push(t, EV_PRESS, x, y);
        } else if (!t->lost) {
            if (t->n && t->q[t->n - 1].kind == EV_MOVE) t->n--;
            const touch_ev_t *last = t->n ? &t->q[t->n - 1] : &t->cur;
            if (last->x != x || last->y != y) touch_queue_push(t, EV_MOVE, x, y);
        }
    } else if (t->raw) {
        t->t_up = now;
    }
    t->raw = raw_down;
    touch_queue_settle(t, now);
}

bool touch_queue_read(touch_queue_t *t, int64_t now, uint16_t *x, uint16_t *y, bool *more)
{
    touch_queue_settle(t, now);
    if (t->n) {
        const touch_ev_t e = t->q[0];
        memmove(t->q, t->q + 1, (size_t)--t->n * sizeof t->q[0]);
        if (e.kind == EV_UP) t->cur.kind = EV_UP;          /* released where it was */
        else t->cur = e;
    }
    *x = t->cur.x;
    *y = t->cur.y;
    *more = t->n > 0;
    return t->cur.kind != EV_UP;
}
