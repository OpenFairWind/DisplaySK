#include "panel_window.h"
#include "panel.h"
#include "platform.h"

#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QScreen>

extern "C" {
#include "esp_log.h"
#include "hid_boot.h"
#include "player.h"
#include "player_config.h"
#include "settings_ui.h"
}

static const char *TAG = "qt";

#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
static constexpr bool kMobile = true;     // always the whole screen
#else
static constexpr bool kMobile = false;
#endif

PanelWindow::PanelWindow(QScreen *screen) : m_view(Panel::self().viewSize())
{
    setScreen(screen);
    setTitle(QStringLiteral("DisplaySK %1").arg(QString::fromUtf8(g_cfg.id)));
    if (!g_cfg.window_frame) setFlag(Qt::FramelessWindowHint);
    // a window that fits the desktop, with the panel's aspect
    const QRect desk = screen->availableGeometry();
    QSizeF s = m_view;
    if (s.width() > desk.width() * 0.9 || s.height() > desk.height() * 0.9) s.scale(QSizeF(desk.size()) * 0.9, Qt::KeepAspectRatio);
    QRect g(QPoint(), s.toSize());
    g.moveCenter(desk.center());
    setGeometry(g);
}

void PanelWindow::open()
{
#ifdef Q_OS_ANDROID
    // Started while the device turns (held sideways, opened from an upright home screen): Qt 6.8 learns
    // the screen's new size after the window has opened and leaves the window at the old one.
    connect(screen(), &QScreen::geometryChanged, this, [this](const QRect &g) {
        if (geometry() != g) setGeometry(g);
        update();
    });
#endif
    if (g_cfg.fullscreen || kMobile) showFullScreen();
    else show();
    updateCursor();
    ESP_LOGI(TAG, "window on screen %d (%s), panel %dx%d%s", int(QGuiApplication::screens().indexOf(screen())),
             qPrintable(screen()->name()), m_view.width(), m_view.height(),
             g_cfg.fullscreen || kMobile ? ", full screen" : "");
}

void PanelWindow::updateCursor()
{
    if (g_cfg.hide_cursor || g_cfg.fullscreen) setCursor(Qt::BlankCursor);
    else unsetCursor();
}

void PanelWindow::toggleFullScreen()
{
    g_cfg.fullscreen = !g_cfg.fullscreen;
    if (g_cfg.fullscreen) showFullScreen();
    else showNormal();
    updateCursor();
}

// Whole physical pixels, so a panel shown 1:1 stays sharp.
QRectF PanelWindow::target() const
{
    const qreal dpr = devicePixelRatio();
    const QMargins m = platformObscured(this);
    const QSizeF win = QSizeF(size().shrunkBy(m)) * dpr;
    const QSizeF s = QSizeF(m_view).scaled(win, Qt::KeepAspectRatio).toSize();
    const QPointF o(qRound(m.left() * dpr + (win.width() - s.width()) / 2), qRound(m.top() * dpr + (win.height() - s.height()) / 2));
    return QRectF(o / dpr, s / dpr);
}

QPointF PanelWindow::toView(QPointF p) const
{
    const QRectF t = target();
    if (t.isEmpty()) return {};
    return { (p.x() - t.x()) * m_view.width() / t.width(), (p.y() - t.y()) * m_view.height() / t.height() };
}

void PanelWindow::updateView(const QRect &v)
{
#ifdef Q_OS_ANDROID
    Q_UNUSED(v);
    update();       // Qt's Android window shows parts of older pictures after a partial update
#else
    const QRectF t = target();
    const qreal kx = t.width() / m_view.width(), ky = t.height() / m_view.height();
    // a pixel more on each side: the scaled picture mixes neighbours
    update(QRectF(t.x() + v.x() * kx, t.y() + v.y() * ky, v.width() * kx, v.height() * ky).toAlignedRect().adjusted(-1, -1, 1, 1));
#endif
}

