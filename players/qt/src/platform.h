#pragma once
// What Qt has no API for, one implementation per system (platform_*.cpp / .mm).
#include <QMargins>
#include <QString>

class QWindow;

// The display must stay on, as a mast display does. On Android also lets multicast (mDNS) in.
void platformKeepAwake();

// Board name for the announce when the build's own does not say it all ("ios" or "ipados"); "" = the build's.
QString platformBoard();

// iOS, iPadOS: the top and the sides the system draws over (camera, iPadOS window controls). The
// bottom is not counted: the home indicator only fades over the picture. Empty elsewhere: the
// panel's 16:9 leaves an Android camera hole outside by itself.
QMargins platformObscured(const QWindow *w);

// Android's Back outside Settings: put the player in the background, as any app. Nothing elsewhere.
void platformToBackground();

// Android, iOS: may command-line arguments be used? Only where a developer gave them: on Android
// any app could start this one with arguments of its own (another server), so debug builds only.
bool platformAllowsArguments();
