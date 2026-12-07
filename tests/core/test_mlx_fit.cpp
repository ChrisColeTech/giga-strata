#include "mlx/mlx_fit.h"

#include <QtTest>

class TestMlxFit : public QObject {
    Q_OBJECT

private:
    static constexpr qint64 GIB = qint64(1) << 30;

    // The Qwen4-35B's KV shape: 10 full-attention layers, 2 KV heads of 256.
    static MlxModelInfo qwen4() {
        MlxModelInfo info;
        info.weightBytes = 35555063118;
        info.kvLayers = 10;
        info.kvHeads = 2;
        info.headDim = 256;
        return info;
    }

private slots:
    void kvCacheScalesWithContextAndBits() {
        const MlxFit full = MlxFit::estimate(qwen4(), 32768, 0, 0);
        QCOMPARE(full.kvBytes, qint64(2) * 10 * 2 * 256 * 32768 * 2);  // 640 MiB at 16 bits
        QCOMPARE(MlxFit::estimate(qwen4(), 32768, 8, 0).kvBytes, full.kvBytes / 2);
        QCOMPARE(MlxFit::estimate(qwen4(), 0, 0, 0).kvBytes, qint64(0));
    }

    void lineSaysFitsOrMayNotFit() {
        QCOMPARE(MlxFit::estimate(qwen4(), 32768, 0, qint64(51.8 * GIB)).line(),
                 QStringLiteral("Fits: 33.7 GB of 51.8 GB"));
        const MlxFit tight = MlxFit::estimate(qwen4(), 32768, 0, 30 * GIB);
        QVERIFY(!tight.fits());
        QCOMPARE(tight.line(),
                 QStringLiteral("May not fit: 33.7 GB of 30.0 GB; macOS will swap or end the run"));
        QVERIFY(MlxFit::estimate(qwen4(), 0, 0, 0).line().startsWith(QStringLiteral("Needs 33.1 GB")));
    }
};

QTEST_GUILESS_MAIN(TestMlxFit)
#include "test_mlx_fit.moc"
