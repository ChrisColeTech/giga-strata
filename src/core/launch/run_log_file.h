#pragma once

#include "common/result.h"

#include <QByteArray>
#include <QDateTime>
#include <QFile>
#include <QString>
#include <QStringList>

// One Serve run's log on disk, so a run that failed can be read after the app is closed: the
// launcher's lines and the server's raw merged output, in arrival order, flushed per write so a
// crash or kill of the app keeps the tail. Only the newest KEEP_COUNT run logs are kept.
class RunLogFile {
public:
    static constexpr int KEEP_COUNT = 20;

    // Creates `directory`, opens a new server-run-YYYYMMDD-HHMMSS.log there (a "-N" suffix when
    // that name is taken) and prunes older run logs down to KEEP_COUNT.
    Result<void> open(const QString &directory, const QDateTime &startedAt);
    bool isOpen() const { return m_file.isOpen(); }
    // Native separators; empty when not open.
    QString path() const;

    // Launcher text, UTF-8; a missing final newline is added.
    void appendText(const QString &text);
    // Server output exactly as it arrived.
    void appendRaw(const QByteArray &bytes);
    void close();

    // Deletes the oldest server-run-*.log files in `directory` beyond `keepCount`; no other file is
    // touched. Returns the names it deleted.
    static QStringList prune(const QString &directory, int keepCount);
    static QString fileName(const QDateTime &startedAt, int attempt);

private:
    QFile m_file;
};
