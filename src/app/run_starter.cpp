#include "run_starter.h"

#include "launch_log.h"
#include "launch_preparer.h"
#include "mlx_preparer.h"
#include "mlx_runtime.h"
#include "model_config_store.h"
#include "planner_runner.h"
#include "server_build.h"
#include "settings_store.h"

#include "mlx/mlx_exit.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QtConcurrent/QtConcurrentRun>

#include <utility>

RunStarter::RunStarter(ModelConfigStore &configs, SettingsStore &settings, PlanningContext context,
                       HardwareSource hardware, LaunchLog &log, QObject *parent) :
    QObject(parent), m_configs(configs), m_settings(settings), m_context(std::move(context)),
    m_hardware(std::move(hardware)), m_log(log) {
    connect(&m_planWatcher, &QFutureWatcher<PlanJobResult>::finished, this, &RunStarter::onPlanned);
}

RunStarter::~RunStarter() {
    m_planWatcher.waitForFinished();
}

void RunStarter::start(const QString &modelPath) {
#ifdef Q_OS_MACOS
    if (QFileInfo(modelPath).isDir()) {
        startMlx(modelPath);
        return;
    }
#endif
    startGguf(modelPath);
}

void RunStarter::startGguf(const QString &modelPath) {
    m_binary = m_context.build->binaryFor(m_settings.serverOverride());
    if (!m_context.build->exists(m_binary)) {
        emit failed(QCoreApplication::translate("LaunchController",
                                                "llama-server was not found at %1. Build it "
                                                "(scripts/build.sh) or choose a llama-server in "
                                                "Settings.")
                        .arg(QDir::toNativeSeparators(m_binary)),
                    false);
        return;
    }
    const PlanJobInput input = PlanJob::input(
        m_context, PlannerRunner::runValues(m_configs.load(modelPath), modelPath, m_settings), m_binary, true);
    m_plannedGeneration = ++m_generation;
    const HardwareSource hardware = m_hardware;
    m_planWatcher.setFuture(QtConcurrent::run([input, hardware] {
        PlanJobInput withHardware = input;
        withHardware.hardware = hardware();
        return PlanJob::run(withHardware);
    }));
}

void RunStarter::startMlx(const QString &modelPath) {
    const QString override = m_settings.mlxPython().trimmed();
    const QString python = m_context.mlx ? m_context.mlx->pythonFor(override) : override;
    if (!m_context.mlx || !m_context.mlx->exists(python)) {
        emit failed(MlxExit::missingRuntime(python, !override.isEmpty()), false);
        return;
    }
    const QVariantMap values = PlannerRunner::runValues(m_configs.load(modelPath), modelPath, m_settings);
    const auto launch = MlxPreparer::prepare(*m_context.mlx, python, values);
    if (!launch.ok()) {
        emit failed(launch.error(), true);
        return;
    }
    emit prepared({launch.value(), ServerProcess::Engine::Mlx,
                   LaunchPreparer::clientUrl(m_settings.serveOnLan(), m_settings.port()),
                   MlxPreparer::healthUrl(values)});
}

void RunStarter::onPlanned() {
    if (m_plannedGeneration != m_generation) {
        return;
    }
    const PlanJobResult result = m_planWatcher.result();
    for (const QString &line : result.run.logLines) {
        m_log.message(line);
    }
    if (!result.run.ok()) {
        // a settings error stops before planning logs anything, so its CRITICAL line is added here
        emit failed(result.error, !result.settings);
        return;
    }
    const auto launch = LaunchPreparer::prepare(result, m_binary, *m_context.build, m_context.usageDirectory,
                                                m_context.hotDirectory);
    if (!launch.ok()) {
        emit failed(launch.error(), true);
        return;
    }
    emit prepared({launch.value(), ServerProcess::Engine::Llama,
                   LaunchPreparer::clientUrl(m_settings.serveOnLan(), result.settings->port), QString()});
}
