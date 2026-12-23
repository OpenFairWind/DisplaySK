#include "platform.h"

#include <QCoreApplication>
#include <QJniObject>

static QJniObject activity() { return QJniObject(QNativeInterface::QAndroidApplication::context()); }

void platformKeepAwake()
{
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([] {
        constexpr jint FLAG_KEEP_SCREEN_ON = 0x80;
        QJniObject window = activity().callObjectMethod("getWindow", "()Landroid/view/Window;");
        if (window.isValid()) window.callMethod<void>("addFlags", "(I)V", FLAG_KEEP_SCREEN_ON);
    });
    static QJniObject lock;          // without it Android drops the mDNS answers sent to the group
    if (!lock.isValid()) {
        QJniObject wifi = activity().callObjectMethod("getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;",
                                                      QJniObject::fromString(QStringLiteral("wifi")).object<jstring>());
        if (wifi.isValid())
            lock = wifi.callObjectMethod("createMulticastLock", "(Ljava/lang/String;)Landroid/net/wifi/WifiManager$MulticastLock;",
                                         QJniObject::fromString(QStringLiteral("displaysk")).object<jstring>());
        if (lock.isValid()) lock.callMethod<void>("acquire", "()V");
    }
}

QString platformBoard() { return QStringLiteral("android"); }

QMargins platformObscured(const QWindow *) { return {}; }
void platformToBackground()
{
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([] {
        activity().callMethod<jboolean>("moveTaskToBack", "(Z)Z", jboolean(true));
    });
}

bool platformAllowsArguments()
{
    constexpr jint FLAG_DEBUGGABLE = 0x2;
    QJniObject info = activity().callObjectMethod("getApplicationInfo", "()Landroid/content/pm/ApplicationInfo;");
    return info.isValid() && (info.getField<jint>("flags") & FLAG_DEBUGGABLE);
}
