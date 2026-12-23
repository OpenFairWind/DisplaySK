#pragma once
// A window (or the whole screen) that shows the panel, letterboxed, and sends touch, mouse and
// keys to it. Drawn by QPainter in software: the picture is a bitmap that LVGL has drawn already,
// so this needs no GPU and runs headless (QT_QPA_PLATFORM=offscreen).
#include <QRasterWindow>

class PanelWindow : public QRasterWindow {
    Q_OBJECT
public:
    explicit PanelWindow(QScreen *screen);
    void open();
    void updateView(const QRect &view);   // this part of the panel changed
    void viewChanged();                   // the view turned: turn the window with it

protected:
    bool event(QEvent *e) override;
    void paintEvent(QPaintEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void touchEvent(QTouchEvent *e) override;

private:
    QRectF target() const;                // where the panel is, in window coordinates
    QPointF toView(QPointF window) const;
    void toggleFullScreen();
    void updateCursor();

    QSize m_view;
    int m_finger = -1;                    // the first finger down is the pointer
};
