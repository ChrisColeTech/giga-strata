#include "launch_controller.h"
#include "log_model.h"
#include "mlx_runtime.h"
#include "model_config_store.h"
#include "server_build.h"
#include "settings_store.h"

#include "fake_mlx_runtime.h"
#include "mlx_folder.h"

#include "gguf/shard_cache.h"
#include "launch/free_port.h"
#include "launch/local_server_environment.h"

#include <QCoreApplication>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

// An MLX Serve (docs/08 sections 4 and 8) against tests/tools/fake_mlx_server, which stands in
// for the runtime's Python: mlx-vlm's startup lines and a /health that loads, then is ready (or
// reports a failed preload). macOS only: elsewhere a folder is never served as MLX.
class TestMlxLaunchController : public QObject {
    Q_OBJECT

private:
    struct World {
        QTemporaryDir folder;
        LocalServerEnvironment environment;
        ServerBuild build{environment, QStringLiteral("/no-such-dir/llama-server")};
        ShardCache shards;
        LogModel log{nullptr};
        std::unique_ptr<MlxRuntime> runtime;
        std::unique_ptr<SettingsStore> settings;
        std::unique_ptr<ModelConfigStore> configs;
        std::unique_ptr<LaunchController> launcher;
        QString model;
        QString port;

        explicit World(bool hasRuntime = true) {
            model = MlxFolder::write(folder.filePath(QStringLiteral("models/Qwen2.5-0.5B-Instruct-MLX-4bit")),
                                     MlxFolder::denseQuantized(), {4096});
            const QString root = folder.filePath(QStringLiteral("mlx-runtime"));
            const QString python = hasRuntime
                                       ? FakeMlxRuntime::write(root, QCoreApplication::applicationDirPath() +
                                                                         QStringLiteral("/fake_mlx_server"))
                                       : root + QStringLiteral("/bin/python3");
            runtime = std::make_unique<MlxRuntime>(python, FakeMlxRuntime::script(root));
            port = QString::number(FreePort::pick().value());
            settings =
                std::make_unique<SettingsStore>(folder.filePath(QStringLiteral("launcher_settings.json")));
            settings->setServeOnLan(false);
            settings->setPort(port);
            configs = std::make_unique<ModelConfigStore>(folder.filePath(QStringLiteral("configs")),
                                                         [] { return QVector<int>{0}; });
            const PlanningContext context{&build,
                                          &shards,
                                          folder.filePath(QStringLiteral("models")),
                                          folder.filePath(QStringLiteral("moe_usage")),
                                          folder.filePath(QStringLiteral("moe_usage/hot")),
                                          runtime.get()};
            launcher = std::make_unique<LaunchController>(
                *configs, *settings, context, [] { return HardwareSnapshot(); }, log,
                folder.filePath(QStringLiteral("logs")));
        }

        bool waitFor(LaunchController::State state) {
            QSignalSpy changed(launcher.get(), &LaunchController::stateChanged);
            while (launcher->state() != state) {
                if (!changed.wait(15000)) {
                    return false;
                }
            }
            return true;
        }
    };

private slots:
    void init() {
#ifndef Q_OS_MACOS
        QSKIP("MLX models are served on macOS only");
#else
        // In #else: MSVC treats code after QSKIP's return as unreachable (C4702, an error here).
        qunsetenv("GIGA_STRATA_FAKE_MLX_MODE");
        qunsetenv("GIGA_STRATA_FAKE_ARGS");
#endif
    }

    void servesWithLoadProgressSpeedAndStops() {
        World world;
        const QString argsFile = world.folder.filePath(QStringLiteral("args.txt"));
        qputenv("GIGA_STRATA_FAKE_ARGS", argsFile.toLocal8Bit());
        QSignalSpy states(world.launcher.get(), &LaunchController::stateChanged);
        QList<int> progress;
        connect(world.launcher.get(), &LaunchController::stateChanged, this,
                [&] { progress.append(world.launcher->loadProgress()); });
        world.launcher->serve(world.model);
        QCOMPARE(world.launcher->state(), LaunchController::State::Starting);
        QVERIFY(world.waitFor(LaunchController::State::Serving));
        QVERIFY2(std::any_of(progress.cbegin(), progress.cend(), [](int percent) { return percent > 10; }),
                 "the layer count reached the pill");
        QCOMPARE(world.launcher->url(), QStringLiteral("http://127.0.0.1:") + world.port);
        QCOMPARE(world.launcher->modelName(), QStringLiteral("Qwen2.5-0.5B-Instruct-MLX-4bit"));
        QTRY_COMPARE_WITH_TIMEOUT(world.launcher->generationTokensPerSecond(), 48.4, 5000);
        QCOMPARE(world.launcher->promptTokensPerSecond(), 45.8);
        QFile args(argsFile);
        QVERIFY(args.open(QIODevice::ReadOnly));
        const QString commandLine = QString::fromUtf8(args.readAll());
        QVERIFY2(commandLine.endsWith(
                     QStringLiteral(" -I -B -u %1 --model %2 --host 127.0.0.1 --port %3 --max-kv-size 32768")
                         .arg(FakeMlxRuntime::script(world.folder.filePath(QStringLiteral("mlx-runtime"))),
                              world.model, world.port)),
                 qPrintable(commandLine));
        const QString logText = world.log.visibleText().join(u'\n');
        QVERIFY(logText.contains(QStringLiteral("[LAUNCHER] Executing command: ")));
        QVERIFY(logText.contains(QStringLiteral("Uvicorn running on")));
        world.launcher->stop();
        QVERIFY(world.waitFor(LaunchController::State::Stopped));
        QVERIFY(world.launcher->failureReason().isEmpty());
    }

    void failedPreloadStopsTheEngine() {
        World world;
        qputenv("GIGA_STRATA_FAKE_MLX_MODE", "fail");
        world.launcher->serve(world.model);
        QVERIFY(world.waitFor(LaunchController::State::Failed));
        QCOMPARE(world.launcher->failureReason(),
                 QStringLiteral("The MLX engine could not load the model: Failed to "
                                "load model: Model type nosuch not supported."));
    }

    void missingRuntimeFailsInWords() {
        World world(false);
        world.launcher->serve(world.model);
        QCOMPARE(world.launcher->state(), LaunchController::State::Failed);
        QVERIFY2(world.launcher->failureReason().contains(QStringLiteral("scripts/build-mlx-runtime.sh")),
                 qPrintable(world.launcher->failureReason()));
        world.settings->setMlxPython(QStringLiteral("/no-such-venv/bin/python3"));
        world.launcher->serve(world.model);
        QCOMPARE(world.launcher->failureReason(),
                 QStringLiteral("The MLX Python was not found at /no-such-venv/bin/python3. Choose another in "
                                "Settings > Server."));
    }
};

QTEST_GUILESS_MAIN(TestMlxLaunchController)
#include "test_mlx_launch_controller.moc"
