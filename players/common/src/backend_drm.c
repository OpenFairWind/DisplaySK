/*
 * DRM/KMS back-end (Linux without a window manager: Raspberry Pi OS Lite, any
 * console): draws straight into a dumb buffer scanned out on an HDMI output.
 *
 *  - the panel is the output's mode closest to --size (1280x720 by default, as
 *    the board drives its HDMI panel); when they differ the display hardware scales
 *    the panel to fit (a plane), or it is centred where that cannot be done
 *  - dual = mirror: the same picture on two outputs, each with its own buffer
 *  - dual = independent: the supervisor leases each output to its own player
 *    (drm_lease_outputs below) and hands the lease fd down (--drm-fd)
 * The rotation from the layout is done in software when copying, as on the board.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <drm_fourcc.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#include "esp_log.h"
#include "player.h"
#include "player_config.h"

static const char *TAG = "drm";

typedef struct {
    uint32_t conn, crtc, fb, handle;
    drmModeModeInfo mode;
    uint8_t *map;
    uint32_t pitch;
    size_t size;
    char name[32];
    int vx, vy, vw, vh;          /* where the scaled panel is on the screen; vw = 0: not scaled */
} output_t;

static int s_fd = -1;
static output_t s_out[2];
static int s_nout;
static fb_target_t s_tgt[2];

static const char *conn_type(uint32_t t)
{
    switch (t) {
    case DRM_MODE_CONNECTOR_HDMIA: return "HDMI-A";
    case DRM_MODE_CONNECTOR_HDMIB: return "HDMI-B";
    case DRM_MODE_CONNECTOR_DSI: return "DSI";
    case DRM_MODE_CONNECTOR_DPI: return "DPI";
    case DRM_MODE_CONNECTOR_Composite: return "Composite";
    case DRM_MODE_CONNECTOR_DisplayPort: return "DP";
    case DRM_MODE_CONNECTOR_eDP: return "eDP";
    case DRM_MODE_CONNECTOR_VGA: return "VGA";
    case DRM_MODE_CONNECTOR_DVID: return "DVI-D";
    case DRM_MODE_CONNECTOR_VIRTUAL: return "Virtual";
    case DRM_MODE_CONNECTOR_WRITEBACK: return "Writeback";
    default: return "Unknown";
    }
}

static void conn_name(const drmModeConnector *c, char *out, size_t n)
{
    snprintf(out, n, "%s-%u", conn_type(c->connector_type), c->connector_type_id);
}

/* Open the card: the given one, else the first with a connected output
   (Pi 5: card0 is the 3D unit, card1 the display). */
