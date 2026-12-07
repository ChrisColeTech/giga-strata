#include "launch_controller.h"

#include "launch_preparer.h"
#include "log_model.h"
#include "model_config_store.h"
#include "server_build.h"
#include "settings_store.h"
#include "tray_host.h"

#include "common/model_names.h"
#include "launch/server_exit.h"

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QGuiApplication>
#include <QJSEngine>
#include <QtConcurrent/QtConcurrentRun>

#include <utility>

namespace {

constexpr int UPTIME_TICK_MS = 1000;

} // namespace

LaunchController::LaunchController(ModelConfigStore &configs, SettingsStore &settings, PlanningContext context,
                                   HardwareSource hardware, LogModel &log, QString runLogDirectory, QObject *parent)
    : QObject(parent), m_configs(configs), m_settings(settings), m_context(std::move(context)),
      m_hardware(std::move(hardware)), m_log(log), m_runLogDirectory(std::move(runLogDirectory)) {
    m_uptimeTimer.setInterval(UPTIME_TICK_MS);
    connect(&m_uptimeTimer, &QTimer::timeout, this, [this] {
        m_uptimeSeconds = int(m_uptimeClock.elapsed() / 1000);
        emit uptimeChanged();
    });
    connect(&m_planWatcher, &QFutureWatcher<PlanJobResult>::finished, this, &LaunchController::onPlanned);
    connect(&m_process, &ServerProcess::outputRead, this, [this](const QByteArray &bytes) { m_runLog.appendRaw(bytes); });
    connect(&m_process, &ServerProcess::eventRead, this, &LaunchController::onEvent);
    connect(&m_process, &ServerProcess::exited, this, &LaunchController::onExited);
    connect(&m_process, &ServerProcess::failedToStart, this, &LaunchController::fail);
}

LaunchController::~LaunchController() {
    m_planWatcher.waitForFinished();
    closeRunLog(tr("[LAUNCHER] The app closed during the run; the server was stopped."));
}

void LaunchController::provide(LaunchController *instance) {
    Q_ASSERT(!s_instance);
    s_instance = instance;
}

