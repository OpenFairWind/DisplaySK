#include "hid_boot.h"

#include <string.h>

#define MOD_SHIFT 0x22   /* left or right Shift */

/* HID usage 0x04..0x38 (keyboard page), US layout: unshifted, shifted. */
static const char k_plain[] = "abcdefghijklmnopqrstuvwxyz1234567890\n\x1b\b\t -=[]\\#;'`,./";
static const char k_shift[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\n\x1b\b\t _+{}|~:\"~<>?";

static uint32_t map_key(uint8_t code, bool shift, bool caps)
{
    if (code >= 0x04 && code <= 0x38) {
        int i = code - 0x04;
        bool upper = shift;
        if (code <= 0x1d && caps) upper = !upper;   /* Caps Lock: letters only */
        char ch = upper ? k_shift[i] : k_plain[i];
        switch (ch) {
        case '\n': return HK_ENTER;
        case 0x1b: return HK_ESC;
        case '\b': return HK_BACKSPACE;
        case '\t': return shift ? HK_PREV : HK_NEXT;
        default:   return (uint32_t)(unsigned char)ch;
        }
    }
    switch (code) {
    case 0x3b: return HK_F2;
    case 0x4a: return HK_HOME;
    case 0x4b: return HK_PGUP;
    case 0x4c: return HK_DEL;
    case 0x4d: return HK_END;
    case 0x4e: return HK_PGDN;
    case 0x4f: return HK_RIGHT;
    case 0x50: return HK_LEFT;
    case 0x51: return HK_DOWN;
    case 0x52: return HK_UP;
    case 0x58: return HK_ENTER;   /* keypad Enter */
    default:   return 0;
    }
}

int hid_kbd_new_keys(const uint8_t prev[8], const uint8_t cur[8], bool *caps,
                     uint32_t *out, int max)
{
    int n = 0;
    bool shift = cur[0] & MOD_SHIFT;
    for (int i = 2; i < 8 && n < max; i++) {
        uint8_t k = cur[i];
        if (k < 0x04) continue;   /* none, or rollover error (0x01) */
        if (memchr(prev + 2, k, 6)) continue;   /* held, not new */
        if (k == 0x39) { *caps = !*caps; continue; }
        uint32_t v = map_key(k, shift, *caps);
        if (v) out[n++] = v;
    }
    return n;
}

hid_mouse_report_t hid_mouse_parse(const uint8_t *rep, int len)
{
    hid_mouse_report_t r = { 0 };
    if (len < 3) return r;
    r.ok = true;
    r.buttons = rep[0];
    r.dx = (int8_t)rep[1];
    r.dy = (int8_t)rep[2];
    return r;
}

static int32_t clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

void hid_cursor_move(int32_t *x, int32_t *y, int32_t dx, int32_t dy, int32_t w, int32_t h)
{
    *x = clamp(*x + dx, 0, w > 0 ? w - 1 : 0);
    *y = clamp(*y + dy, 0, h > 0 ? h - 1 : 0);
}

void hid_screen_to_panel(int rot, int32_t hor, int32_t ver, int32_t sx, int32_t sy,
                         int32_t *px, int32_t *py)
{
    switch (rot) {
    case 90:  *px = sy;           *py = ver - 1 - sx; break;   /* LVGL: sx = ver-1-py, sy = px */
    case 180: *px = hor - 1 - sx; *py = ver - 1 - sy; break;
    case 270: *px = hor - 1 - sy; *py = sx;           break;   /* LVGL: sx = py, sy = hor-1-px */
    default:  *px = sx;           *py = sy;           break;
    }
}

/* ---------------------------------------------------- report descriptor -- */

#define MAX_USAGES 16
#define MAX_IDS    8

static uint32_t get_bits(const uint8_t *p, int len, unsigned bit, unsigned size)
{
    uint32_t v = 0;
    for (unsigned i = 0; i < size; i++) {
        unsigned b = bit + i;
        if ((int)(b / 8) >= len) break;
        if (p[b / 8] & (1u << (b % 8))) v |= 1u << i;
    }
    return v;
}

static int32_t sign_extend(uint32_t v, unsigned size)
{
    if (size == 0 || size >= 32) return (int32_t)v;
    uint32_t m = 1u << (size - 1);
    return (int32_t)((v ^ m) - m);
}

void hid_desc_scan(const uint8_t *d, size_t len, hid_desc_info_t *out)
{
    memset(out, 0, sizeof(*out));
    hid_mouse_layout_t *m = &out->mouse;
    uint32_t page = 0, rsize = 0, rcount = 0, umin = 0, umax = 0;
    uint8_t id = 0;
    bool have_range = false, btn_found = false, x_found = false, y_found = false;
    uint32_t usages[MAX_USAGES];
    int nu = 0;
    uint8_t ids[MAX_IDS] = { 0 };
    uint16_t bitpos[MAX_IDS] = { 0 };
    int nids = 1;   /* slot 0: id 0 (no IDs) */
    int slot = 0;

    size_t i = 0;
    while (i < len) {
        uint8_t b = d[i++];
        if (b == 0xfe) {   /* long item: skip */
            if (i + 1 >= len) break;
            i += 2 + d[i];
            continue;
        }
        unsigned sz = b & 3;
        if (sz == 3) sz = 4;
        if (i + sz > len) break;
        uint32_t v = 0;
        for (unsigned k = 0; k < sz; k++) v |= (uint32_t)d[i + k] << (8 * k);
        i += sz;
        unsigned type = (b >> 2) & 3, tag = b >> 4;

        if (type == 1) {   /* global */
            if (tag == 0x0) page = v;
            else if (tag == 0x7) rsize = v;
            else if (tag == 0x9) rcount = v;
            else if (tag == 0x8) {
                id = (uint8_t)v;
                slot = -1;
                for (int k = 0; k < nids; k++) if (ids[k] == id) slot = k;
                if (slot < 0 && nids < MAX_IDS) { slot = nids++; ids[slot] = id; bitpos[slot] = 0; }
                if (slot < 0) slot = 0;
            }
        } else if (type == 2) {   /* local */
            uint32_t full = sz == 4 ? v : (page << 16) | v;
            if (tag == 0x0 && nu < MAX_USAGES) usages[nu++] = full;
            else if (tag == 0x1) { umin = full; have_range = true; }
            else if (tag == 0x2) { umax = full; have_range = true; }
        } else if (type == 0) {   /* main */
            if (tag == 0x8) {   /* Input */
                bool constant = v & 0x01, relative = v & 0x04;
                if (page == 0x07 && !constant) out->keyboard = true;
                for (uint32_t f = 0; f < rcount && !constant; f++) {
                    uint32_t u;
                    if (nu) u = usages[f < (uint32_t)nu ? f : (uint32_t)nu - 1];
                    else if (have_range) u = umin + f <= umax ? umin + f : umax;
                    else break;
                    unsigned at = bitpos[slot] + f * rsize;
                    if (u == 0x00090001 && !btn_found && rsize == 1) {
                        btn_found = true;
                        m->btn_bit = at;
                        m->btn_n = (uint8_t)(rcount - f > 8 ? 8 : rcount - f);
                        if (!x_found) m->id = id;
                    } else if (u == 0x00010030 && relative && !x_found) {
                        x_found = true; m->x_bit = at; m->x_size = (uint8_t)rsize; m->id = id;
                    } else if (u == 0x00010031 && relative && !y_found) {
                        y_found = true; m->y_bit = at; m->y_size = (uint8_t)rsize;
                    }
                }
                bitpos[slot] += rsize * rcount;
            }
            nu = 0; have_range = false; umin = umax = 0;   /* locals end at every main item */
        }
    }
    m->ids = nids > 1;
    m->ok = x_found && y_found && m->x_size && m->x_size <= 32 && m->y_size && m->y_size <= 32;
    if (!btn_found) m->btn_n = 0;
}

hid_mouse_report_t hid_mouse_read(const hid_mouse_layout_t *l, const uint8_t *rep, int len)
{
    hid_mouse_report_t r = { 0 };
    if (!l->ok) return r;
    if (l->ids) {
        if (len < 1 || rep[0] != l->id) return r;
        rep++; len--;
    }
    if ((int)((l->x_bit + l->x_size + 7) / 8) > len || (int)((l->y_bit + l->y_size + 7) / 8) > len) return r;
    r.ok = true;
    r.buttons = (uint8_t)get_bits(rep, len, l->btn_bit, l->btn_n);
    r.dx = sign_extend(get_bits(rep, len, l->x_bit, l->x_size), l->x_size);
    r.dy = sign_extend(get_bits(rep, len, l->y_bit, l->y_size), l->y_size);
    return r;
}
