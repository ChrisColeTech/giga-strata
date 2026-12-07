#pragma once

#include "launch/run_log_file.h"

#include <QByteArray>
#include <QString>

class LogModel;

// Where one Serve's lines go (05 section 4): the log drawer, and a RunLogFile in the run-log
// folder holding the launcher lines, the server's raw output and how the run ended. No file is
// written when the folder is empty (tests).
class LaunchLog {
public:
    LaunchLog(LogModel &drawer, QString directory);

    // Closes any previous file and starts the next run's, naming it in the drawer.
    void open(const QString &modelPath);
    // A launcher message for the drawer and the file.
    void message(const QString &text);
    void raw(const QByteArray &bytes) { m_file.appendRaw(bytes); }
    // Writes how the run ended (when the file is still open) and closes it.
    void close(const QString &endLine);

private:
    LogModel &m_drawer;
    QString m_directory;
    RunLogFile m_file;
};