LaunchController *LaunchController::create(QQmlEngine *, QJSEngine *) {
    Q_ASSERT_X(s_instance, "LaunchController::create", "main.cpp must call LaunchController::provide() before loading QML");
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

QString LaunchController::stateText() const {
    if (m_state == State::Loading && m_loadProgress >= 0) {
        return tr("Loading %1%").arg(m_loadProgress);
    }
    // in State order
    const QString names[] = {tr("Stopped"), tr("Starting"), tr("Loading"), tr("Serving"), tr("Stopping"), tr("Failed")};
    return names[int(m_state)];
}

void LaunchController::serve(const QString &modelPath) {
    if (modelPath.isEmpty()) {
        return;
    }
    if (m_process.isRunning()) {
        m_pendingModel = modelPath;  // started once the running server has exited
        stop();
        return;
    }
    startServe(modelPath);
}

void LaunchController::stop() {
    if (m_process.isRunning()) {
        m_isStopRequested = true;
        setState(State::Stopping);
        m_process.kill();
        return;
    }
    if (m_state == State::Starting) {
        ++m_serveGeneration;  // the plan in flight is dropped when it arrives
        closeRunLog(tr("[LAUNCHER] Stopped before the server started."));
        setState(State::Stopped);
    }
}

void LaunchController::reload() {
    serve(m_modelPath);
}

void LaunchController::copyUrl() const {
    if (!url().isEmpty()) {
        QGuiApplication::clipboard()->setText(url());
    }
}

void LaunchController::attachTray(TrayHost &tray) {
    m_tray = &tray;
    connect(&tray, &TrayHost::stopRequested, this, &LaunchController::stop);
    syncTray();
}

void LaunchController::startServe(const QString &modelPath) {
    m_log.clear();
    m_modelPath = modelPath;
    m_modelName = ModelNames::modelStem(modelPath);
    emit modelChanged();
    openRunLog();
    resetReadouts();
    m_isStopRequested = false;
    m_binary = m_context.build->binaryFor(m_settings.serverOverride());
    setState(State::Starting);
    if (!m_context.build->exists(m_binary)) {
        fail(tr("llama-server was not found at %1. Build it (scripts/build.sh) or choose a "
                        "llama-server in Settings.")
                 .arg(QDir::toNativeSeparators(m_binary)));
        return;
    }
    const PlanJobInput input = PlanJob::input(
        m_context, PlannerRunner::runValues(m_configs.load(modelPath), modelPath, m_settings), m_binary, true);
    m_plannedGeneration = ++m_serveGeneration;
    const HardwareSource hardware = m_hardware;
    m_planWatcher.setFuture(QtConcurrent::run([input, hardware] {
        PlanJobInput withHardware = input;
        withHardware.hardware = hardware();
        return PlanJob::run(withHardware);
    }));
}

void LaunchController::onPlanned() {
    if (m_plannedGeneration != m_serveGeneration || m_state != State::Starting) {
        return;
    }
    const PlanJobResult result = m_planWatcher.result();
    for (const QString &line : result.run.logLines) {
        logMessage(line);
    }
    if (!result.run.ok()) {
        // a settings error stops before planning logs anything, so its CRITICAL line is added here
        failRun(result.error, !result.settings);
        return;
    }
    const auto launch = LaunchPreparer::prepare(result, m_binary, *m_context.build, m_context.usageDirectory,
                                                m_context.hotDirectory);
    if (!launch.ok()) {
        failRun(launch.error(), true);
        return;
    }
    for (const QString &line : launch.value().logLines) {
        logMessage(line);
    }
    m_url = LaunchPreparer::clientUrl(m_settings.serveOnLan(), result.settings->port);
    m_process.start(launch.value());
}

void LaunchController::onEvent(const LogEvent &event) {
    switch (event.type) {
    case LogEvent::Type::Line:
        m_log.appendLine(event.text, event.kind);
        return;
    case LogEvent::Type::LoadingStarted:
        m_loadProgress = -1;
        setState(State::Loading);
        return;
    case LogEvent::Type::LoadProgress:
        m_loadProgress = event.progressPercent;
        setState(State::Loading);
        emit stateChanged();
        return;
    case LogEvent::Type::Listening:
        m_uptimeClock.start();
        m_uptimeTimer.start();
        setState(State::Serving);
        return;
    case LogEvent::Type::RequestTiming:
        (event.isPrompt ? m_promptTokensPerSecond : m_generationTokensPerSecond) = event.tokensPerSecond;
        emit speedChanged();
        return;
    default:
        return;  // failures are read from the summary when the process exits
    }
}

void LaunchController::onExited(quint32 exitCode) {
    m_uptimeTimer.stop();
    for (const QString &line : ServerExit::launcherLines(exitCode)) {
        logMessage(line);
    }
    const ServerOutcome outcome = ServerExit::interpret(exitCode, m_isStopRequested, m_process.summary(),
                                                        m_process.exitStatus() == QProcess::CrashExit);
    if (outcome.isFailure) {
        fail(outcome.message);
    } else {
        closeRunLog(m_isStopRequested ? tr("[LAUNCHER] Stopped.") : tr("[LAUNCHER] The server ended."));
        setState(State::Stopped);
    }
    if (!m_pendingModel.isEmpty()) {
        const QString next = std::exchange(m_pendingModel, QString());
        startServe(next);
    }
}

void LaunchController::failRun(const QString &error, bool isLogged) {
    if (isLogged) {
        logMessage(RunPlanner::criticalLine(error));
    }
    fail(error);
}

void LaunchController::fail(const QString &reason) {
    m_uptimeTimer.stop();
    closeRunLog(tr("[LAUNCHER] Failed: %1").arg(reason));
    m_failureReason = reason;
    setState(State::Failed);
}

void LaunchController::logMessage(const QString &message) {
    m_log.appendMessage(message);
    m_runLog.appendText(message);
}

void LaunchController::openRunLog() {
    m_runLog.close();
    if (m_runLogDirectory.isEmpty()) {
        return;
    }
    const QDateTime startedAt = QDateTime::currentDateTime();
    const Result<void> opened = m_runLog.open(m_runLogDirectory, startedAt);
    if (!opened.ok()) {
        m_log.appendMessage(tr("[LAUNCHER] WARNING: %1 This run is not saved to a file.\n").arg(opened.error()));
        return;
    }
    m_runLog.appendText(tr("[LAUNCHER] Run started %1 for %2")
                            .arg(startedAt.toString(Qt::ISODate), QDir::toNativeSeparators(m_modelPath)));
    logMessage(tr("[LAUNCHER] Log file: %1\n").arg(m_runLog.path()));
}

void LaunchController::closeRunLog(const QString &endLine) {
    if (!m_runLog.isOpen()) {
        return;
    }
    m_runLog.appendText(endLine);
    m_runLog.close();
}

void LaunchController::setState(State state) {
    if (state != State::Failed) {
        m_failureReason.clear();
    }
    if (m_state == state && state != State::Failed) {
        return;
    }
    m_state = state;
    emit stateChanged();
    syncTray();
}

void LaunchController::resetReadouts() {
    m_loadProgress = -1;
    m_url.clear();
    m_generationTokensPerSecond = 0.0;
    m_promptTokensPerSecond = 0.0;
    m_uptimeSeconds = 0;
    emit speedChanged();
    emit uptimeChanged();
}

void LaunchController::syncTray() {
    if (!m_tray) {
        return;
    }
    m_tray->setServing(m_state == State::Starting || m_state == State::Loading || m_state == State::Serving);
    m_tray->setFailed(m_state == State::Failed);
    const QString status = m_state == State::Serving ? stateText() + QStringLiteral(" - ") + m_url : stateText();
    m_tray->setStatusText(m_modelName.isEmpty() ? status : m_modelName + QStringLiteral("\n") + status);
}
