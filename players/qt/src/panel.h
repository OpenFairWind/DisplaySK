#pragma once
// The panel: the picture LVGL draws, and the pointer LVGL reads. Shown by one PanelWindow, or by
// two with dual = mirror. The same as backend_sdl.c does for the Raspberry Pi desktop.
#include <QImage>
#include <QList>
#include <QPointF>
#include <deque>
#include <vector>

#include "lvgl.h"

class PanelWindow;

class Panel {
public:
    static Panel &self();
    lv_display_t *create(int w, int h);         // the LVGL display and its pointer
    void addWindow(PanelWindow *w) { m_windows.append(w); }

    const QImage &image() const { return m_image; }     // what the windows show
    QSize viewSize() const { return m_image.size(); }   // the panel, or turned with the layout (turn-window)
    void pointer(QPointF view, bool down);              // in view pixels
    void release();                                     // where it was
    void redraw();                                      // everything again

private:
    static void flushCb(lv_display_t *d, const lv_area_t *area, uint8_t *px);
    static void pointerCb(lv_indev_t *i, lv_indev_data_t *data);
    void flush(const lv_area_t *area, uint8_t *px);
    void setView(int w, int h);

    lv_display_t *m_disp = nullptr;
    int m_w = 0, m_h = 0;                       // the panel's own frame
    std::vector<uint8_t> m_px, m_buf1, m_buf2;  // XRGB8888 = QImage::Format_RGB32
    QImage m_image;                             // over m_px
    QRect m_dirty;
    struct Sample { QPoint pos; bool down = false; };
    std::deque<Sample> m_queue;                 // not read by LVGL yet
    Sample m_last;
    QList<PanelWindow *> m_windows;
};
