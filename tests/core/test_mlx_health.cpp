#include "mlx/mlx_health.h"

#include <QFile>
#include <QtTest>

// /health bodies mlx-vlm 0.8.3 answered while loading, when ready and after a failed preload.
class TestMlxHealth : public QObject {
    Q_OBJECT

private:
    static QByteArray fixture(const char *name) {
        QFile file(QStringLiteral(GIGA_STRATA_TEST_DATA "/mlx/") + QString::fromLatin1(name));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }

private slots:
    void loadingCountsLayers() {
        const auto health = MlxHealth::parse(fixture("health_loading.json"));
        QVERIFY(health);
        QVERIFY(!health->isReady);
        QCOMPARE(health->stage, QStringLiteral("evaluating_layers"));
        QCOMPARE(health->completed, 10);
        QCOMPARE(health->total, 40);
        QCOMPARE(health->progressPercent(), 32);  // 10 + 25% of the remaining 90
        QVERIFY(health->failure.isEmpty());
    }

    void readyIsDone() {
        const auto health = MlxHealth::parse(fixture("health_ready.json"));
        QVERIFY(health);
        QVERIFY(health->isReady);
        QCOMPARE(health->progressPercent(), 100);
    }

    void failedPreloadCarriesTheEngineMessage() {
        const auto health = MlxHealth::parse(fixture("health_failed.json"));
        QVERIFY(health);
        QVERIFY(!health->isReady);
        QVERIFY2(
            health->failure.startsWith(QStringLiteral("Failed to load model: [load_safetensors] Invalid json")),
            qPrintable(health->failure));
    }

    void checkpointStageAndStrangers() {
        const auto reading = MlxHealth::parse(
            R"({"model_ready":false,"model_load_progress":{"stage":"loading_checkpoint",)"
            R"("completed_files":3,"total_files":6}})");
        QVERIFY(reading);
        QCOMPARE(reading->progressPercent(), 5);
        QCOMPARE(MlxHealth::parse(R"({"model_ready":false,"model_load_progress":{"stage":"starting"}})")
                     ->progressPercent(),
                 -1);
        QVERIFY(!MlxHealth::parse(R"({"status":"ok"})"));
        QVERIFY(!MlxHealth::parse("<html>"));
    }
};

QTEST_GUILESS_MAIN(TestMlxHealth)
#include "test_mlx_health.moc"
