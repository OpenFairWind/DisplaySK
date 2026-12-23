// DisplaySK player, the Qt application (macOS, Linux, Windows, Android, iOS, iPadOS).
//
// The firmware's UI and Signal K client run as on the board (players/common/src/player_app.c);
// LVGL lives on Qt's GUI thread, driven by a timer. Nothing here decides what is on the screen.
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QRandomGenerator>
#include <QScreen>
#include <QStandardPaths>
#include <QTimer>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

#include "panel.h"
#include "panel_window.h"
#include "platform.h"

extern "C" {
#include "esp_log.h"
#include "player.h"
#include "player_config.h"
}

static const char *TAG = "qt";

#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
// A phone has no command line, and its host name is "localhost": the data folder is the app's own,
// and the display id is made up once ("ipad_3f9a") and kept. Settings -> Display id changes it.
static QByteArray mobileId(const QString &dir, const QString &prefix)
{
    QFile f(dir + QStringLiteral("/display-id"));
    if (f.open(QIODevice::ReadOnly)) {
        const QByteArray id = f.readAll().trimmed();
        if (!id.isEmpty()) return id;
        f.close();
    }
    const QByteArray id = prefix.toLatin1() + '_'
        + QByteArray::number(QRandomGenerator::system()->bounded(0x10000), 16).rightJustified(4, '0');
    QDir().mkpath(dir);
    if (f.open(QIODevice::WriteOnly)) f.write(id);
    return id;
}

static QList<QByteArray> mobileArguments()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString board = platformBoard();
    const QString prefix = board == QLatin1String("ipados") ? QStringLiteral("ipad")
                         : board == QLatin1String("ios") ? QStringLiteral("iphone") : QStringLiteral("android");
    QList<QByteArray> args { "--data-dir", dir.toUtf8(), "--board", board.toUtf8(), "--id", mobileId(dir, prefix) };
    const QString conf = dir + QStringLiteral("/player.conf");
    if (QFile::exists(conf)) args << "--config" << conf.toUtf8();
    return args;
}
#endif

// "0", "1" ... (the order Qt lists them), or a screen's name
static QScreen *screenFor(const char *want, int fallback)
{
    const QList<QScreen *> all = QGuiApplication::screens();
    if (want[0]) {
        for (QScreen *s : all) if (s->name() == QString::fromUtf8(want)) return s;
        fallback = atoi(want);
    }
    return fallback >= 0 && fallback < all.size() ? all[fallback] : nullptr;
}

int main(int argc, char **argv)
{
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    // first, so that arguments given by a test (simctl, adb) win over these
    QGuiApplication app(argc, argv);
    QList<QByteArray> args = mobileArguments();
    args.prepend("displaysk-player");
    const bool scripted = platformAllowsArguments();
    for (int i = 1; scripted && i < argc; i++) args.append(argv[i]);
    std::vector<char *> av;
    for (QByteArray &a : args) av.push_back(a.data());
    const int rc = player_init(int(av.size()), av.data());
    if (rc >= 0) return rc;
#else
    // before QGuiApplication: --help, the supervisor and the console back-ends need no desktop
    const int rc = player_init(argc, argv);
    if (rc >= 0) return rc;
    if (g_cfg.backend != PB_QT) return player_run();
    int qt_argc = 1;                 // the options are the player's own, not Qt's
    QGuiApplication app(qt_argc, argv);
#endif
    QGuiApplication::setApplicationName(QStringLiteral("DisplaySK"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("DisplaySK Player"));
    QGuiApplication::setDesktopFileName(QStringLiteral("displaysk-player"));

    lv_display_t *disp = Panel::self().create(g_cfg.width > 0 ? g_cfg.width : 1280, g_cfg.height > 0 ? g_cfg.height : 720);
    QScreen *first = screenFor(g_cfg.output, 0);
    if (!first) {
        ESP_LOGW(TAG, "screen %s not found (%d connected): using the main one", g_cfg.output, int(QGuiApplication::screens().size()));
        first = QGuiApplication::primaryScreen();
    }
    PanelWindow window(first);
    Panel::self().addWindow(&window);
    std::unique_ptr<PanelWindow> mirror;
    if (g_cfg.dual == PD_MIRROR) {
        QScreen *second = screenFor(g_cfg.output2, int(QGuiApplication::screens().indexOf(first)) + 1);
        if (second && second != first) {
            mirror = std::make_unique<PanelWindow>(second);
            Panel::self().addWindow(mirror.get());
        } else {
            ESP_LOGW(TAG, "mirror: no second screen, one window only");
        }
    }
    player_start(disp);
    window.open();
    if (mirror) mirror->open();
    platformKeepAwake();

    QTimer timer;                    // the LVGL task
    timer.setSingleShot(true);
    timer.setTimerType(Qt::PreciseTimer);
    QObject::connect(&timer, &QTimer::timeout, &app, [&] {
        uint32_t next;
        if (player_step(disp, &next)) timer.start(int(next));
        else QGuiApplication::quit();
    });
    timer.start(0);

#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    bool away = false;
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &app, [&](Qt::ApplicationState s) {
        if (s == Qt::ApplicationSuspended) {
            ESP_LOGI(TAG, "suspended");
            away = true;
            timer.stop();            // nothing to draw on; iOS stops the whole app a little later
        } else if (away && s == Qt::ApplicationActive) {
            ESP_LOGI(TAG, "active again");
            away = false;
            net_player_resumed();    // the server has dropped the connection meanwhile
            platformKeepAwake();
            timer.start(0);
            Panel::self().redraw();
        }
    });
#endif
    const int code = app.exec();
    ESP_LOGI(TAG, "stopping");
    // The Signal K threads have no end, as the board's tasks: leave without running their
    // statics' destructors under them.
    fflush(stdout);                  // not fflush(nullptr): it would wait for a test's reader of stdin
    fflush(stderr);
    std::_Exit(code);
}
