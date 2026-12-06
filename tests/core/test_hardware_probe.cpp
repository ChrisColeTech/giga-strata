#include "hardware/hardware_probe.h"

#include <QtTest>

// Offline by design (R31): nothing here touches a real GPU.
class TestHardwareProbe : public QObject {
    Q_OBJECT

private slots:
#ifdef Q_OS_WIN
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
#endif
};

QTEST_GUILESS_MAIN(TestHardwareProbe)
#include "test_hardware_probe.moc"
