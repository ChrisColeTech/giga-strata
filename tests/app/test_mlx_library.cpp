#include "mlx_runtime.h"
#include "model_config_store.h"
#include "model_library.h"
#include "settings_store.h"

#include "fake_mlx_runtime.h"
#include "mlx_folder.h"
#include "synthetic_model.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

// MLX folders in the Models table (docs/08 sections 3 and 8): next to a GGUF, the owner's two
// kinds of MLX model, an architecture the engine cannot run, a hidden working copy and a folder
// without weights. macOS lists MLX rows; Windows and Linux never do.
class TestMlxLibrary : public QObject {
    Q_OBJECT

private:
    struct World {
        QTemporaryDir folder;
        QString python;
        std::unique_ptr<MlxRuntime> runtime;
        std::unique_ptr<SettingsStore> settings;
        std::unique_ptr<ModelConfigStore> configs;
        std::unique_ptr<ModelLibrary> library;

        explicit World(bool hasRuntime = true) {
            const QString models = folder.filePath(QStringLiteral("models"));
            SyntheticModel::write(models + QStringLiteral("/gguf/Big-Q4_K_M.gguf"),
                                  SyntheticModel::moe(QStringLiteral("testmoe"), 4));
            MlxFolder::write(models + QStringLiteral("/lmstudio-community/Qwen2.5-0.5B-Instruct-MLX-4bit"),
                             MlxFolder::denseQuantized(), {4096});
            MlxFolder::write(models + QStringLiteral("/AtomicChat/Qwen4-35B-A3B-MLX-4bit"),
                             MlxFolder::mixedMoe(), {1000, 1000, 500});
            QJsonObject unknown = MlxFolder::denseQuantized();
            unknown.insert(QStringLiteral("model_type"), QStringLiteral("nosuch_arch"));
            MlxFolder::write(models + QStringLiteral("/other/Nosuch-MLX"), unknown, {10});
            MlxFolder::write(models + QStringLiteral("/.cache/huggingface/download/Partial"),
                             MlxFolder::denseQuantized(), {10});
            MlxFolder::write(models + QStringLiteral("/bartowski/NoWeights"), MlxFolder::denseQuantized(), {});
            const QString runtimeRoot = folder.filePath(QStringLiteral("mlx-runtime"));
            python = hasRuntime ? FakeMlxRuntime::write(runtimeRoot, QCoreApplication::applicationFilePath())
                                : runtimeRoot + QStringLiteral("/bin/python3");
            runtime = std::make_unique<MlxRuntime>(python, FakeMlxRuntime::script(runtimeRoot));
            settings =
                std::make_unique<SettingsStore>(folder.filePath(QStringLiteral("launcher_settings.json")));
            configs = std::make_unique<ModelConfigStore>(folder.filePath(QStringLiteral("configs")),
                                                         [] { return QVector<int>{0}; });
            library = std::make_unique<ModelLibrary>(*settings, *configs,
                                                     folder.filePath(QStringLiteral("moe_usage")),
                                                     ShellActions(), runtime.get());
        }

        bool scan() {
            QSignalSpy done(library.get(), &ModelLibrary::modelCountChanged);
            library->addFolder(QUrl::fromLocalFile(folder.filePath(QStringLiteral("models"))));
            while (done.wait(10000)) {
                if (!library->isScanning() && library->modelCount() > 0) {
                    return true;
                }
            }
            return false;
        }

        // The row of `name`'s cell `role` in the sorted table.
        QVariant cell(const QString &name, const char *role) const {
            QAbstractItemModel *table = library->tableModel();
            for (int row = 0; row < table->rowCount(); ++row) {
                if (table->index(row, 0).data(table->roleNames().key("name")).toString() == name) {
                    return table->index(row, 0).data(table->roleNames().key(role));
                }
            }
            return {};
        }
    };

private slots:
    void mlxFoldersAreRowsOnMacOnly() {
        World world;
        QVERIFY(world.scan());
#ifdef Q_OS_MACOS
        QCOMPARE(world.library->modelCount(), 4);  // the GGUF and three MLX folders
        QCOMPARE(world.cell(QStringLiteral("Big-Q4_K_M"), "engine").toString(), QStringLiteral("GGUF"));
        const QString small = QStringLiteral("Qwen2.5-0.5B-Instruct-MLX-4bit");
        QCOMPARE(world.cell(small, "engine").toString(), QStringLiteral("MLX"));
        QCOMPARE(world.cell(small, "type").toString(), QStringLiteral("qwen2"));
        QCOMPARE(world.cell(small, "quant").toString(), QStringLiteral("MLX 4-bit"));
        QCOMPARE(world.cell(small, "sizeBytes").toDouble(), 4096.0);
        QCOMPARE(world.cell(small, "experts").toInt(), 0);
        QVERIFY(world.cell(small, "unsupportedReason").toString().isEmpty());
        QVERIFY(QFileInfo(world.cell(small, "path").toString()).isDir());
        const QString big = QStringLiteral("Qwen4-35B-A3B-MLX-4bit");
        QCOMPARE(world.cell(big, "type").toString(), QStringLiteral("qwen4_moe"));
        QCOMPARE(world.cell(big, "quant").toString(), QStringLiteral("MLX 4/8-bit"));
        QCOMPARE(world.cell(big, "sizeBytes").toDouble(), 2500.0);
        QCOMPARE(world.cell(big, "experts").toInt(), 256);
        QCOMPARE(world.cell(big, "files").toInt(), 3);
        QVERIFY(world.cell(big, "hasProjector").toBool());
        QCOMPARE(world.cell(QStringLiteral("Nosuch-MLX"), "unsupportedReason").toString(),
                 QStringLiteral("The MLX engine (mlx-vlm 0.8.3) cannot run the nosuch_arch architecture."));
        QCOMPARE(world.library->filterValues(QStringLiteral("engine")),
                 (QStringList{QStringLiteral("GGUF"), QStringLiteral("MLX")}));
#else
        QCOMPARE(world.library->modelCount(), 1);
        QCOMPARE(world.cell(QStringLiteral("Big-Q4_K_M"), "engine").toString(), QStringLiteral("GGUF"));
#endif
    }

    void withoutAnEngineMlxRowsSayWhy() {
#ifndef Q_OS_MACOS
        QSKIP("MLX folders are listed on macOS only");
#else
        World world(false);
        QVERIFY(world.scan());
        QCOMPARE(world.library->modelCount(), 4);
        QVERIFY2(
            world.cell(QStringLiteral("Qwen2.5-0.5B-Instruct-MLX-4bit"), "unsupportedReason")
                .toString()
                .startsWith(QStringLiteral("No MLX engine to run it:")),
            qPrintable(
                world.cell(QStringLiteral("Qwen2.5-0.5B-Instruct-MLX-4bit"), "unsupportedReason").toString()));
        QVERIFY(world.cell(QStringLiteral("Big-Q4_K_M"), "unsupportedReason").toString().isEmpty());
#endif
    }
};

QTEST_GUILESS_MAIN(TestMlxLibrary)
#include "test_mlx_library.moc"
