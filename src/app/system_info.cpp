#include "system_info.h"

#include <QFontDatabase>
#include <QJSEngine>
#include <QWindow>

#ifdef Q_OS_WIN
#include <windows.h>

#include <dwmapi.h>
#else
#include "macos/system_info_macos.h"
#endif

namespace {

#ifdef Q_OS_WIN
// Qt exposes no reduced-motion API; Windows reports it as "animate controls" being off.
double readMotionScale() {
    BOOL isAnimationEnabled = TRUE;
    if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &isAnimationEnabled, 0)) {
        return 1.0;
    }
    return isAnimationEnabled ? 1.0 : 0.0;
}

// Cascadia Mono ships with Windows Terminal, not with Windows; Consolas always exists.
QString pickMonoFamily() {
    const QString preferred = QStringLiteral("Cascadia Mono");
    return QFontDatabase::hasFamily(preferred) ? preferred : QStringLiteral("Consolas");
}

QString pickUiFamily() {
    return QStringLiteral("Segoe UI");
}
#else
// AppKit reports reduced motion (mac plan section 4/5).
double readMotionScale() {
    return SystemInfoMac::reduceMotionScale();
}

// SF Mono ships with macOS; Menlo always has a family.
QString pickMonoFamily() {
    const QString preferred = QStringLiteral("SF Mono");
    return QFontDatabase::hasFamily(preferred) ? preferred : QStringLiteral("Menlo");
}

// The system UI font ("Segoe UI" has no macOS equivalent).
QString pickUiFamily() {
    return QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
}
#endif

} // namespace

SystemInfo::SystemInfo(QObject *parent)
    : QObject(parent), m_motionScale(readMotionScale()), m_monoFamily(pickMonoFamily()), m_uiFamily(pickUiFamily()) {}

QString SystemInfo::gpuLabel(int index) const {
#ifdef Q_OS_WIN
    return QStringLiteral("GPU%1").arg(index);
#else
    Q_UNUSED(index);
    return QStringLiteral("Unified memory");
#endif
}

QString SystemInfo::deviceName(int index) const {
#ifdef Q_OS_WIN
    return QStringLiteral("CUDA%1").arg(index);
#else
    return QStringLiteral("MTL%1").arg(index);
#endif
}

void SystemInfo::provide(SystemInfo *instance) {
    Q_ASSERT(!s_instance);
    s_instance = instance;
}

SystemInfo *SystemInfo::create(QQmlEngine *, QJSEngine *) {
    Q_ASSERT_X(s_instance, "SystemInfo::create", "main.cpp must call SystemInfo::provide() before loading QML");
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

void SystemInfo::applyDarkTitleBar(QWindow *window) {
#ifdef Q_OS_WIN
    constexpr DWORD USE_IMMERSIVE_DARK_MODE = 20; // DWMWA_USE_IMMERSIVE_DARK_MODE, Windows 10 2004+
    const BOOL isDark = TRUE;
    const auto handle = reinterpret_cast<HWND>(window->winId());
    DwmSetWindowAttribute(handle, USE_IMMERSIVE_DARK_MODE, &isDark, sizeof(isDark));
#else
    SystemInfoMac::applyDarkTitleBar(window);
#endif
}