static int open_card(void)
{
    if (g_cfg.card[0]) {
        int fd = open(g_cfg.card, O_RDWR | O_CLOEXEC);
        if (fd < 0) ESP_LOGE(TAG, "%s: %s", g_cfg.card, strerror(errno));
        return fd;
    }
    for (int i = 0; i < 8; i++) {
        char p[32];
        snprintf(p, sizeof p, "/dev/dri/card%d", i);
        int fd = open(p, O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;
        drmModeRes *r = drmModeGetResources(fd);
        bool ok = false;
        for (int k = 0; r && k < r->count_connectors && !ok; k++) {
            drmModeConnector *c = drmModeGetConnector(fd, r->connectors[k]);
            if (c && c->connection == DRM_MODE_CONNECTED && c->count_modes > 0) ok = true;
            drmModeFreeConnector(c);
        }
        drmModeFreeResources(r);
        if (ok) { ESP_LOGI(TAG, "using %s", p); return fd; }
        close(fd);
    }
    ESP_LOGW(TAG, "no DRM card with a connected output");
    return -1;
}

/* The mode closest to the wanted panel size: exact size first (preferred, then 60 Hz),
   else the output's preferred mode. */
static drmModeModeInfo pick_mode(const drmModeConnector *c)
{
    int best = -1, score = -1;
    for (int i = 0; i < c->count_modes; i++) {
        const drmModeModeInfo *m = &c->modes[i];
        if (g_cfg.width && g_cfg.height && (m->hdisplay != g_cfg.width || m->vdisplay != g_cfg.height)) continue;
        if (m->flags & DRM_MODE_FLAG_INTERLACE) continue;
        int s = (m->type & DRM_MODE_TYPE_PREFERRED ? 4 : 0) + (m->vrefresh == 60 ? 2 : 0) + (m->vrefresh >= 50 && m->vrefresh <= 60 ? 1 : 0);
        if (s > score) { score = s; best = i; }
    }
    if (best < 0) {
        for (int i = 0; i < c->count_modes; i++) if (c->modes[i].type & DRM_MODE_TYPE_PREFERRED) { best = i; break; }
        if (best < 0) best = 0;
        if (g_cfg.width) ESP_LOGW(TAG, "no %dx%d mode: using %dx%d", g_cfg.width, g_cfg.height, c->modes[best].hdisplay, c->modes[best].vdisplay);
    }
    return c->modes[best];
}

static bool crtc_taken(uint32_t crtc, int upto)
{
    for (int i = 0; i < upto; i++) if (s_out[i].crtc == crtc) return true;
    return false;
}

static uint32_t find_crtc(int fd, drmModeRes *r, drmModeConnector *c, int idx)
{
    if (c->encoder_id) {
        drmModeEncoder *e = drmModeGetEncoder(fd, c->encoder_id);
        uint32_t crtc = e ? e->crtc_id : 0;
        drmModeFreeEncoder(e);
        if (crtc && !crtc_taken(crtc, idx)) return crtc;
    }
    for (int i = 0; i < c->count_encoders; i++) {
        drmModeEncoder *e = drmModeGetEncoder(fd, c->encoders[i]);
        if (!e) continue;
        for (int k = 0; k < r->count_crtcs; k++) {
            if ((e->possible_crtcs & (1u << k)) && !crtc_taken(r->crtcs[k], idx)) {
                drmModeFreeEncoder(e);
                return r->crtcs[k];
            }
        }
        drmModeFreeEncoder(e);
    }
    return 0;
}

/* Connected outputs in order; want1/want2 pick them by name. */
static int list_outputs(int fd, drmModeRes *r, const char *want1, const char *want2, uint32_t ids[2], char names[2][32])
{
    int n = 0;
    const char *want[2] = { want1, want2 };
    for (int w = 0; w < 2; w++) {
        for (int k = 0; k < r->count_connectors && n == w; k++) {
            drmModeConnector *c = drmModeGetConnector(fd, r->connectors[k]);
            if (!c) continue;
            char nm[32];
            conn_name(c, nm, sizeof nm);
            bool ok = c->connection == DRM_MODE_CONNECTED && c->count_modes > 0 && c->connector_type != DRM_MODE_CONNECTOR_WRITEBACK;
            if (ok && want[w] && want[w][0]) ok = !strcmp(nm, want[w]);
            if (ok && n == 1 && ids[0] == c->connector_id) ok = false;
            if (ok) { ids[n] = c->connector_id; snprintf(names[n], 32, "%s", nm); n++; }
            drmModeFreeConnector(c);
        }
    }
    return n;
}

static bool make_buffer(int fd, output_t *o, int w, int h)
{
    struct drm_mode_create_dumb cd = { .width = (uint32_t)w, .height = (uint32_t)h, .bpp = 32 };
    if (drmIoctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &cd) < 0) { ESP_LOGE(TAG, "dumb buffer: %s", strerror(errno)); return false; }
    uint32_t handles[4] = { cd.handle }, pitches[4] = { cd.pitch }, offsets[4] = { 0 }, fb;
    if (drmModeAddFB2(fd, cd.width, cd.height, DRM_FORMAT_XRGB8888, handles, pitches, offsets, &fb, 0) < 0) {
        ESP_LOGE(TAG, "framebuffer: %s", strerror(errno));
        return false;
    }
    struct drm_mode_map_dumb md = { .handle = cd.handle };
    if (drmIoctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &md) < 0) return false;
    void *map = mmap(NULL, cd.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)md.offset);
    if (map == MAP_FAILED) return false;
    memset(map, 0, cd.size);
    o->handle = cd.handle;
    o->pitch = cd.pitch;
    o->size = cd.size;
    o->fb = fb;
    o->map = map;
    return true;
}

static uint32_t primary_plane(int fd, uint32_t crtc, drmModeRes *r);

/* The panel in a buffer of its own, scaled by the display hardware to fit the screen.
   false: the picture stays as it was (this hardware cannot scale it). */
