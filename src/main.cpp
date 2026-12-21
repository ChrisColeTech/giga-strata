#include "about_info.h"
#include "common/paths.h"
#include "gguf/shard_cache.h"
#include "launch/local_server_environment.h"
#include "launch_controller.h"
#include "log_model.h"
#include "mlx_runtime.h"
#include "model_config_store.h"
#include "model_library.h"
#include "monitor_controller.h"
#include "planner_runner.h"
#include "server_build.h"
#include "settings_store.h"
#include "shell_actions.h"
#include "single_instance.h"
#include "system_info.h"
#include "tray_host.h"

#include <QApplication>
#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QMutex>
#include <QStandardPaths>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScreen>
#include <QStyle>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(GigaStrata_AppPlugin)
Q_IMPORT_QML_PLUGIN(GigaStrataPlugin)

namespace {

// %APPDATA%\giga-strata\models on Windows (05 section 2); the data root's models folder
// elsewhere (mac plan section 6), which is where paths.modelsDirectory() points.
QString modelConfigDirectory(const Paths &paths) {
    const QString appData = qEnvironmentVariable("APPDATA");
    if (!appData.isEmpty()) {
        return QDir::toNativeSeparators(QDir(appData).filePath(QStringLiteral("giga-strata/models")));
    }
    return paths.modelsDirectory();
}

QVector<int> detectedGpuIndices(const MonitorController &monitor) {
    QVector<int> indices;
    if (const auto snapshot = monitor.snapshot()) {
        for (const Gpu &gpu : snapshot->gpus) {
            indices.append(gpu.index);
        }
    }
    return indices;
}

// The program HardwareProbe runs: nvidia-smi on Windows, on mac the resolved llama-server (its
// --list-devices reports the Metal working set). Set on the GUI thread when Settings change, read
// by Run's hardware reading on a worker, hence the lock.
class ProbeProgram {
public:
    QString get() const {
        const QMutexLocker lock(&m_mutex);
        return m_program;
    }
    // True when it changed.
    bool set(const QString &program) {
        const QMutexLocker lock(&m_mutex);
        if (program == m_program) {
            return false;
        }
        m_program = program;
        return true;
    }

private:
    mutable QMutex m_mutex;
    QString m_program;
};

} // namespace

