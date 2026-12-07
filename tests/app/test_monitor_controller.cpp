#include "monitor_controller.h"

#include <QSignalSpy>
#include <QtTest>

// Uses a probe whose nvidia-smi does not exist, so no GPU is touched and the run is offline.
class TestMonitorController : public QObject {
    Q_OBJECT

private slots:
    void firstReadingCarriesRamAndGpuError() {
        MonitorController monitor(HardwareProbe(QStringLiteral("giga-strata-no-such-nvidia-smi")));
        QSignalSpy readingSpy(&monitor, &MonitorController::readingChanged);
        QVERIFY(readingSpy.wait(MonitorController::POLL_INTERVAL_MS * 3));
        QVERIFY(monitor.hasReading());
        QVERIFY(monitor.hasRam());
        QVERIFY(monitor.freeRamBytes() <= monitor.totalRamBytes());
#ifdef Q_OS_MACOS
        // The synthetic Apple GPU is always present; a bogus server path is not an error.
        QCOMPARE(monitor.gpus().size(), 1);
        QVERIFY(monitor.gpuError().isEmpty());
#else
        QVERIFY(monitor.gpus().isEmpty());
        QVERIFY(!monitor.gpuError().isEmpty());
#endif
    }

    void pausedMonitorStopsPolling() {
        MonitorController monitor(HardwareProbe(QStringLiteral("giga-strata-no-such-nvidia-smi")));
        QSignalSpy readingSpy(&monitor, &MonitorController::readingChanged);
        QVERIFY(readingSpy.wait(MonitorController::POLL_INTERVAL_MS * 3));
        monitor.setPaused(true);
        QVERIFY(monitor.isPaused());
        readingSpy.clear();
        QTest::qWait(MonitorController::POLL_INTERVAL_MS + MonitorController::POLL_INTERVAL_MS / 2);
        QCOMPARE(readingSpy.count(), 0);
    }

    void stoppedMonitorIgnoresResume() {
        MonitorController monitor(HardwareProbe(QStringLiteral("giga-strata-no-such-nvidia-smi")));
        monitor.stop();
        monitor.setPaused(false);
        monitor.setPaused(true);
        QVERIFY(!monitor.isPaused());
    }

#ifdef Q_OS_MACOS
    // The planner budgets the whole working set (free == total) and a fixed RAM tier; the gauges
    // must show live use instead (wired memory is never 0 on a running Mac).
    void macGaugesShowLiveUseWhilePlanningStaysWhole() {
        MonitorController monitor(HardwareProbe(QStringLiteral("giga-strata-no-such-llama-server")));
        QSignalSpy readingSpy(&monitor, &MonitorController::readingChanged);
        QVERIFY(readingSpy.wait(MonitorController::POLL_INTERVAL_MS * 3));
        const std::optional<HardwareSnapshot> snapshot = monitor.snapshot();
        QVERIFY(snapshot.has_value());
        const Gpu &planned = snapshot->gpus.constFirst();
        QCOMPARE(planned.freeMib, planned.totalMib);
        const QVariantMap gauge = monitor.gpus().constFirst().toMap();
        QCOMPARE(gauge.value(QStringLiteral("totalMib")).toDouble(), double(planned.totalMib));
        QVERIFY(gauge.value(QStringLiteral("freeMib")).toDouble() < double(planned.totalMib));
        QVERIFY(monitor.freeRamBytes() > 0);
        QVERIFY(monitor.freeRamBytes() <= monitor.totalRamBytes());
    }
#endif
};

QTEST_GUILESS_MAIN(TestMonitorController)
#include "test_monitor_controller.moc"
