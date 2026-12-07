#pragma once

#include "plan_job.h"
#include "server_process.h"

#include "launch/launch_assembler.h"

#include <QFutureWatcher>
#include <QObject>
#include <QString>

#include <functional>

class LaunchLog;
class ModelConfigStore;
class SettingsStore;

// What the Starting phase hands to the server process.
struct PreparedRun {
    AssembledLaunch launch;
    ServerProcess::Engine engine = ServerProcess::Engine::Llama;
    QString url;        // what clients use (LaunchPreparer::clientUrl)
    QString healthUrl;  // MLX only: where readiness is polled (docs/08 section 4)
};

// The Starting phase of a Serve (05 section 4): a GGUF model's saved config is planned on a
// worker (RunPlanner, then LaunchPreparer's deferred file work); on macOS a model folder is MLX
// (docs/08 section 4) and goes straight to MlxPreparer, with no plan. Ends in prepared() or
// failed(); cancel() drops a plan still in flight. Launcher lines go to the run's LaunchLog.
class RunStarter : public QObject {
    Q_OBJECT

public:
    using HardwareSource = std::function<HardwareSnapshot()>;

    RunStarter(ModelConfigStore &configs, SettingsStore &settings, PlanningContext context,
               HardwareSource hardware, LaunchLog &log, QObject *parent = nullptr);
    ~RunStarter() override;

    void start(const QString &modelPath);
    void cancel() { ++m_generation; }

signals:
    void prepared(const PreparedRun &run);
    // isLogged: add run_process's CRITICAL line for `reason` to the log first.
    void failed(const QString &reason, bool isLogged);

private:
    void startGguf(const QString &modelPath);
    void startMlx(const QString &modelPath);
    void onPlanned();

    ModelConfigStore &m_configs;
    SettingsStore &m_settings;
    PlanningContext m_context;
    HardwareSource m_hardware;
    LaunchLog &m_log;
    QFutureWatcher<PlanJobResult> m_planWatcher;
    quint64 m_generation = 0;
    quint64 m_plannedGeneration = 0;
    QString m_binary;
};
