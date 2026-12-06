#pragma once

// The AppKit-backed pieces of SystemInfo (mac plan section 4/5): reduced-motion and the dark
// native title bar. Compiled only into the macOS build (src/app/CMakeLists.txt).
class QWindow;

namespace SystemInfoMac {

// NSWorkspace.accessibilityDisplayShouldReduceMotion mapped to the theme's 0/1 motion scale.
double reduceMotionScale();

// Forces the dark title bar over the graphite UI (N1); a no-op when the window has no NSView.
void applyDarkTitleBar(QWindow *window);

} // namespace SystemInfoMac
