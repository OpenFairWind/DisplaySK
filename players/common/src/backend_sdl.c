/*
 * SDL2 back-end: the panel in a window (or full screen) on Windows, macOS,
 * Linux desktops and Raspberry Pi OS with a window manager.
 *
 * The window shows the panel as it is mounted: a portrait layout turns the
 * picture inside it, as on the HDMI screen. Mouse and touch go to LVGL in the
 * panel's frame (LVGL rotates them back), keys go to the UI as from a USB
 * keyboard. dual = mirror opens one window per display with the same picture.
 * F11 toggles full screen.
 *
 * turn-window = yes (desktops): the window itself turns to portrait for a
 * portrait layout, instead of the picture turning inside a landscape window.
 * The display's rotation (from the plugin) is the same; only the view differs.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "esp_log.h"
#include "hid_boot.h"
#include "hid_touch_desc.h"
#include "player.h"
#include "player_config.h"

static const char *TAG = "sdl";

#define MAXW 2
static int s_nw;
static SDL_Window *s_win[MAXW];
static SDL_Renderer *s_ren[MAXW];
static touch_queue_t s_touch;
static SDL_Texture *s_tex[MAXW];
static uint8_t *s_shadow;                /* the panel (or the view), XRGB8888 */
static int s_pw, s_ph;                   /* panel */
static int s_vw, s_vh;                   /* what the windows show: the panel, or the turned view */
static lv_area_t s_dirty;
static bool s_has_dirty;
static lv_display_t *s_disp;

static void present(void)
{
    if (!s_has_dirty) return;
    SDL_Rect r = { s_dirty.x1, s_dirty.y1, s_dirty.x2 - s_dirty.x1 + 1, s_dirty.y2 - s_dirty.y1 + 1 };
    for (int i = 0; i < s_nw; i++) {
        SDL_UpdateTexture(s_tex[i], &r, s_shadow + (size_t)r.y * (size_t)s_vw * 4 + (size_t)r.x * 4, s_vw * 4);
        SDL_SetRenderDrawColor(s_ren[i], 0, 0, 0, 255);
        SDL_RenderClear(s_ren[i]);
        SDL_RenderCopy(s_ren[i], s_tex[i], NULL, NULL);
        SDL_RenderPresent(s_ren[i]);
    }
    s_has_dirty = false;
}

/* The view changed size (turn-window: portrait <-> landscape): new textures and window shape. */
static void set_view(int w, int h)
{
    bool turned = (w > h) != (s_vw > s_vh);
    s_vw = w;
    s_vh = h;
    for (int i = 0; i < s_nw; i++) {
        if (s_tex[i]) SDL_DestroyTexture(s_tex[i]);
        s_tex[i] = SDL_CreateTexture(s_ren[i], SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        SDL_RenderSetLogicalSize(s_ren[i], w, h);   /* letterbox; mouse events in view pixels */
        if (turned && !(SDL_GetWindowFlags(s_win[i]) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED))) {
            int ww, wh;
            SDL_GetWindowSize(s_win[i], &ww, &wh);
            SDL_SetWindowSize(s_win[i], wh, ww);
        }
    }
    memset(s_shadow, 0, (size_t)w * (size_t)h * 4);
    fb_target_t snap = { s_shadow, w * 4, w, h, 0, 0 };
    snapshot_set_target(&snap);
}

static void flush_cb(lv_display_t *d, const lv_area_t *area, uint8_t *px)
{
    lv_area_t pa;
    if (g_cfg.turn_window) {
        int lw = (int)lv_display_get_horizontal_resolution(d), lh = (int)lv_display_get_vertical_resolution(d);
        if (lw != s_vw || lh != s_vh) set_view(lw, lh);
        fb_target_t t = { s_shadow, s_vw * 4, s_vw, s_vh, 0, 0 };
        blit_area_logical(area, px, &t);
        pa = *area;
    } else {
        fb_target_t t = { s_shadow, s_pw * 4, s_pw, s_ph, 0, 0 };
        blit_area(d, area, px, &t, 1);
        panel_area(d, area, &pa);
    }
    if (pa.x1 < 0) pa.x1 = 0;
    if (pa.y1 < 0) pa.y1 = 0;
    if (pa.x2 >= s_vw) pa.x2 = s_vw - 1;
    if (pa.y2 >= s_vh) pa.y2 = s_vh - 1;
    if (!s_has_dirty) s_dirty = pa;
    else {
        if (pa.x1 < s_dirty.x1) s_dirty.x1 = pa.x1;
        if (pa.y1 < s_dirty.y1) s_dirty.y1 = pa.y1;
        if (pa.x2 > s_dirty.x2) s_dirty.x2 = pa.x2;
        if (pa.y2 > s_dirty.y2) s_dirty.y2 = pa.y2;
    }
    s_has_dirty = true;
    if (lv_display_flush_is_last(d)) present();
    lv_display_flush_ready(d);
}