// Composition root (R9): every controller is built here with its real dependencies and handed
// to QML through provide() before the first QML file loads.
int main(int argc, char *argv[]) {
    QApplication application(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Giga Strata"));
    QApplication::setOrganizationName(QStringLiteral("giga-strata"));
    QApplication::setApplicationVersion(QStringLiteral(GIGA_STRATA_VERSION));  // CMake project VERSION
#ifdef Q_OS_MACOS
    // macOS idiom: the app keeps running when its window is closed (it stays in the menu bar);
    // only Quit exits. The close button hides the window (TrayHost intercepts it).
    QApplication::setQuitOnLastWindowClosed(false);
#endif

    // FR-6.3: checked before anything else loads, so a second launch exits within milliseconds.
    // An AppImage mounts at a new /tmp/.mount_* folder on every launch, so its own file is the
    // installation identity there (linux plan section 8).
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    SingleInstance singleInstance(
        SingleInstance::keyForInstallation(appImage.isEmpty() ? QCoreApplication::applicationDirPath() : appImage));
    if (!singleInstance.claim()) {
        return 0;
    }

    // A shipped .app has no writable project root, so its settings, models and logs live under
    // QStandardPaths; a checkout keeps the project-root layout (mac plan section 6).
    const QString applicationDirectory = QCoreApplication::applicationDirPath();
    bool isBundled = false;
#if defined(Q_OS_MACOS)
    isBundled = applicationDirectory.endsWith(QStringLiteral("/Contents/MacOS"));
#elif defined(Q_OS_LINUX)
    // An AppImage (read-only mount) or an install outside a checkout (linux plan section 6).
    const QString checkout = Paths::findProjectRoot(applicationDirectory);
    isBundled = qEnvironmentVariableIsSet("APPIMAGE")
                || !QFileInfo::exists(QDir(checkout).filePath(QStringLiteral("src/main.cpp")));
#endif
    // ~/Library/Application Support/giga-strata on macOS, $XDG_DATA_HOME/giga-strata on Linux.
    const QString dataRoot =
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/giga-strata");
#if defined(Q_OS_MACOS)
    // Qt has no log-location enum; macOS convention is ~/Library/Logs.
    const QString logRoot = QDir::homePath() + QStringLiteral("/Library/Logs/giga-strata");
#elif defined(Q_OS_LINUX)
    // XDG keeps logs as state: $XDG_STATE_HOME, default ~/.local/state (Qt has no enum for it).
    const QString stateHome = qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + QStringLiteral("/.local/state"));
    const QString logRoot = stateHome + QStringLiteral("/giga-strata/logs");
#else
    const QString logRoot = dataRoot + QStringLiteral("/logs");
#endif
    const Paths paths = isBundled ? Paths::forDataRoot(dataRoot, logRoot)
                                  : Paths(Paths::findProjectRoot(applicationDirectory));
    // The bundled .app's data root and log folder may not exist on first run, and neither
    // SettingsFile::write nor the run-log writer creates them; make them now so the first save
    // (e.g. the chosen model folder) succeeds.
    QDir().mkpath(QFileInfo(paths.settingsFile()).absolutePath());
    QDir().mkpath(paths.runLogDirectory());
    ShardCache shards;
    const LocalServerEnvironment serverEnvironment;
#ifdef Q_OS_WIN
    const QString bundledServer = QStringLiteral("server/llama-server.exe");
#else
    const QString bundledServer = QStringLiteral("server/llama-server");
#endif
    ServerBuild serverBuild(serverEnvironment,
                            QDir::toNativeSeparators(QDir(applicationDirectory).filePath(bundledServer)));
#ifdef Q_OS_MACOS
    // MLX models (docs/08): Contents/Resources holds the runtime and its launcher script.
    const QDir resources(QDir(applicationDirectory).filePath(QStringLiteral("../Resources")));
    MlxRuntime mlxRuntime(QDir::cleanPath(resources.filePath(QStringLiteral("mlx-runtime/bin/python3"))),
                          QDir::cleanPath(resources.filePath(QStringLiteral("giga_mlx_serve.py"))));
    MlxRuntime *mlx = &mlxRuntime;
#else
    MlxRuntime *mlx = nullptr;  // MLX runs on Apple silicon only
#endif
    const PlanningContext planning{&serverBuild, &shards, paths.modelsDirectory(), paths.usageDirectory(),
                                   paths.hotDirectory(), mlx};

    SystemInfo systemInfo(nullptr);
    SystemInfo::provide(&systemInfo);
    AboutInfo about(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("server/BUILD_INFO.txt")));
    AboutInfo::provide(&about);
    SettingsStore settings(paths.settingsFile());
    SettingsStore::provide(&settings);
    // On mac the probe reads the Metal working set from the resolved server's --list-devices
    // (falling back to 0.75 x hw.memsize); Windows keeps nvidia-smi (mac plan section 5.3).
    ProbeProgram probeProgram;
#ifdef Q_OS_MACOS
    probeProgram.set(serverBuild.binaryFor(settings.serverOverride()));
#else
    probeProgram.set(QStringLiteral("nvidia-smi"));
#endif
    MonitorController monitor{HardwareProbe(probeProgram.get())};
    MonitorController::provide(&monitor);
#ifdef Q_OS_MACOS
    // Follow "Use a different llama-server": a new binary may report a different working set.
    QObject::connect(&settings, &SettingsStore::valuesChanged, &monitor, [&] {
        if (probeProgram.set(serverBuild.binaryFor(settings.serverOverride()))) {
            monitor.setProbe(HardwareProbe(probeProgram.get()));
        }
    });
