#include "launch_controller.h"

#include "log_model.h"
#include "tray_host.h"

#include "common/model_names.h"
#include "launch/run_planner.h"
#include "mlx/mlx_exit.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QJSEngine>

#include <utility>

namespace {

constexpr int UPTIME_TICK_MS = 1000;

} // namespace

LaunchController::LaunchController(ModelConfigStore &configs, SettingsStore &settings, PlanningContext context,
                                   HardwareSource hardware, LogModel &log, QString runLogDirectory, QObject *parent)
    : QObject(parent), m_log(log), m_runLog(log, std::move(runLogDirectory)),
      m_starter(configs, settings, std::move(context), std::move(hardware), m_runLog) {
    m_uptimeTimer.setInterval(UPTIME_TICK_MS);
    connect(&m_uptimeTimer, &QTimer::timeout, this, [this] {
        m_uptimeSeconds = int(m_uptimeClock.elapsed() / 1000);
        emit uptimeChanged();
    });
    connect(&m_starter, &RunStarter::prepared, this, &LaunchController::onPrepared);
    connect(&m_starter, &RunStarter::failed, this, &LaunchController::failRun);
    connect(&m_process, &ServerProcess::outputRead, this,
            [this](const QByteArray &bytes) { m_runLog.raw(bytes); });
    connect(&m_process, &ServerProcess::eventRead, this, &LaunchController::onEvent);
    connect(&m_process, &ServerProcess::exited, this, &LaunchController::onExited);
    connect(&m_process, &ServerProcess::failedToStart, this, &LaunchController::fail);
    connect(&m_health, &MlxHealthPoller::progressed, this, [this](int percent) {
        m_loadProgress = percent;
        setState(State::Loading);
        emit stateChanged();
    });
    connect(&m_health, &MlxHealthPoller::ready, this, &LaunchController::onServing);
    connect(&m_health, &MlxHealthPoller::failed, this, [this](const QString &reason) {
        m_pendingFailure = reason;  // the engine outlives a failed preload; stop it, say why on exit
        m_process.stop();
    });
}

LaunchController::~LaunchController() {
    m_runLog.close(tr("[LAUNCHER] The app closed during the run; the server was stopped."));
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
        m_health.stop();
        setState(State::Stopping);
        m_process.stop();
        return;
    }
    if (m_state == State::Starting) {
        m_starter.cancel();  // the plan in flight is dropped when it arrives
        m_runLog.close(tr("[LAUNCHER] Stopped before the server started."));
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
    m_runLog.open(m_modelPath);
    resetReadouts();
    m_isStopRequested = false;
    m_pendingFailure.clear();
    setState(State::Starting);
    m_starter.start(modelPath);
}

void LaunchController::onPrepared(const PreparedRun &run) {
    if (m_state != State::Starting) {
        return;
    }
    for (const QString &line : run.launch.logLines) {
        m_runLog.message(line);
    }
    m_url = run.url;
    m_process.start(run.launch, run.engine);
    if (run.engine == ServerProcess::Engine::Mlx) {
        m_health.start(QUrl(run.healthUrl));
    }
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
        onServing();
        return;
    case LogEvent::Type::RequestTiming:
        (event.isPrompt ? m_promptTokensPerSecond : m_generationTokensPerSecond) = event.tokensPerSecond;
        emit speedChanged();
        return;
    default:
        return;  // failures are read from the summary when the process exits
    }
}

void LaunchController::onServing() {
    m_uptimeClock.start();
    m_uptimeTimer.start();
    setState(State::Serving);
}

void LaunchController::onExited(quint32 exitCode) {
    m_uptimeTimer.stop();
    m_health.stop();
    for (const QString &line : ServerExit::launcherLines(exitCode)) {
        m_runLog.message(line);
    }
    const ServerOutcome outcome = outcomeOf(exitCode);
    if (outcome.isFailure) {
        fail(outcome.message);
    } else {
        m_runLog.close(m_isStopRequested ? tr("[LAUNCHER] Stopped.") : tr("[LAUNCHER] The server ended."));
        setState(State::Stopped);
    }
    if (!m_pendingModel.isEmpty()) {
        const QString next = std::exchange(m_pendingModel, QString());
        startServe(next);
    }
}

ServerOutcome LaunchController::outcomeOf(quint32 exitCode) const {
    const bool isCrash = m_process.exitStatus() == QProcess::CrashExit;
    if (m_process.engine() == ServerProcess::Engine::Llama) {
        return ServerExit::interpret(exitCode, m_isStopRequested, m_process.summary(), isCrash);
    }
    if (!m_pendingFailure.isEmpty()) {
        return {true, m_pendingFailure};
    }
    return MlxExit::interpret(exitCode, m_isStopRequested, m_process.summary(), isCrash);
}

void LaunchController::failRun(const QString &error, bool isLogged) {
    if (isLogged) {
        m_runLog.message(RunPlanner::criticalLine(error));
    }
    fail(error);
}

void LaunchController::fail(const QString &reason) {
    m_uptimeTimer.stop();
    m_runLog.close(tr("[LAUNCHER] Failed: %1").arg(reason));
    m_failureReason = reason;
    setState(State::Failed);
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
