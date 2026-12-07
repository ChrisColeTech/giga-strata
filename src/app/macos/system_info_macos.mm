#include "macos/system_info_macos.h"

#include <QWindow>

#import <AppKit/AppKit.h>

namespace SystemInfoMac {

double reduceMotionScale() {
    return NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion ? 0.0 : 1.0;
}

void applyDarkTitleBar(QWindow *window) {
    if (window == nullptr) {
        return;
    }
    // On cocoa, QWindow::winId() is the NSView; its window owns the title bar.
    NSView *view = (__bridge NSView *)(reinterpret_cast<void *>(window->winId()));
    if (view == nil) {
        return;
    }
    NSWindow *nativeWindow = view.window;
    if (nativeWindow != nil) {
        nativeWindow.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    }
}

} // namespace SystemInfoMac
