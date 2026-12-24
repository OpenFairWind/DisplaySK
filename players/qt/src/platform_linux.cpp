#include "platform.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>

// GNOME, KDE and others: no screen saver or display sleep while this connection to the bus lives.
// Desktops without the service (labwc, sway) have their own settings.
void platformKeepAwake()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.ScreenSaver"), QStringLiteral("/org/freedesktop/ScreenSaver"),
                                                    QStringLiteral("org.freedesktop.ScreenSaver"), QStringLiteral("Inhibit"));
    m << QStringLiteral("DisplaySK Player") << QStringLiteral("Showing live Signal K data");
    QDBusConnection::sessionBus().asyncCall(m);
}

QString platformBoard() { return {}; }
QMargins platformObscured(const QWindow *) { return {}; }
void platformToBackground() {}
bool platformAllowsArguments() { return true; }
