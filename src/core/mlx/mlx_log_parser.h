#pragma once

#include "launch/line_splitter.h"
#include "launch/server_log_parser.h"

#include <QString>

// Reads mlx-vlm's merged output (MLX plan section 4): Python logging lines
// ("2026-12-07 03:16:18,812 - INFO - ...") and uvicorn's ("INFO:     Uvicorn running on ...").
// Prefill/Decode completed lines become request timings; "Pre-loading language model" starts the
// load; a failed preload or a traceback's final line is the failure summary. Readiness is not
// read here: MlxHealthPoller asks /health. Keys only on the stable prefixes in section 1, so a
// reworded line degrades to a plain log line.
class MlxLogParser : public ServerLogParser {
public:
    QVector<LogEvent> feed(const QByteArray &chunk) override;
    QVector<LogEvent> finish() override;
    const LogSummary &summary() const override { return m_summary; }

private:
    void parseLine(const QString &line, QVector<LogEvent> &events);
    LogEvent::Kind kindOf(const QString &line);
    void parseTiming(const QString &line, QVector<LogEvent> &events);
    void parseState(const QString &line, QVector<LogEvent> &events);

    LineSplitter m_splitter;
    LogSummary m_summary;
    bool m_isInTraceback = false;
};
