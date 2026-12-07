#pragma once

#include "launch/log_event.h"
#include "launch/log_summary.h"

#include <QByteArray>
#include <QVector>

// What ServerProcess feeds a server's merged output to: LogParser for llama-server, MlxLogParser
// for mlx-vlm (MLX plan section 4). Both turn raw chunks into LogEvents and keep a LogSummary for
// the exit interpretation.
class ServerLogParser {
public:
    virtual ~ServerLogParser() = default;

    virtual QVector<LogEvent> feed(const QByteArray &chunk) = 0;
    // At process exit: the last unterminated line, if any.
    virtual QVector<LogEvent> finish() = 0;
    virtual const LogSummary &summary() const = 0;
};
