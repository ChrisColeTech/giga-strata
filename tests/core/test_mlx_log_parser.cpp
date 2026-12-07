#include "mlx/mlx_log_parser.h"

#include <QFile>
#include <QtTest>

// Real mlx-vlm 0.8.3 output (tests/core/data/mlx): a serve of Qwen2.5-0.5B with five requests,
// and a preload that failed on a broken safetensors file.
class TestMlxLogParser : public QObject {
    Q_OBJECT

private:
    static QVector<LogEvent> parsed(const char *name, MlxLogParser &parser) {
        QFile file(QStringLiteral(GIGA_STRATA_TEST_DATA "/mlx/") + QString::fromLatin1(name));
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        // Odd-sized chunks, as a pipe delivers them.
        const QByteArray bytes = file.readAll();
        QVector<LogEvent> events;
        for (qsizetype at = 0; at < bytes.size(); at += 97) {
            events += parser.feed(bytes.mid(at, 97));
        }
        return events + parser.finish();
    }

    static QVector<LogEvent> ofType(const QVector<LogEvent> &events, LogEvent::Type type) {
        QVector<LogEvent> matching;
        std::copy_if(events.cbegin(), events.cend(), std::back_inserter(matching),
                     [type](const LogEvent &event) { return event.type == type; });
        return matching;
    }

private slots:
    void serveReportsLoadAndTimings() {
        MlxLogParser parser;
        const QVector<LogEvent> events = parsed("serve_qwen2_5_0_5b.log", parser);
        QCOMPARE(ofType(events, LogEvent::Type::Line).size(), 62);
        const QVector<LogEvent> loading = ofType(events, LogEvent::Type::LoadingStarted);
        QCOMPARE(loading.size(), 1);
        QCOMPARE(loading[0].text, QStringLiteral("/models/Qwen2.5-0.5B-Instruct-MLX-4bit"));
        const QVector<LogEvent> timings = ofType(events, LogEvent::Type::RequestTiming);
        QCOMPARE(timings.size(), 10);
        QVERIFY(timings[0].isPrompt);
        QCOMPARE(timings[0].tokens, qint64(36));
        QCOMPARE(timings[0].milliseconds, 786.0);
        QCOMPARE(timings[0].tokensPerSecondText, QStringLiteral("45.8"));
        QVERIFY(!timings[1].isPrompt);
        QCOMPARE(timings[1].tokens, qint64(4));
        QCOMPARE(timings[1].tokensPerSecond, 48.4);
        QVERIFY(ofType(events, LogEvent::Type::Listening).isEmpty());  // readiness is /health's
        QVERIFY(parser.summary().hasStartedLoading);
        QVERIFY(parser.summary().isListening);
        QCOMPARE(parser.summary().listeningUrl, QStringLiteral("http://127.0.0.1:18731"));
        QVERIFY(parser.summary().loadError.isEmpty());
        QVERIFY(parser.summary().lastErrorLine.isEmpty());
    }

    void failedPreloadIsTheLoadError() {
        MlxLogParser parser;
        const QVector<LogEvent> events = parsed("preload_failed.log", parser);
        const QVector<LogEvent> errors = ofType(events, LogEvent::Type::LoadError);
        QCOMPARE(errors.size(), 1);
        QCOMPARE(errors[0].text,
                 QStringLiteral("Failed to load model: [load_safetensors] Invalid json header length "
                                "file /models/fakemodel/model.safetensors"));
        QCOMPARE(parser.summary().loadError, errors[0].text);
        QVERIFY(!parser.summary().isListening);
        // Traceback frames are errors; the line after it is not.
        const QVector<LogEvent> lines = ofType(events, LogEvent::Type::Line);
        const auto kindOf = [&lines](const QString &start) {
            for (const LogEvent &line : lines) {
                if (line.text.startsWith(start)) {
                    return line.kind;
                }
            }
            return LogEvent::Kind::Planner;
        };
        QCOMPARE(kindOf(QStringLiteral("Traceback (most recent call last):")), LogEvent::Kind::Error);
        QCOMPARE(kindOf(QStringLiteral("  File ")), LogEvent::Kind::Error);
        QCOMPARE(kindOf(QStringLiteral("RuntimeError: [load_safetensors]")), LogEvent::Kind::Error);
        QCOMPARE(kindOf(QStringLiteral("INFO:     Shutting down")), LogEvent::Kind::Server);
    }

    void levelsColorLines() {
        MlxLogParser parser;
        const QVector<LogEvent> events = parser.feed("2026-12-07 04:06:33,089 - WARNING - slow\n"
                                                     "ERROR:    [Errno 48] address already in use\n"
                                                     "ModuleNotFoundError: No module named 'mlx'\n");
        QCOMPARE(events.size(), 3);
        QCOMPARE(events[0].kind, LogEvent::Kind::Warning);
        QCOMPARE(events[1].kind, LogEvent::Kind::Error);
        QCOMPARE(parser.summary().lastErrorLine, QStringLiteral("ERROR:    [Errno 48] address already in use"));
    }
};

QTEST_GUILESS_MAIN(TestMlxLogParser)
#include "test_mlx_log_parser.moc"
