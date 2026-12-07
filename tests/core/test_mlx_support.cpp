#include "mlx/mlx_support.h"

#include <QFile>
#include <QtTest>

// The table giga_mlx_serve.py --list-models printed for mlx-vlm 0.8.3 (tests/core/data/mlx).
class TestMlxSupport : public QObject {
    Q_OBJECT

private:
    static MlxSupport recorded() {
        QFile file(QStringLiteral(GIGA_STRATA_TEST_DATA "/mlx/mlx_models.json"));
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("missing mlx_models.json fixture");
        }
        return MlxSupport::fromJson(file.readAll()).value();
    }

    static MlxModelInfo model(const QString &type) {
        MlxModelInfo info;
        info.modelType = type;
        return info;
    }

private slots:
    void ownerModelsAreRunnable() {
        const MlxSupport support = recorded();
        QCOMPARE(support.version(), QStringLiteral("0.8.3"));
        QVERIFY(support.reasonFor(model(QStringLiteral("qwen4_moe"))).isEmpty());
        QVERIFY(support.reasonFor(model(QStringLiteral("qwen2"))).isEmpty());
    }

    void remappingAndCaseFollowMlxVlm() {
        const MlxSupport support = recorded();
        QCOMPARE(support.resolved(QStringLiteral("Mistral")), QStringLiteral("llama"));
        QVERIFY(support.reasonFor(model(QStringLiteral("Mistral"))).isEmpty());
        QCOMPARE(support.resolved(QStringLiteral("Qwen2")), QStringLiteral("qwen2"));
    }

    void unrunnableModelsSayWhy() {
        const MlxSupport support = recorded();
        QCOMPARE(support.reasonFor(model(QStringLiteral("nosuch_arch"))),
                 QStringLiteral("The MLX engine (mlx-vlm 0.8.3) cannot run the nosuch_arch architecture."));
        QVERIFY(support.reasonFor(model(QString())).contains(QStringLiteral("no model_type")));
        MlxModelInfo custom = model(QStringLiteral("qwen2"));
        custom.hasCustomCode = true;
        QVERIFY(support.reasonFor(custom).contains(QStringLiteral("model_file")));
        // Shared helper modules are not architectures.
        QVERIFY(!support.reasonFor(model(QStringLiteral("activations"))).isEmpty());
    }

    void unreadableTableIsAnError() {
        QVERIFY(!MlxSupport::fromJson("not json").ok());
        QVERIFY(!MlxSupport::fromJson("{\"model_types\": []}").ok());
    }
};

QTEST_GUILESS_MAIN(TestMlxSupport)
#include "test_mlx_support.moc"
