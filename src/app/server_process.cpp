#include "server_process.h"

#include "launch/command_line.h"
#include "launch/hidden_process.h"
#include "launch/log_parser.h"
#include "mlx/mlx_log_parser.h"

#include <QCoreApplication>
#include <QDir>

namespace {

// uvicorn unloads the model and exits within a second (measured); a stuck one is killed.
constexpr int MLX_STOP_GRACE_MS = 5000;

} // namespace

ServerProcess::ServerProcess(QObject *parent) : QObject(parent), m_parser(std::make_unique<LogParser>()) {
    m_killTimer.setSingleShot(true);
    m_killTimer.setInterval(MLX_STOP_GRACE_MS);
    connect(&m_killTimer, &QTimer::timeout, &m_process, &QProcess::kill);
    m_process.setProcessChannelMode(QProcess::MergedChannels);
    HiddenProcess::configure(m_process);
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &ServerProcess::readOutput);
    connect(&m_process, &QProcess::finished, this, &ServerProcess::onFinished);
    connect(&m_process, &QProcess::errorOccurred, this, &ServerProcess::onError);
}

ServerProcess::~ServerProcess() {
    if (isRunning()) {
        m_process.disconnect(this);
        // Quitting while an MLX model is served: let it unload, but never hang the quit.
        if (m_engine == Engine::Mlx) {
            m_process.terminate();
            m_process.waitForFinished(MLX_STOP_GRACE_MS);
        }
        m_process.kill();
        m_process.waitForFinished();
    }
}

void ServerProcess::start(const AssembledLaunch &launch, Engine engine) {
    m_engine = engine;
    m_parser = engine == Engine::Mlx ? std::unique_ptr<ServerLogParser>(std::make_unique<MlxLogParser>())
                                     : std::unique_ptr<ServerLogParser>(std::make_unique<LogParser>());
    m_process.setProgram(launch.argv.value(0));
#ifdef Q_OS_WIN
    // CreateProcess takes one string, so Windows joins argv with list2cmdline quoting.
    m_process.setNativeArguments(CommandLine::join(launch.argv.mid(1)));
#else
    // POSIX passes argv as an array (mac plan section 8.1). CommandLine::join stays the display
    // helper for the golden `[LAUNCHER] Executing command:` line.
    m_process.setArguments(launch.argv.mid(1));
#endif
    m_process.setProcessEnvironment(launch.environment);
    m_process.start();
}

void ServerProcess::stop() {
    if (!isRunning()) {
        return;
    }
    if (m_engine == Engine::Mlx) {
        m_process.terminate();
        m_killTimer.start();
        return;
    }
    m_process.kill();
}

void ServerProcess::readOutput() {
    const QByteArray bytes = m_process.readAllStandardOutput();
    if (!bytes.isEmpty()) {
        emit outputRead(bytes);
    }
    for (const LogEvent &event : m_parser->feed(bytes)) {
        emit eventRead(event);
    }
}

void ServerProcess::onFinished(int exitCode) {
    m_killTimer.stop();
    readOutput();
    for (const LogEvent &event : m_parser->finish()) {
        emit eventRead(event);
    }
    emit exited(quint32(exitCode));
}

void ServerProcess::onError(QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart) {
        return;  // crashes and kills arrive through finished() with their exit code
    }
    emit failedToStart(QCoreApplication::translate("ServerProcess", "Could not start %1: %2")
                           .arg(QDir::toNativeSeparators(m_process.program()), m_process.errorString()));
}
