#include "keynav.h"

static int64_t gap(int32_t a1, int32_t a2, int32_t b1, int32_t b2)
{
    /* distance between the intervals [a1,a2] and [b1,b2], 0 when they overlap */
    if (b1 > a2) return (int64_t)b1 - a2;
    if (a1 > b2) return (int64_t)a1 - b2;
    return 0;
}

static int64_t absl(int64_t v) { return v < 0 ? -v : v; }

int keynav_first(const kn_rect_t *r, int n)
{
    int best = -1;
    for (int i = 0; i < n; i++) {
        if (best < 0 || r[i].y1 < r[best].y1 || (r[i].y1 == r[best].y1 && r[i].x1 < r[best].x1)) best = i;
    }
    return best;
}

int keynav_move(const kn_rect_t *r, int n, int cur, kn_dir_t dir)
{
    if (cur < 0 || cur >= n) return keynav_first(r, n);
    const kn_rect_t *c = &r[cur];
    /* centres doubled, to stay in integers */
    int64_t ccx = (int64_t)c->x1 + c->x2, ccy = (int64_t)c->y1 + c->y2;
    int best = -1;
    int64_t best_score = 0;
    for (int i = 0; i < n; i++) {
        if (i == cur) continue;
        const kn_rect_t *o = &r[i];
        int64_t ocx = (int64_t)o->x1 + o->x2, ocy = (int64_t)o->y1 + o->y2;
        int64_t along, across, off;
        /* it must lie that way: its centre beyond ours and its near edge past
           our centre, so that a taller neighbour in the same row is not "below" */
        switch (dir) {
        case KN_RIGHT:
            if (ocx <= ccx || 2 * (int64_t)o->x1 < ccx) continue;
            along = gap(c->x1, c->x2, o->x1, o->x2); across = gap(c->y1, c->y2, o->y1, o->y2); off = absl(ocy - ccy);
            break;
        case KN_LEFT:
            if (ocx >= ccx || 2 * (int64_t)o->x2 > ccx) continue;
            along = gap(c->x1, c->x2, o->x1, o->x2); across = gap(c->y1, c->y2, o->y1, o->y2); off = absl(ocy - ccy);
            break;
        case KN_DOWN:
            if (ocy <= ccy || 2 * (int64_t)o->y1 < ccy) continue;
            along = gap(c->y1, c->y2, o->y1, o->y2); across = gap(c->x1, c->x2, o->x1, o->x2); off = absl(ocx - ccx);
            break;
        default: /* KN_UP */
            if (ocy >= ccy || 2 * (int64_t)o->y2 > ccy) continue;
            along = gap(c->y1, c->y2, o->y1, o->y2); across = gap(c->x1, c->x2, o->x1, o->x2); off = absl(ocx - ccx);
            break;
        }
        /* anything in the same row/column (across = 0) first, then the nearest,
           then the best aligned */
        int64_t score = (across > 0 ? (int64_t)1 << 40 : 0) + across * 8 + along * 2 + off / 4;
        if (best < 0 || score < best_score) {
            best = i;
            best_score = score;
        }
    }
    return best;
}