static bool scale_output(int fd, drmModeRes *r, output_t *o, int pw, int ph)
{
    const int sw = o->mode.hdisplay, sh = o->mode.vdisplay;
    const bool wide = (int64_t)pw * sh >= (int64_t)ph * sw;
    const int w = wide ? sw : pw * sh / ph, h = wide ? ph * sw / pw : sh;
    const uint32_t plane = primary_plane(fd, o->crtc, r);
    output_t p = *o;
    if (!plane || !make_buffer(fd, &p, pw, ph)) return false;
    p.vx = (sw - w) / 2; p.vy = (sh - h) / 2; p.vw = w; p.vh = h;
    if (drmModeSetPlane(fd, plane, o->crtc, p.fb, 0, p.vx, p.vy, (uint32_t)w, (uint32_t)h, 0, 0, (uint32_t)pw << 16, (uint32_t)ph << 16) < 0) {
        ESP_LOGW(TAG, "%s: cannot scale %dx%d (%s): centred", o->name, pw, ph, strerror(errno));
        munmap(p.map, p.size);
        drmModeRmFB(fd, p.fb);
        struct drm_mode_destroy_dumb dd = { .handle = p.handle };
        drmIoctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &dd);
        return false;
    }
    *o = p;
    ESP_LOGI(TAG, "%s: %dx%d scaled to %dx%d", o->name, pw, ph, w, h);
    return true;
}

static bool setup_output(int fd, drmModeRes *r, uint32_t conn_id, int idx)
{
    output_t *o = &s_out[idx];
    memset(o, 0, sizeof *o);
    drmModeConnector *c = drmModeGetConnector(fd, conn_id);
    if (!c) return false;
    conn_name(c, o->name, sizeof o->name);
    o->conn = conn_id;
    o->mode = pick_mode(c);
    o->crtc = find_crtc(fd, r, c, idx);
    drmModeFreeConnector(c);
    if (!o->crtc) { ESP_LOGE(TAG, "%s: no free CRTC", o->name); return false; }

    if (!make_buffer(fd, o, o->mode.hdisplay, o->mode.vdisplay)) return false;
    if (drmModeSetCrtc(fd, o->crtc, o->fb, 0, 0, &o->conn, 1, &o->mode) < 0) {
        ESP_LOGE(TAG, "%s: mode set failed: %s (another program owns the screen? a desktop running?)", o->name, strerror(errno));
        return false;
    }
    ESP_LOGI(TAG, "%s: %dx%d@%d", o->name, o->mode.hdisplay, o->mode.vdisplay, o->mode.vrefresh);
    return true;
}

static void flush_cb(lv_display_t *d, const lv_area_t *area, uint8_t *px)
{
    blit_area(d, area, px, s_tgt, s_nout);
    lv_display_flush_ready(d);
}

lv_display_t *backend_drm_create(void)
{
    s_fd = g_cfg.drm_fd >= 0 ? g_cfg.drm_fd : open_card();
    if (s_fd < 0) return NULL;
    drmSetClientCap(s_fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);
    drmModeRes *r = drmModeGetResources(s_fd);
    if (!r) { ESP_LOGE(TAG, "no KMS resources"); goto fail; }
    uint32_t ids[2];
    char names[2][32];
    int n = list_outputs(s_fd, r, g_cfg.output, g_cfg.dual == PD_MIRROR ? g_cfg.output2 : NULL, ids, names);
    if (n == 0) {
        ESP_LOGW(TAG, "no connected output%s%s", g_cfg.output[0] ? " named " : "", g_cfg.output);
        drmModeFreeResources(r);
        goto fail;
    }
    if (g_cfg.dual != PD_MIRROR) n = 1;
    else if (n < 2) ESP_LOGW(TAG, "mirror: only %s is connected", names[0]);
    s_nout = 0;
    for (int i = 0; i < n; i++) {
        if (!setup_output(s_fd, r, ids[i], i)) {
            if (i == 0) { drmModeFreeResources(r); goto fail; }
            break;
        }
        s_nout++;
    }

    /* the panel: the wanted size, or the first output's mode */
    int pw = g_cfg.width ? g_cfg.width : s_out[0].mode.hdisplay;
    int ph = g_cfg.height ? g_cfg.height : s_out[0].mode.vdisplay;
    for (int i = 0; i < s_nout; i++) {
        output_t *o = &s_out[i];
        if ((pw != o->mode.hdisplay || ph != o->mode.vdisplay) && scale_output(s_fd, r, o, pw, ph)) {
            s_tgt[i] = (fb_target_t){ o->map, (int)o->pitch, pw, ph, 0, 0 };
            continue;
        }
        s_tgt[i] = (fb_target_t){ o->map, (int)o->pitch, o->mode.hdisplay, o->mode.vdisplay,
                                  (o->mode.hdisplay - pw) / 2, (o->mode.vdisplay - ph) / 2 };
    }
    drmModeFreeResources(r);
    if (s_out[0].vw) input_evdev_view(s_out[0].mode.hdisplay, s_out[0].mode.vdisplay, s_out[0].vx, s_out[0].vy, s_out[0].vw, s_out[0].vh);
    else input_evdev_view(s_tgt[0].w, s_tgt[0].h, s_tgt[0].ox, s_tgt[0].oy, pw, ph);
    fb_target_t snap = { s_tgt[0].px + (size_t)(s_tgt[0].oy > 0 ? s_tgt[0].oy : 0) * s_tgt[0].stride + (size_t)(s_tgt[0].ox > 0 ? s_tgt[0].ox : 0) * 4,
                         s_tgt[0].stride, pw < s_tgt[0].w ? pw : s_tgt[0].w, ph < s_tgt[0].h ? ph : s_tgt[0].h, 0, 0 };
    snapshot_set_target(&snap);

    lv_display_t *d = lv_display_create(pw, ph);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_XRGB8888);
    size_t bsz = (size_t)pw * (size_t)ph / 4 * 4;
    void *b1 = malloc(bsz), *b2 = malloc(bsz);
    if (!b1 || !b2) goto fail;
    lv_display_set_buffers(d, b1, b2, (uint32_t)bsz, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush_cb);
    return d;
