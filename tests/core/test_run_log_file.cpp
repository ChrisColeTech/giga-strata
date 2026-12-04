#include "launch/run_log_file.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class TestRunLogFile : public QObject {
    Q_OBJECT

private:
    static void touch(const QString &path) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
    }

    static QString read(const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
    }

    static const QDateTime &noon() {
        static const QDateTime value(QDate(2026, 12, 4), QTime(12, 0, 0));
        return value;
    }

private slots:
    void namesByStartTime() {
        QCOMPARE(RunLogFile::fileName(noon(), 1), QStringLiteral("server-run-20261204-120000.log"));
        QCOMPARE(RunLogFile::fileName(noon(), 3), QStringLiteral("server-run-20261204-120000-3.log"));
    }

    void writesLauncherTextAndRawOutputInOrder() {
        QTemporaryDir root;
        const QString directory = root.filePath(QStringLiteral("logs"));  // created on open
        RunLogFile log;
        QVERIFY(log.open(directory, noon()).ok());
        QCOMPARE(log.path(), QDir::toNativeSeparators(directory + QStringLiteral("/server-run-20261204-120000.log")));
        log.appendText(QStringLiteral("[LAUNCHER] Executing command: x"));
        log.appendRaw(QByteArrayLiteral("server line 1\r\nserver li"));
        // flushed per write: readable before close, as after a crash
        QCOMPARE(read(log.path()), QStringLiteral("[LAUNCHER] Executing command: x\nserver line 1\r\nserver li"));
        log.appendRaw(QByteArrayLiteral("ne 2\r\n"));
        log.appendText(QStringLiteral("\n[LAUNCHER] Server exited with code 1\n"));
        log.close();
        QVERIFY(!log.isOpen());
        QVERIFY(log.path().isEmpty());
        QCOMPARE(read(QDir(directory).filePath(QStringLiteral("server-run-20261204-120000.log"))),
                 QStringLiteral("[LAUNCHER] Executing command: x\nserver line 1\r\nserver line 2\r\n\n"
                                "[LAUNCHER] Server exited with code 1\n"));
    }

    void sameSecondGetsASuffix() {
        QTemporaryDir root;
        RunLogFile first;
        RunLogFile second;
        QVERIFY(first.open(root.path(), noon()).ok());
        QVERIFY(second.open(root.path(), noon()).ok());
        QVERIFY(second.path().endsWith(QStringLiteral("server-run-20261204-120000-2.log")));
    }

    void keepsTheNewestRunLogsOnly() {
        QTemporaryDir root;
        QDir directory(root.path());
        for (int i = 0; i < RunLogFile::KEEP_COUNT + 5; ++i) {
            touch(directory.filePath(RunLogFile::fileName(noon().addSecs(-3600 + i), 1)));
        }
        touch(directory.filePath(QStringLiteral("build_debug.log")));     // the build scripts' logs
        touch(directory.filePath(QStringLiteral("server_debug.log")));
        touch(directory.filePath(QStringLiteral("server-run-notes.txt")));

        RunLogFile log;
        QVERIFY(log.open(root.path(), noon()).ok());  // the 26th run log: the 6 oldest go
        const QStringList runs = directory.entryList({QStringLiteral("server-run-*.log")}, QDir::Files, QDir::Name);
        QCOMPARE(runs.size(), RunLogFile::KEEP_COUNT);
        QCOMPARE(runs.first(), RunLogFile::fileName(noon().addSecs(-3600 + 6), 1));
        QCOMPARE(runs.last(), QStringLiteral("server-run-20261204-120000.log"));
        QVERIFY(directory.exists(QStringLiteral("build_debug.log")));
        QVERIFY(directory.exists(QStringLiteral("server_debug.log")));
        QVERIFY(directory.exists(QStringLiteral("server-run-notes.txt")));
    }

    void suffixedRunSortsAfterItsSecond() {
        QTemporaryDir root;
        QDir directory(root.path());
        touch(directory.filePath(QStringLiteral("server-run-20261204-120000-2.log")));
        touch(directory.filePath(QStringLiteral("server-run-20261204-120000.log")));
        QCOMPARE(RunLogFile::prune(root.path(), 1), QStringList{QStringLiteral("server-run-20261204-120000.log")});
    }
};

QTEST_APPLESS_MAIN(TestRunLogFile)
#include "test_run_log_file.moc"