void PanelWindow::viewChanged()
{
    const QSize v = Panel::self().viewSize();
    const bool turned = (v.width() > v.height()) != (m_view.width() > m_view.height());
    m_view = v;
    if (turned && !kMobile && !(windowStates() & (Qt::WindowFullScreen | Qt::WindowMaximized))) resize(size().transposed());
    update();
}

void PanelWindow::paintEvent(QPaintEvent *e)
{
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    const QRectF t = target();
    const QImage &img = Panel::self().image();
    p.setRenderHint(QPainter::SmoothPixmapTransform, (t.size() * devicePixelRatio()).toSize() != img.size());
    for (const QRect &r : e->region()) {
        p.setClipRect(r);
        if (!t.contains(QRectF(r))) p.fillRect(r, Qt::black);
        p.drawImage(t, img, QRectF(img.rect()));
    }
}

bool PanelWindow::event(QEvent *e)
{
    if (e->type() == QEvent::Close) QGuiApplication::quit();   // any window of a mirrored pair
    return QRasterWindow::event(e);
}

// ------------------------------------------------------------------ input --

void PanelWindow::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) Panel::self().pointer(toView(e->position()), true);
}

void PanelWindow::mouseMoveEvent(QMouseEvent *e)
{
    Panel::self().pointer(toView(e->position()), e->buttons() & Qt::LeftButton);
}

void PanelWindow::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) Panel::self().pointer(toView(e->position()), false);
}

// Accepted, so Qt makes no mouse events from it.
void PanelWindow::touchEvent(QTouchEvent *e)
{
    e->accept();
    if (e->type() == QEvent::TouchCancel) {
        if (m_finger >= 0) Panel::self().release();
        m_finger = -1;
        return;
    }
    for (const QEventPoint &pt : e->points()) {
        if (m_finger < 0 && pt.state() == QEventPoint::Pressed) m_finger = pt.id();
        if (pt.id() != m_finger) continue;
        const bool down = pt.state() != QEventPoint::Released;
        Panel::self().pointer(toView(pt.position()), down);
        if (!down) m_finger = -1;
        break;
    }
}

static uint32_t hidKey(int key)
{
    switch (key) {
    case Qt::Key_Return: case Qt::Key_Enter: return HK_ENTER;
    case Qt::Key_Escape: return HK_ESC;
    case Qt::Key_Backspace: return HK_BACKSPACE;
    case Qt::Key_Tab: return HK_NEXT;
    case Qt::Key_Backtab: return HK_PREV;     // Shift+Tab
    case Qt::Key_Up: return HK_UP;
    case Qt::Key_Down: return HK_DOWN;
    case Qt::Key_Left: return HK_LEFT;
    case Qt::Key_Right: return HK_RIGHT;
    case Qt::Key_Home: return HK_HOME;
    case Qt::Key_End: return HK_END;
    case Qt::Key_PageUp: return HK_PGUP;
    case Qt::Key_PageDown: return HK_PGDN;
    case Qt::Key_Delete: return HK_DEL;
    case Qt::Key_F2: return HK_F2;
    default: return 0;
    }
}

void PanelWindow::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Back) {           // Android
        if (settings_ui_is_open()) player_key(HK_ESC);
        else platformToBackground();
        return;
    }
    if (!kMobile && !e->isAutoRepeat() && (e->key() == Qt::Key_F11 || e->matches(QKeySequence::FullScreen))) {
        toggleFullScreen();
        return;
    }
#ifdef Q_OS_MACOS
    if (e->matches(QKeySequence::Quit)) { QGuiApplication::quit(); return; }
#endif
    if (const uint32_t k = hidKey(e->key())) {
        if (!e->isAutoRepeat()) player_key(k);
        return;
    }
    if (e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) return;
    const QString text = e->text();
    for (const QChar c : text) {              // US ASCII, as the board's keyboard
        if (c.unicode() >= 0x20 && c.unicode() < 0x7F) player_key(c.unicode());
    }
}
