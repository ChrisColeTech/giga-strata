#include "model_config_store.h"
#include "planner_runner.h"
#include "server_build.h"
#include "settings_store.h"

#include "fake_server_environment.h"
#include "synthetic_model.h"

#include "gguf/shard_cache.h"
#include "common/constants.h"
#include "plan/buffer_model.h"
#include "plan/placement_planner.h"
#include "plan_tiers.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

// Plans a small synthetic MoE model with an injected hardware reading; the build does not exist,
// so the live preview assumes every flag (02 D3) and nothing is ever started.
class TestPlannerRunner : public QObject {
    Q_OBJECT

private:
    struct World {
        QTemporaryDir folder;
        FakeServerEnvironment environment;
        ServerBuild build{environment, QStringLiteral("C:\\no-such-dir\\llama-server.exe")};
        ShardCache shards;
        std::unique_ptr<SettingsStore> settings;
        std::unique_ptr<ModelConfigStore> configs;
        std::unique_ptr<PlannerRunner> runner;
        std::optional<HardwareSnapshot> hardware;
        QString model;

        World() {
            hardware = HardwareSnapshot{{Gpu{0, QStringLiteral("Test GPU"), 8192, 16384}}, qint64(64) << 30};
            model = SyntheticModel::write(folder.filePath(QStringLiteral("models/Test-MoE-Q4_K_M.gguf")),
                                          SyntheticModel::moe(QStringLiteral("testmoe"), 4));
            settings = std::make_unique<SettingsStore>(folder.filePath(QStringLiteral("launcher_settings.json")));
            configs = std::make_unique<ModelConfigStore>(folder.filePath(QStringLiteral("configs")),
                                                         [] { return QVector<int>{0}; });
            const PlanningContext context{&build, &shards, folder.filePath(QStringLiteral("models")),
                                          folder.filePath(QStringLiteral("moe_usage")),
                                          folder.filePath(QStringLiteral("moe_usage/hot"))};
            runner = std::make_unique<PlannerRunner>(*configs, *settings, context, [this] { return hardware; });
        }
    };

private slots:
    void nemoAutoFitsMillionTokenContextWithoutCacheOverrides() {
        using namespace constants;
        const HardwareSnapshot hardware{{Gpu{0, QStringLiteral("GPU 0"), 32146, 32768},
                                         Gpu{1, QStringLiteral("GPU 1"), 31602, 32768}}, 100 * GIB};
        PlanRequest request;
        request.gpuIds = {0, 1};
        request.marginMib = 1536;
        request.contextSize = 1000000;
        auto &layout = request.layout;
        layout.arch = QStringLiteral("nemochonk");
        layout.hasIndexer = true;
        layout.embeddingLength = 3072;
        layout.vocabSize = 262144;
        layout.layerCount = 40;
        layout.outputBytes = 620 * MIB;
        layout.indexerCacheBytesPerToken = 256;
        layout.recurrentStateBytes = 1775616;
        for (int i = 0; i < 40; ++i) {
            layout.denseBytes.append(43 * MIB);
            layout.expertBytes.append(i % 20 < 14 ? 1524 * MIB : 0);
            layout.kvBytesPerToken.append(i % 5 == 0 ? 1024 : 0);
        }
        // Lower bounds from actual CUDA allocations with the app's -ot split.
        QVERIFY(BufferModel::computeBufferBytes(layout, 512, false, 1000000) >= 5903 * MIB);
        QVERIFY(BufferModel::computeBufferBytes(layout, 128, false, 1000000) >= 1822 * MIB);
        const auto result = PlacementPlanner::plan(request, hardware);
        QVERIFY(result.ok());
        QCOMPARE(result.value().microBatch, 128);
        QVERIFY(result.value().cpuExpertLayers.isEmpty());
        request.microBatch = 512;
        const auto manual = PlacementPlanner::plan(request, hardware);
        QVERIFY(manual.ok());
        QCOMPARE(manual.value().microBatch, 512);
        QVERIFY(!manual.value().cpuExpertLayers.isEmpty());
        request.microBatch.reset();
        request.contextSize = 32768;
        QCOMPARE(PlacementPlanner::plan(request, hardware).value().microBatch, 2048);
        request.contextSize = 1000000;
        request.gpuIds = {0};
        request.reserveLastBytes = 8 * GIB;
        request.smallBatchReserveBytes = 6 * GIB;
        request.nemoSmallBatchReserveBytes = 2 * GIB;
        const auto retry = PlacementPlanner::plan(request, hardware);
        QVERIFY(retry.ok());
        QCOMPARE(retry.value().reserveLastBytes, 2 * GIB);
    }

