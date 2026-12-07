#pragma once

#include "launch/launch_assembler.h"
#include "launch/log_event.h"
#include "launch/server_log_parser.h"

#include <QObject>
#include <QProcess>
#include <QTimer>

#include <memory>

// One running server: started hidden (02 D6) with the exact Python command line
// (CommandLine::join through setNativeArguments), its merged output parsed as it arrives. A
// llama-server is killed on stop: a console llama-server ignores the WM_CLOSE that terminate()
// posts. An MLX engine (docs/08 section 4) gets SIGTERM so uvicorn unloads the model cleanly,
// and is killed if it is still running 5 s later.
class ServerProcess : public QObject {
    Q_OBJECT

public:
    enum class Engine { Llama, Mlx };

    explicit ServerProcess(QObject *parent = nullptr);
    ~ServerProcess() override;

    void start(const AssembledLaunch &launch, Engine engine = Engine::Llama);
    void stop();
    bool isRunning() const { return m_process.state() != QProcess::NotRunning; }
    Engine engine() const { return m_engine; }
    const LogSummary &summary() const { return m_parser->summary(); }
    // CrashExit on a Unix signal death; ServerExit uses it to explain a macOS crash (section 8.4).
    QProcess::ExitStatus exitStatus() const { return m_process.exitStatus(); }

signals:
    // The merged output exactly as read, before parsing (the run log file keeps it raw).
    void outputRead(const QByteArray &bytes);
    void eventRead(const LogEvent &event);
    // exitCode as Windows reports it, so NTSTATUS codes like 0xC0000135 survive.
    void exited(quint32 exitCode);
    void failedToStart(const QString &message);

private:
    void readOutput();
    void onFinished(int exitCode);
    void onError(QProcess::ProcessError error);

    QProcess m_process;
    std::unique_ptr<ServerLogParser> m_parser;
    Engine m_engine = Engine::Llama;
    QTimer m_killTimer;
};
