#include "mlx/mlx_exit.h"

#include <QDir>
#include <QtTest>

class TestMlxExit : public QObject {
    Q_OBJECT

private slots:
    void stopIsNeverAFailure() {
        LogSummary failed;
        failed.loadError = QStringLiteral("boom");
        QCOMPARE(MlxExit::interpret(15, true, failed, true).message, QStringLiteral("Server stopped."));
        QVERIFY(!MlxExit::interpret(0, true, failed, false).isFailure);
    }

    void failuresInWords() {
        LogSummary load;
        load.loadError = QStringLiteral("Model type nosuch not supported.");
        QCOMPARE(MlxExit::interpret(0, false, load, false).message,
                 QStringLiteral("The MLX engine could not load the model: Model type nosuch not supported."));
        QVERIFY(MlxExit::interpret(9, false, LogSummary(), true).message.contains(QStringLiteral("memory")));
        QCOMPARE(MlxExit::interpret(11, false, LogSummary(), true).message,
                 QStringLiteral("The MLX engine crashed (signal 11)."));
        LogSummary traceback;
        traceback.lastErrorLine = QStringLiteral("ModuleNotFoundError: No module named 'mlx'");
        QCOMPARE(MlxExit::interpret(1, false, traceback, false).message,
                 QStringLiteral("The MLX engine stopped: ModuleNotFoundError: No module named 'mlx'"));
        QCOMPARE(MlxExit::interpret(1, false, LogSummary(), false).message,
                 QStringLiteral("The MLX engine exited with code 1 before it was ready."));
        QVERIFY(!MlxExit::interpret(0, false, LogSummary(), false).isFailure);
    }

    void missingRuntimeNamesTheFix() {
        QVERIFY(MlxExit::missingRuntime(QString(), false).contains(QStringLiteral("build-mlx-runtime.sh")));
        // The message shows the path with the platform's separators.
        QVERIFY(MlxExit::missingRuntime(QStringLiteral("/venv/bin/python"), true)
                    .contains(QDir::toNativeSeparators(QStringLiteral("/venv/bin/python"))));
    }
};

QTEST_GUILESS_MAIN(TestMlxExit)
#include "test_mlx_exit.moc"