static void pointer_cb(lv_indev_t *i, lv_indev_data_t *data)
{
    (void)i;
    uint16_t tx, ty;
    bool more, down = touch_queue_read(&s_touch, 0, &tx, &ty, &more);
    int32_t x = tx, y = ty;
    data->continue_reading = more;
    if (g_cfg.turn_window) {
        /* view (as seen) -> panel frame, which LVGL rotates back */
        int rot = 0;
        switch (lv_display_get_rotation(s_disp)) {
        case LV_DISPLAY_ROTATION_90: rot = 90; break;
        case LV_DISPLAY_ROTATION_180: rot = 180; break;
        case LV_DISPLAY_ROTATION_270: rot = 270; break;
        default: break;
        }
        hid_screen_to_panel(rot, s_pw, s_ph, tx, ty, &x, &y);
    }
    test_pointer(&x, &y, &down);
    data->point.x = x;
    data->point.y = y;
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static bool open_window(int idx, int display)
{
    int nd = SDL_GetNumVideoDisplays();
    if (display >= nd) {
        ESP_LOGW(TAG, "display %d not found (%d connected): using display 0", display, nd);
        display = 0;
    }
    SDL_Rect ub = { 0, 0, s_pw, s_ph };
    SDL_GetDisplayUsableBounds(display, &ub);
    /* a window that fits the desktop, with the panel's aspect */
    int ww = s_pw, wh = s_ph;
    if (ww > ub.w * 9 / 10 || wh > ub.h * 9 / 10) {
        double k = (double)ub.w * 0.9 / ww;
        if ((double)ub.h * 0.9 / wh < k) k = (double)ub.h * 0.9 / wh;
        ww = (int)(ww * k);
        wh = (int)(wh * k);
    }
    Uint32 fl = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (g_cfg.fullscreen) fl |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    if (!g_cfg.window_frame) fl |= SDL_WINDOW_BORDERLESS;
    char title[96];
    snprintf(title, sizeof title, "DisplaySK %s", g_cfg.id);
    s_win[idx] = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED_DISPLAY(display), SDL_WINDOWPOS_CENTERED_DISPLAY(display), ww, wh, fl);
    if (!s_win[idx]) { ESP_LOGE(TAG, "window: %s", SDL_GetError()); return false; }
    s_ren[idx] = SDL_CreateRenderer(s_win[idx], -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!s_ren[idx]) s_ren[idx] = SDL_CreateRenderer(s_win[idx], -1, SDL_RENDERER_SOFTWARE);
    if (!s_ren[idx]) { ESP_LOGE(TAG, "renderer: %s", SDL_GetError()); return false; }
    SDL_RenderSetLogicalSize(s_ren[idx], s_vw, s_vh);   /* letterbox; mouse events in view pixels */
    s_tex[idx] = SDL_CreateTexture(s_ren[idx], SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, s_vw, s_vh);
    if (!s_tex[idx]) { ESP_LOGE(TAG, "texture: %s", SDL_GetError()); return false; }
    ESP_LOGI(TAG, "window on display %d (%s), panel %dx%d%s", display, SDL_GetDisplayName(display), s_pw, s_ph,
             g_cfg.fullscreen ? ", full screen" : "");
    return true;
}

