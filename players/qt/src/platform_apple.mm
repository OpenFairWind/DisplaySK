// macOS, iOS and iPadOS.
#include "platform.h"

#include <QWindow>

#include <TargetConditionals.h>
#import <Foundation/Foundation.h>
#if TARGET_OS_IPHONE
#import <UIKit/UIKit.h>
#endif

void platformKeepAwake()
{
#if TARGET_OS_IPHONE
    UIApplication.sharedApplication.idleTimerDisabled = YES;
#else
    // the display stays on, and App Nap does not slow a covered window down
    static id activity;
    if (!activity)
        activity = [[NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiated | NSActivityIdleDisplaySleepDisabled
                                                                 reason:@"Showing live Signal K data"] retain];
#endif
}

QString platformBoard()
{
#if TARGET_OS_IPHONE
    return UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPad ? QStringLiteral("ipados") : QStringLiteral("ios");
#else
    return {};
#endif
}

QMargins platformObscured(const QWindow *w)
{
#if TARGET_OS_IPHONE
    UIView *view = w->handle() ? reinterpret_cast<UIView *>(w->winId()) : nil;
    const UIEdgeInsets i = view.window.safeAreaInsets;
    // iPadOS draws its window controls there even with the status bar hidden, when the inset is 0
    const CGFloat top = UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPad ? MAX(i.top, 24) : i.top;
    return QMargins(int(i.left), int(top), int(i.right), 0);
#else
    Q_UNUSED(w);
    return {};
#endif
}

void platformToBackground() {}
bool platformAllowsArguments() { return true; }   // only Xcode and simctl can give any