    void expertBudgetControlsPlacementAndPreview() {
        using namespace constants;
        const HardwareSnapshot hardware{{Gpu{0, QStringLiteral("Test GPU"), 3072, 8192}}, 64 * GIB};
        PlanRequest request;
        request.gpuIds = {0};
        request.microBatch = 128;
        request.layout.layerCount = 2;
        request.layout.expertBytes = {2 * GIB, 2 * GIB};
        request.layout.denseBytes = {0, 0};
        request.layout.kvBytesPerToken = {0, 0};
        request.layout.cpuGlobalBytes = 256 * MIB;
        request.ramOffload = false;
        QVERIFY(!PlacementPlanner::plan(request, hardware).ok());
        request.ramOffload = true;
        request.ramBudgetMib = 2048;
        QVERIFY(!PlacementPlanner::plan(request, hardware).value().useMmap);
        request.ramBudgetMib = 1024;
        request.allowSsd = false;
        QVERIFY(!PlacementPlanner::plan(request, hardware).ok());
        request.allowSsd = true;
        request.directCacheMib = 256;
        const auto result = PlacementPlanner::plan(request, hardware);
        QVERIFY(result.ok());
        QVERIFY(result.value().useMmap);
        const auto tiers = PlanTiers::tiers({&request.layout, &result.value(), hardware.gpus, 0, 0, hardware.freeRamBytes});
        QCOMPARE(tiers.size(), 3);
        QCOMPARE(tiers[1].toMap().value(QStringLiteral("usedBytes")).toLongLong(), GIB + 256 * MIB);
        QCOMPARE(tiers[2].toMap().value(QStringLiteral("usedBytes")).toLongLong(), GIB);
        // 64 of 512 experts active: one token reads 256 MiB of the host layer, so a 256 MiB
        // cache holds under four tokens' worth and the whole layer's VRAM joins the cache.
        request.layout.expertCount = 512;
        request.layout.expertUsedCount = 64;
        const auto cached = PlacementPlanner::plan(request, hardware);
        QVERIFY(cached.ok());
        QVERIFY(cached.value().gpuExpertLayers.first().isEmpty());
        QCOMPARE(cached.value().cpuExpertLayers, (QVector<int>{0, 1}));
        QVERIFY(cached.value().directCacheMib > 2048);
        QVERIFY(cached.value().args.contains(QStringLiteral("ffn_.*exps=CPU")));
        request.layout.expertCount = 0;
        request.layout.expertUsedCount = 0;
        request.ramBudgetMib = 0;
        QCOMPARE(PlacementPlanner::plan(request, hardware).value().ramBudgetMib, 0);
        request.layout.expertBytes = {MIB, MIB};
        request.ramOffload = false;
        const auto fits = PlacementPlanner::plan(request, hardware);
        QVERIFY(fits.ok());
        QVERIFY(fits.value().cpuExpertLayers.isEmpty());
        QVERIFY(!fits.value().useMmap);
    }

    void plansTheModelWithItsSavedParameters() {
        World world;
        QSignalSpy planned(world.runner.get(), &PlannerRunner::planChanged);
        world.runner->setModelPath(world.model);
        QVERIFY(planned.wait(5000));
        QVERIFY2(world.runner->errorText().isEmpty(), qPrintable(world.runner->errorText()));
        QCOMPARE(world.runner->summary(), QStringLiteral("4 layers: 4 on GPU0"));
        QVERIFY(world.runner->reportLines().first().startsWith(QStringLiteral("Model: testmoe, 4 layers, 8 experts")));
        const QVariantList tiers = world.runner->tiers();
        QCOMPARE(tiers.size(), 2);
        QCOMPARE(tiers[0].toMap().value(QStringLiteral("label")).toString(), QStringLiteral("GPU0"));
        QCOMPARE(tiers[0].toMap().value(QStringLiteral("capacityBytes")).toDouble(), 8192.0 * 1024 * 1024);
        QVERIFY(tiers[0].toMap().value(QStringLiteral("usedBytes")).toDouble() > 0);
        QCOMPARE(tiers[1].toMap().value(QStringLiteral("label")).toString(), QStringLiteral("RAM"));
        const QVariantMap info = world.runner->modelInfo();
        QCOMPARE(info.value(QStringLiteral("type")).toString(), QStringLiteral("testmoe"));
        QCOMPARE(info.value(QStringLiteral("layers")).toInt(), 4);
        QCOMPARE(info.value(QStringLiteral("files")).toInt(), 1);
        QVERIFY(!world.runner->isPlanning());
    }

