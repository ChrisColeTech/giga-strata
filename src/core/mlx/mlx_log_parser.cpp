#include "mlx/mlx_log_parser.h"

#include <QRegularExpression>

namespace {

// "<date> <time>,<ms> - LEVEL - message" (logging.basicConfig in mlx_vlm.server.cli) or
// uvicorn's "LEVEL:    message".
const QRegularExpression
    LEVEL(QStringLiteral("^(?:\\d{4}-\\d\\d-\\d\\d [\\d:,]+ - ([A-Z]+) - |([A-Z]+):\\s+)"));
const QRegularExpression
    TIMING(QStringLiteral("^(Prefill|Decode) completed: .*?(?:prompt|generated)_tokens=(\\d+)"
                          ".*? elapsed=([\\d.]+)s rate=([\\d.]+) tok/s"));
const QRegularExpression PRELOAD(QStringLiteral("^Pre-loading language model: (.*)$"));
const QRegularExpression UVICORN(QStringLiteral("^Uvicorn running on (https?://\\S+)"));
const QRegularExpression
    PRELOAD_FAILED(QStringLiteral("^Failed to pre-load language model (['\"]).*\\1: (.*)$"));
const QString READY = QStringLiteral("Language model ready.");
const QString TRACEBACK = QStringLiteral("Traceback (most recent call last):");

LogEvent typed(LogEvent::Type type, const QString &text = QString()) {
    LogEvent event;
    event.type = type;
    event.text = text;
    return event;
}

QString messageOf(const QString &line) {
    const QRegularExpressionMatch level = LEVEL.match(line);
    return level.hasMatch() ? line.mid(level.capturedLength()) : line;
}

}  // namespace

QVector<LogEvent> MlxLogParser::feed(const QByteArray &chunk) {
    QVector<LogEvent> events;
    for (const QString &line : m_splitter.feed(chunk)) {
        parseLine(line, events);
    }
    return events;
}

QVector<LogEvent> MlxLogParser::finish() {
    QVector<LogEvent> events;
    for (const QString &line : m_splitter.finish()) {
        parseLine(line, events);
    }
    return events;
}

void MlxLogParser::parseLine(const QString &line, QVector<LogEvent> &events) {
    LogEvent lineEvent = typed(LogEvent::Type::Line, line);
    lineEvent.kind = kindOf(line);
    events.append(lineEvent);
    if (lineEvent.kind == LogEvent::Kind::Error) {
        m_summary.lastErrorLine = line;
    }
    const QString message = messageOf(line);
    parseTiming(message, events);
    parseState(message, events);
}

LogEvent::Kind MlxLogParser::kindOf(const QString &line) {
    if (line.startsWith(TRACEBACK)) {
        m_isInTraceback = true;
        return LogEvent::Kind::Error;
    }
    if (m_isInTraceback) {
        // A traceback's frames are indented; its first unindented line is "Error: message".
        m_isInTraceback = line.isEmpty() || line.front().isSpace();
        return LogEvent::Kind::Error;
    }
    const QRegularExpressionMatch level = LEVEL.match(line);
    const QString name = level.captured(1).isEmpty() ? level.captured(2) : level.captured(1);
    if (name == QLatin1String("ERROR") || name == QLatin1String("CRITICAL")) {
        return LogEvent::Kind::Error;
    }
    return name == QLatin1String("WARNING") ? LogEvent::Kind::Warning : LogEvent::Kind::Server;
}

void MlxLogParser::parseTiming(const QString &message, QVector<LogEvent> &events) {
    const QRegularExpressionMatch timing = TIMING.match(message);
    if (!timing.hasMatch()) {
        return;
    }
    LogEvent event = typed(LogEvent::Type::RequestTiming);
    event.isPrompt = timing.captured(1) == QLatin1String("Prefill");
    event.tokens = timing.captured(2).toLongLong();
    event.milliseconds = timing.captured(3).toDouble() * 1000.0;
    event.tokensPerSecondText = timing.captured(4);
    event.tokensPerSecond = event.tokensPerSecondText.toDouble();
    events.append(event);
}

void MlxLogParser::parseState(const QString &message, QVector<LogEvent> &events) {
    const QRegularExpressionMatch preload = PRELOAD.match(message);
    if (preload.hasMatch()) {
        m_summary.hasStartedLoading = true;
        m_summary.loadError.clear();
        events.append(typed(LogEvent::Type::LoadingStarted, preload.captured(1)));
        return;
    }
    const QRegularExpressionMatch uvicorn = UVICORN.match(message);
    if (uvicorn.hasMatch()) {
        m_summary.listeningUrl = uvicorn.captured(1);
        return;
    }
    if (message == READY) {
        m_summary.isListening = true;  // ServerExit's "after ready" reading
        return;
    }
    const QRegularExpressionMatch failed = PRELOAD_FAILED.match(message);
    if (failed.hasMatch() && m_summary.loadError.isEmpty()) {
        m_summary.loadError = failed.captured(2).trimmed();
        events.append(typed(LogEvent::Type::LoadError, m_summary.loadError));
    }
}
