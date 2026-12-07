#include "hardware/hardware_probe.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

// Offline by design (R31): nothing here touches a real GPU.
class TestHardwareProbe : public QObject {
    Q_OBJECT

private slots:
#ifndef Q_OS_MACOS
    // Windows and Linux both read NVIDIA GPUs through nvidia-smi.
    void missingProgramFailsWithSentence() {
        const HardwareProbe probe(QStringLiteral("giga-strata-no-such-nvidia-smi"));
        const Result<QVector<Gpu>> gpus = probe.queryGpus();
        QVERIFY(!gpus.ok());
        QVERIFY(gpus.error().contains(QStringLiteral("nvidia-smi was not found")));
    }

    void snapshotKeepsRamWhenGpusFail() {
        const HardwareProbe probe(QStringLiteral("giga-strata-no-such-nvidia-smi"));
        const HardwareSnapshot snapshot = probe.snapshot();
        QVERIFY(snapshot.gpus.isEmpty());
        QVERIFY(snapshot.freeRamBytes.has_value());
    }
#else
    // macOS always has the one synthetic Apple GPU; a bogus server path just falls back to
    // 0.75 x hw.memsize for its working set (mac plan section 5.3).
    void appleGpuIsAlwaysPresent() {
        const HardwareProbe probe(QStringLiteral("giga-strata-no-such-llama-server"));
        const Result<QVector<Gpu>> gpus = probe.queryGpus();
        QVERIFY(gpus.ok());
        QCOMPARE(gpus.value().size(), 1);
        QCOMPARE(gpus.value().constFirst().index, 0);
        QVERIFY(!gpus.value().constFirst().name.isEmpty());
        QVERIFY(gpus.value().constFirst().totalMib > 0);
        QCOMPARE(gpus.value().constFirst().freeMib, gpus.value().constFirst().totalMib);
    }

    void snapshotSplitsTheUnifiedPool() {
        const HardwareProbe probe(QStringLiteral("giga-strata-no-such-llama-server"));
        const HardwareSnapshot snapshot = probe.snapshot();
        QCOMPARE(snapshot.gpus.size(), 1);
        QVERIFY(snapshot.freeRamBytes.has_value());
        QVERIFY(*snapshot.freeRamBytes >= 0);
        QVERIFY(snapshot.gpus.constFirst().totalMib > 0);
    }

    // The working set comes from the server's --list-devices, asked once per server build: the
    // monitor polls every second and must not start a Metal enumeration each time.
    void workingSetIsReadOnceAndCached() {
        const QString fake = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("fake_server"));
        QVERIFY2(QFileInfo(fake).isExecutable(), qPrintable(fake));
        QTemporaryDir scratch;
        QVERIFY(scratch.isValid());
        const QString counter = scratch.filePath(QStringLiteral("count"));
        qputenv("GIGA_STRATA_FAKE_LIST_COUNT", counter.toLocal8Bit());
        const HardwareProbe probe(fake);
        for (int poll = 0; poll < 3; ++poll) {
            const Result<QVector<Gpu>> gpus = probe.queryGpus();
            QVERIFY(gpus.ok());
            QCOMPARE(gpus.value().constFirst().totalMib, qint64(12345));
        }
        qunsetenv("GIGA_STRATA_FAKE_LIST_COUNT");
        QFile count(counter);
        QVERIFY(count.open(QIODevice::ReadOnly));
        QCOMPARE(count.readAll().size(), 1);
    }
#endif
};

QTEST_GUILESS_MAIN(TestHardwareProbe)
#include "test_hardware_probe.moc"