    void editsAreDebouncedIntoOnePlan() {
        World world;
        QSignalSpy planned(world.runner.get(), &PlannerRunner::planChanged);
        world.runner->setModelPath(world.model);
        QVERIFY(planned.wait(5000));
        planned.clear();
        world.runner->setParameter(QStringLiteral("ctx"), QStringLiteral("8192"));
        world.runner->setParameter(QStringLiteral("ctx"), QStringLiteral("16384"));
        world.runner->setParameter(QStringLiteral("margin"), QStringLiteral("512"));
        QVERIFY(world.runner->isDirty());
        QVERIFY(planned.wait(5000));
        QTest::qWait(PlannerRunner::DEBOUNCE_MS + 200);
        QCOMPARE(planned.count(), 1);
        QVERIFY(world.runner->reportLines().join(u'\n').contains(QStringLiteral("CUDA0 Test GPU")));
    }

    void badValuesAreReportedInWords() {
        World world;
        QSignalSpy planned(world.runner.get(), &PlannerRunner::planChanged);
        world.runner->setModelPath(world.model);
        QVERIFY(planned.wait(5000));
        world.runner->setParameter(QStringLiteral("gpus"), QStringLiteral("7"));
        QVERIFY(planned.wait(5000));
        QCOMPARE(world.runner->errorText(), QStringLiteral("GPU id(s) [7] not found; nvidia-smi reports [0]"));
        QVERIFY(world.runner->tiers().isEmpty());
        world.runner->setParameter(QStringLiteral("ctx"), QStringLiteral("lots"));
        QVERIFY(planned.wait(5000));
        QVERIFY(world.runner->errorText().startsWith(QStringLiteral("GPU IDs, context size")));
    }

    void waitsForTheFirstHardwareReading() {
        World world;
        world.hardware.reset();
        QSignalSpy planned(world.runner.get(), &PlannerRunner::planChanged);
        world.runner->setModelPath(world.model);
        QVERIFY(!planned.wait(PlannerRunner::DEBOUNCE_MS + 300));
        world.hardware = HardwareSnapshot{{Gpu{0, QStringLiteral("Test GPU"), 8192, 16384}}, std::nullopt};
        world.runner->onHardwareChanged();
        QVERIFY(planned.wait(5000));
        QVERIFY(world.runner->errorText().isEmpty());
    }

    void saveWritesTheConfigAndResetRestoresDefaults() {
        World world;
        world.runner->setModelPath(world.model);
        world.runner->setParameter(QStringLiteral("ctx"), QStringLiteral("8192"));
        world.runner->setParameter(QStringLiteral("ram_gb"), QStringLiteral("6.5"));
        world.runner->setParameter(QStringLiteral("ram_offload"), false);
        QVERIFY(world.runner->save());
        QCOMPARE(world.configs->load(world.model).value(QStringLiteral("ram_gb")).toString(), QStringLiteral("6.5"));
        QVERIFY(!world.configs->load(world.model).value(QStringLiteral("ram_offload")).toBool());
        QVERIFY(!world.runner->isDirty());
        QCOMPARE(world.configs->load(world.model).value(QStringLiteral("ctx")).toString(), QStringLiteral("8192"));
        world.runner->resetToDefaults();
        QCOMPARE(world.runner->parameters().value(QStringLiteral("ctx")).toString(), QStringLiteral("32768"));
        QVERIFY(world.runner->isDirty());
    }

    void discardReturnsToTheSavedConfig() {
        World world;
        world.runner->setModelPath(world.model);
        world.runner->setParameter(QStringLiteral("ctx"), QStringLiteral("8192"));
        QVERIFY(world.runner->isDirty());
        world.runner->discard();
        QVERIFY(!world.runner->isDirty());
        QCOMPARE(world.runner->parameters().value(QStringLiteral("ctx")).toString(), QStringLiteral("32768"));
    }

    void runValuesLayTheModelHeadroomOverTheAppWideOne() {
        World world;
        world.settings->setGpuHeadroom(QStringLiteral("0:2,1:2"));
        QVariantMap parameters = world.configs->defaults();
        parameters.insert(QStringLiteral("headroom"), QStringLiteral("1:5"));
        const QVariantMap values = PlannerRunner::runValues(parameters, world.model, *world.settings);
        QCOMPARE(values.value(QStringLiteral("headroom")).toString(), QStringLiteral("0:2,1:5"));
    }
};

QTEST_GUILESS_MAIN(TestPlannerRunner)
#include "test_planner_runner.moc"
