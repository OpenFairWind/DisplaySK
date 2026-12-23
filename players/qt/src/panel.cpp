#include "panel.h"
#include "panel_window.h"

extern "C" {
#include "hid_boot.h"
#include "player.h"
#include "player_config.h"
}

Panel &Panel::self()
{
    static Panel p;
    return p;
}

lv_display_t *Panel::create(int w, int h)
{
    m_w = w;
    m_h = h;
    m_px.assign(size_t(w) * size_t(h) * 4, 0);
    setView(w, h);

    const size_t part = size_t(w) * size_t(h) / 4 * 4;      // a quarter of the panel, twice
    m_buf1.resize(part + LV_DRAW_BUF_ALIGN);
    m_buf2.resize(part + LV_DRAW_BUF_ALIGN);
    m_disp = lv_display_create(w, h);
    lv_display_set_color_format(m_disp, LV_COLOR_FORMAT_XRGB8888);
    lv_display_set_buffers(m_disp, lv_draw_buf_align(m_buf1.data(), LV_COLOR_FORMAT_XRGB8888),
                           lv_draw_buf_align(m_buf2.data(), LV_COLOR_FORMAT_XRGB8888), uint32_t(part),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(m_disp, flushCb);

    lv_indev_t *ptr = lv_indev_create();
    lv_indev_set_type(ptr, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(ptr, pointerCb);
    lv_indev_set_display(ptr, m_disp);
    lv_indev_set_gesture_min_distance(ptr, uint8_t(qBound(1, g_cfg.swipe_min_px, 255)));
    lv_indev_set_long_press_time(ptr, uint16_t(g_cfg.long_ms));
    return m_disp;
}

void Panel::setView(int w, int h)
{
    std::fill(m_px.begin(), m_px.end(), uint8_t(0));
    m_image = QImage(m_px.data(), w, h, w * 4, QImage::Format_RGB32);
    fb_target_t snap = { m_px.data(), w * 4, w, h, 0, 0 };
    snapshot_set_target(&snap);
    for (PanelWindow *win : std::as_const(m_windows)) win->viewChanged();
}

void Panel::flushCb(lv_display_t *d, const lv_area_t *area, uint8_t *px)
{
    self().flush(area, px);
    lv_display_flush_ready(d);
}

void Panel::flush(const lv_area_t *area, uint8_t *px)
{
    lv_area_t a = *area;
    if (g_cfg.turn_window) {
        const int w = lv_display_get_horizontal_resolution(m_disp), h = lv_display_get_vertical_resolution(m_disp);
        if (viewSize() != QSize(w, h)) setView(w, h);
    } else {
        panel_area(m_disp, area, &a);
    }
    fb_target_t t = { m_px.data(), int(m_image.bytesPerLine()), m_image.width(), m_image.height(), 0, 0 };
    if (g_cfg.turn_window) blit_area_logical(area, px, &t);
    else blit_area(m_disp, area, px, &t, 1);
    m_dirty |= QRect(QPoint(a.x1, a.y1), QPoint(a.x2, a.y2));
    if (lv_display_flush_is_last(m_disp)) {
        for (PanelWindow *w : std::as_const(m_windows)) w->updateView(m_dirty);
        m_dirty = QRect();
    }
}

// Queued: LVGL reads the pointer every 33 ms, and a quick tap goes down and up between two reads.
void Panel::pointer(QPointF view, bool down)
{
    const Sample s = { QPoint(qBound(0, int(view.x()), viewSize().width() - 1), qBound(0, int(view.y()), viewSize().height() - 1)), down };
    // of the moves the newest is enough; the press itself stays, a swipe is measured from it
    const bool before = m_queue.size() > 1 ? m_queue[m_queue.size() - 2].down : m_last.down;
    if (!m_queue.empty() && m_queue.back().down == down && before == down) m_queue.back() = s;
    else m_queue.push_back(s);
}

void Panel::release()
{
    if (!m_queue.empty()) m_queue.push_back({ m_queue.back().pos, false });
    else m_last.down = false;
}

void Panel::pointerCb(lv_indev_t *, lv_indev_data_t *data)
{
    Panel &p = self();
    if (!p.m_queue.empty()) {
        p.m_last = p.m_queue.front();
        p.m_queue.pop_front();
    }
    int32_t x = p.m_last.pos.x(), y = p.m_last.pos.y();
    bool down = p.m_last.down;
    if (g_cfg.turn_window) {   // the view, as seen -> the panel's frame, which LVGL rotates back
        const int rot = int(lv_display_get_rotation(p.m_disp)) * 90;   // LV_DISPLAY_ROTATION_0 .. _270 = 0 .. 3
        hid_screen_to_panel(rot, p.m_w, p.m_h, p.m_last.pos.x(), p.m_last.pos.y(), &x, &y);
    }
    test_pointer(&x, &y, &down);
    data->point.x = x;
    data->point.y = y;
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    data->continue_reading = !p.m_queue.empty();
}

void Panel::redraw()
{
    for (PanelWindow *w : std::as_const(m_windows)) w->update();
}