lv_display_t *backend_sdl_create(void)
{
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "0");
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
#ifdef SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
#endif
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        ESP_LOGE(TAG, "SDL_Init: %s", SDL_GetError());
        return NULL;
    }
    s_pw = g_cfg.width > 0 ? g_cfg.width : 1280;
    s_ph = g_cfg.height > 0 ? g_cfg.height : 720;
    s_vw = s_pw;
    s_vh = s_ph;
    s_shadow = calloc((size_t)s_pw * (size_t)s_ph, 4);
    if (!s_shadow) return NULL;
    fb_target_t snap = { s_shadow, s_pw * 4, s_pw, s_ph, 0, 0 };
    snapshot_set_target(&snap);
    int first = g_cfg.output[0] ? atoi(g_cfg.output) : 0;
    s_nw = 0;
    if (!open_window(s_nw++, first)) return NULL;
    if (g_cfg.dual == PD_MIRROR) {
        int second = g_cfg.output2[0] ? atoi(g_cfg.output2) : first + 1;
        if (second < SDL_GetNumVideoDisplays() && open_window(s_nw, second)) s_nw++;
        else ESP_LOGW(TAG, "mirror: no second display, one window only");
    }
    if (g_cfg.hide_cursor || g_cfg.fullscreen) SDL_ShowCursor(SDL_DISABLE);

    s_disp = lv_display_create(s_pw, s_ph);
    lv_display_set_color_format(s_disp, LV_COLOR_FORMAT_XRGB8888);
    size_t bsz = (size_t)s_pw * (size_t)s_ph / 4 * 4;
    void *b1 = malloc(bsz), *b2 = malloc(bsz);
    if (!b1 || !b2) return NULL;
    lv_display_set_buffers(s_disp, b1, b2, (uint32_t)bsz, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(s_disp, flush_cb);

    lv_indev_t *ptr = lv_indev_create();
    lv_indev_set_type(ptr, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(ptr, pointer_cb);
    lv_indev_set_display(ptr, s_disp);
    lv_indev_set_gesture_min_distance(ptr, g_cfg.swipe_min_px);
    lv_indev_set_long_press_time(ptr, (uint16_t)g_cfg.long_ms);
    SDL_StartTextInput();
    return s_disp;
}

static uint32_t sdl_key(const SDL_KeyboardEvent *k)
{
    bool shift = k->keysym.mod & KMOD_SHIFT;
    switch (k->keysym.sym) {
    case SDLK_RETURN: case SDLK_KP_ENTER: return HK_ENTER;
    case SDLK_ESCAPE: return HK_ESC;
    case SDLK_BACKSPACE: return HK_BACKSPACE;
    case SDLK_TAB: return shift ? HK_PREV : HK_NEXT;
    case SDLK_UP: return HK_UP;
    case SDLK_DOWN: return HK_DOWN;
    case SDLK_LEFT: return HK_LEFT;
    case SDLK_RIGHT: return HK_RIGHT;
    case SDLK_HOME: return HK_HOME;
    case SDLK_END: return HK_END;
    case SDLK_PAGEUP: return HK_PGUP;
    case SDLK_PAGEDOWN: return HK_PGDN;
    case SDLK_DELETE: return HK_DEL;
    case SDLK_F2: return HK_F2;
    default: return 0;
    }
}

/* Queued: a quick tap goes down and up between two reads. */
static void pointer_event(bool down, int32_t x, int32_t y, uint32_t ms)
{
    x = x < 0 ? 0 : x >= s_vw ? s_vw - 1 : x;
    y = y < 0 ? 0 : y >= s_vh ? s_vh - 1 : y;
    touch_queue_feed(&s_touch, down, (uint16_t)x, (uint16_t)y, ms);
}

/* A touch with a window also arrives as mouse events (SDL makes them). On the Linux
 * console (SDL_VIDEODRIVER=kmsdrm) SDL reads the touchscreen itself, names no window
 * and makes no mouse events: use the finger. x and y are 0..1 of the view, letterbox
 * already taken off (SDL_RenderSetLogicalSize). The first finger down is the pointer. */
static void finger_event(const SDL_TouchFingerEvent *f)
{
    static bool active;
    static SDL_TouchID touch;
    static SDL_FingerID finger;
    if (f->windowID != 0 || f->touchId == SDL_MOUSE_TOUCHID) return;
    if (f->type == SDL_FINGERDOWN) {
        if (active) return;
        active = true;
        touch = f->touchId;
        finger = f->fingerId;
    } else if (!active || f->touchId != touch || f->fingerId != finger) {
        return;
    }
    if (f->type == SDL_FINGERUP) active = false;
    pointer_event(f->type != SDL_FINGERUP, (int32_t)(f->x * (float)(s_vw - 1) + 0.5f), (int32_t)(f->y * (float)(s_vh - 1) + 0.5f), f->timestamp);
}

bool backend_sdl_poll(void)
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT:
            return false;
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_CLOSE) return false;
            if (e.window.event == SDL_WINDOWEVENT_EXPOSED || e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                if (s_disp) lv_obj_invalidate(lv_display_get_screen_active(s_disp));
            }
            break;
        case SDL_MOUSEMOTION:
            if (s_touch.raw) pointer_event(true, e.motion.x, e.motion.y, e.motion.timestamp);
            break;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            if (e.button.button != SDL_BUTTON_LEFT) break;
            pointer_event(e.type == SDL_MOUSEBUTTONDOWN, e.button.x, e.button.y, e.button.timestamp);
            break;
        case SDL_FINGERDOWN:
        case SDL_FINGERMOTION:
        case SDL_FINGERUP:
            finger_event(&e.tfinger);
            break;
        case SDL_KEYDOWN: {
            if (e.key.repeat) break;
            if (e.key.keysym.sym == SDLK_F11) {
                g_cfg.fullscreen = !g_cfg.fullscreen;
                for (int i = 0; i < s_nw; i++) SDL_SetWindowFullscreen(s_win[i], g_cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
                SDL_ShowCursor(g_cfg.fullscreen || g_cfg.hide_cursor ? SDL_DISABLE : SDL_ENABLE);
                break;
            }
            if ((e.key.keysym.mod & KMOD_GUI) && e.key.keysym.sym == SDLK_q) return false;
            uint32_t k = sdl_key(&e.key);
            if (k) player_key(k);
            break;
        }
        case SDL_TEXTINPUT:
            for (const unsigned char *p = (const unsigned char *)e.text.text; *p; p++) {
                if (*p >= 0x20 && *p < 0x7F) player_key(*p);   /* US ASCII, as the board's keyboard */
            }
            break;
        default:
            break;
        }
    }
    return true;
}

void backend_sdl_wait(uint32_t ms)
{
    if (ms > 20) ms = 20;
    SDL_WaitEventTimeout(NULL, (int)ms);
}