#endif
    ModelConfigStore configs(modelConfigDirectory(paths), [&monitor] { return detectedGpuIndices(monitor); });
    configs.migrate(settings.document());
    ModelConfigStore::provide(&configs);
    LogModel log(nullptr);
    LogModel::provide(&log);
    // A failed settings write must not be silent (it drops the user's model folders): surface it
    // in the log drawer.
    QObject::connect(&settings, &SettingsStore::errorOccurred, &log, &LogModel::appendMessage);
    PlannerRunner planner(configs, settings, planning, [&monitor] { return monitor.snapshot(); });
    PlannerRunner::provide(&planner);
    QObject::connect(&monitor, &MonitorController::readingChanged, &planner, &PlannerRunner::onHardwareChanged);
    ModelLibrary library(settings, configs, paths.usageDirectory(), ShellActions::system(), mlx);
    ModelLibrary::provide(&library);
    // Run takes its own reading: VRAM a just-stopped server held must count as free.
    LaunchController launcher(configs, settings, planning,
                              [&probeProgram] { return HardwareProbe(probeProgram.get()).snapshot(); }, log,
                              paths.runLogDirectory());
    LaunchController::provide(&launcher);

    const QIcon appIcon = TrayHost::appIcon();
    QApplication::setWindowIcon(appIcon);
    TrayHost tray(appIcon);
    TrayHost::provide(&tray);
    launcher.attachTray(tray);
    const auto applyTrayPreferences = [&settings, &tray] {
        tray.setHidePreferences(settings.keepServingInTray(), settings.minimizeToTray());
    };
    applyTrayPreferences();
    QObject::connect(&settings, &SettingsStore::valuesChanged, &tray, applyTrayPreferences);
    QObject::connect(&application, &QCoreApplication::aboutToQuit, &settings, &SettingsStore::flush);
    QObject::connect(&application, &QCoreApplication::aboutToQuit, &monitor, &MonitorController::stop);
    QObject::connect(&application, &QCoreApplication::aboutToQuit, &launcher, &LaunchController::stop);
    QObject::connect(&tray, &TrayHost::quitRequested, &application, &QCoreApplication::quit);

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &application, [] { QCoreApplication::exit(1); },
        Qt::QueuedConnection);
    engine.loadFromModule("GigaStrata", "Main");
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }

    // Theme owns every color literal (R16); the tray borrows its semantic colors for the N4 dots.
    const QObject *theme = engine.singletonInstance<QObject *>("GigaStrata", "Theme");
    tray.setDotColors(theme->property("success").value<QColor>(), theme->property("danger").value<QColor>());

    // The window is created hidden so the dark title bar is in place before the first frame.
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    SystemInfo::applyDarkTitleBar(window);
    tray.attachWindow(window);
    QObject::connect(&singleInstance, &SingleInstance::activationRequested, &tray, &TrayHost::showWindow);
    // R28: nobody sees the gauges while minimized or in the tray, so nvidia-smi is not polled.
    QObject::connect(window, &QWindow::visibilityChanged, &monitor, [&monitor](QWindow::Visibility visibility) {
        monitor.setPaused(visibility == QWindow::Hidden || visibility == QWindow::Minimized);
    });
    // Opens maximized. The restored size is 80% of the screen's work area, centred: a fixed
    // 1280x800 is 3840x2400 physical pixels at 300% scaling, taller than the screen, and Windows
    // then places it off centre.
    if (QScreen *screen = window->screen()) {
        constexpr double RESTORED_SHARE = 0.8;
        const QRect available = screen->availableGeometry();
        const QSize restored(qMax(window->minimumWidth(), int(available.width() * RESTORED_SHARE)),
                             qMax(window->minimumHeight(), int(available.height() * RESTORED_SHARE)));
        window->setGeometry(QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter, restored, available));
    }
    window->showMaximized();
    // Start through the same planner, server checks and lifecycle as Serve.
    const QStringList args = application.arguments();
    if (args.size() == 3 && args.at(1) == QLatin1String("--serve")) {
        const QFileInfo model(args.at(2));
        if (!model.isFile() || model.suffix().compare(QLatin1String("gguf"), Qt::CaseInsensitive) != 0) {
            qCritical("Expected --serve <existing GGUF file>");
            return 1;
        }
        // A model without saved parameters defaults to the detected GPUs, so wait for the
        // first hardware reading.
        const QString path = QDir::toNativeSeparators(model.absoluteFilePath());
        if (monitor.snapshot()) {
            launcher.serve(path);
        } else {
            QObject::connect(&monitor, &MonitorController::readingChanged, &launcher,
                             [&launcher, path] { launcher.serve(path); }, Qt::SingleShotConnection);
        }
    }
    return QApplication::exec();
}