fail:
    if (s_fd >= 0 && g_cfg.drm_fd < 0) close(s_fd);
    s_fd = -1;
    return NULL;
}

/* ---------------------------------------------------------------- leases -- */

static uint32_t primary_plane(int fd, uint32_t crtc, drmModeRes *r)
{
    int crtc_idx = -1;
    for (int k = 0; k < r->count_crtcs; k++) if (r->crtcs[k] == crtc) crtc_idx = k;
    drmModePlaneRes *pr = drmModeGetPlaneResources(fd);
    uint32_t found = 0;
    for (uint32_t i = 0; pr && i < pr->count_planes && !found; i++) {
        drmModePlane *p = drmModeGetPlane(fd, pr->planes[i]);
        if (!p) continue;
        if (crtc_idx >= 0 && (p->possible_crtcs & (1u << crtc_idx))) {
            drmModeObjectProperties *props = drmModeObjectGetProperties(fd, p->plane_id, DRM_MODE_OBJECT_PLANE);
            for (uint32_t k = 0; props && k < props->count_props; k++) {
                drmModePropertyRes *pp = drmModeGetProperty(fd, props->props[k]);
                if (pp && !strcmp(pp->name, "type") && props->prop_values[k] == DRM_PLANE_TYPE_PRIMARY) found = p->plane_id;
                drmModeFreeProperty(pp);
            }
            drmModeFreeObjectProperties(props);
        }
        drmModeFreePlane(p);
    }
    drmModeFreePlaneResources(pr);
    return found;
}

/* Called by the supervisor: lease two connected outputs (connector, CRTC, primary
   plane) to two players. Returns 0 and the lessee fds (inherited by the children). */
int drm_lease_outputs(const char *want1, const char *want2, int fds[2], char names[2][32])
{
    int fd = open_card();
    if (fd < 0) return -1;
    drmSetClientCap(fd, DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1);
    drmSetClientCap(fd, DRM_CLIENT_CAP_ATOMIC, 1);
    drmModeRes *r = drmModeGetResources(fd);
    uint32_t ids[2];
    int n = r ? list_outputs(fd, r, want1, want2, ids, names) : 0;
    if (n < 2) {
        if (r) drmModeFreeResources(r);
        close(fd);
        return -1;
    }
    memset(s_out, 0, sizeof s_out);
    for (int i = 0; i < 2; i++) {
        drmModeConnector *c = drmModeGetConnector(fd, ids[i]);
        s_out[i].crtc = c ? find_crtc(fd, r, c, i) : 0;
        drmModeFreeConnector(c);
        uint32_t plane = s_out[i].crtc ? primary_plane(fd, s_out[i].crtc, r) : 0;
        if (!s_out[i].crtc || !plane) {
            ESP_LOGE(TAG, "%s: no CRTC/plane to lease", names[i]);
            drmModeFreeResources(r);
            close(fd);
            return -1;
        }
        uint32_t objs[3] = { ids[i], s_out[i].crtc, plane };
        uint32_t lessee = 0;
        fds[i] = drmModeCreateLease(fd, objs, 3, 0 /* inherited by the child: no O_CLOEXEC */, &lessee);
        if (fds[i] < 0) {
            ESP_LOGE(TAG, "lease of %s failed: %s", names[i], strerror(-fds[i]));
            drmModeFreeResources(r);
            close(fd);
            return -1;
        }
        ESP_LOGI(TAG, "%s leased (lessee %u)", names[i], lessee);
    }
    drmModeFreeResources(r);
    /* fd stays open: closing the lessor would revoke the leases */
    return 0;
}
