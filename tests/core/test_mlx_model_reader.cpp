#include "mlx/mlx_model_reader.h"

#include "mlx_folder.h"

#include "gguf/local_model_source.h"

#include <QTemporaryDir>
#include <QtTest>

class TestMlxModelReader : public QObject {
    Q_OBJECT

private slots:
    void quantizedDenseModel() {
        QTemporaryDir root;
        const QString folder = MlxFolder::write(root.filePath(QStringLiteral("Qwen2.5-0.5B")),
                                                MlxFolder::denseQuantized(), {3000});
        const auto info = MlxModelReader::read(LocalModelSource(), folder);
        QVERIFY2(info.ok(), qPrintable(info.error()));
        QCOMPARE(info.value().modelType, QStringLiteral("qwen2"));
        QCOMPARE(info.value().quant, QStringLiteral("MLX 4-bit"));
        QCOMPARE(info.value().weightBytes, qint64(3000));
        QCOMPARE(info.value().files, 1);
        QCOMPARE(info.value().experts, 0);
        QVERIFY(!info.value().hasVision);
        QCOMPARE(info.value().kvLayers, 24);
        QCOMPARE(info.value().kvHeads, 2);
        QCOMPARE(info.value().headDim, 64);  // hidden 896 / 14 heads
        QVERIFY(info.value().firstWeightsModifiedNs > 0);
    }

    void mixedPrecisionVisionMoe() {
        QTemporaryDir root;
        const QString folder = MlxFolder::write(root.filePath(QStringLiteral("Qwen4-35B")),
                                                MlxFolder::mixedMoe(), {500, 700, 300});
        const auto info = MlxModelReader::read(LocalModelSource(), folder);
        QVERIFY2(info.ok(), qPrintable(info.error()));
        QCOMPARE(info.value().modelType, QStringLiteral("qwen4_moe"));
        QCOMPARE(info.value().quant, QStringLiteral("MLX 4/8-bit"));
        QCOMPARE(info.value().weightBytes, qint64(1500));
        QCOMPARE(info.value().files, 3);
        QCOMPARE(info.value().experts, 256);
        QVERIFY(info.value().hasVision);
        QCOMPARE(info.value().kvLayers, 10);  // every 4th of 40 is full attention
        QCOMPARE(info.value().headDim, 256);
    }

    void unquantizedCheckpointShowsItsDtype() {
        QTemporaryDir root;
        QJsonObject config = MlxFolder::denseQuantized();
        config.remove(QStringLiteral("quantization"));
        config.insert(QStringLiteral("torch_dtype"), QStringLiteral("bfloat16"));
        config.insert(QStringLiteral("model_file"), QStringLiteral("custom.py"));
        const QString folder = MlxFolder::write(root.filePath(QStringLiteral("hf")), config, {10});
        const auto info = MlxModelReader::read(LocalModelSource(), folder);
        QVERIFY(info.ok());
        QCOMPARE(info.value().quant, QStringLiteral("BFLOAT16"));
        QVERIFY(info.value().hasCustomCode);
        QVERIFY(MlxModelReader::isMlxFolder(LocalModelSource(), folder));
    }

    void foldersWithoutWeightsOrConfigAreNotModels() {
        QTemporaryDir root;
        const QString empty =
            MlxFolder::write(root.filePath(QStringLiteral("empty")), MlxFolder::denseQuantized(), {});
        QVERIFY(!MlxModelReader::read(LocalModelSource(), empty).ok());
        QVERIFY(!MlxModelReader::isMlxFolder(LocalModelSource(), empty));
        QVERIFY(!MlxModelReader::read(LocalModelSource(), root.filePath(QStringLiteral("missing"))).ok());
    }

    void unquantizedFolderBesideGgufBelongsToGguf() {
        QTemporaryDir root;
        QJsonObject config = MlxFolder::denseQuantized();
        config.remove(QStringLiteral("quantization"));
        const QString folder = MlxFolder::write(root.filePath(QStringLiteral("mixed")), config, {10});
        QFile gguf(QDir(folder).filePath(QStringLiteral("model-Q4_K_M.gguf")));
        QVERIFY(gguf.open(QIODevice::WriteOnly));
        gguf.close();
        QVERIFY(!MlxModelReader::isMlxFolder(LocalModelSource(), folder));
        // An MLX quantization says it is MLX's even beside a GGUF.
        MlxFolder::write(folder, MlxFolder::denseQuantized(), {10});
        QVERIFY(MlxModelReader::isMlxFolder(LocalModelSource(), folder));
    }
};

QTEST_GUILESS_MAIN(TestMlxModelReader)
#include "test_mlx_model_reader.moc"
