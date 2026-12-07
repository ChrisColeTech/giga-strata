#include "mlx/mlx_launch.h"

#include <QtTest>

class TestMlxLaunch : public QObject {
    Q_OBJECT

private:
    static MlxLaunchRequest request() {
        MlxLaunchRequest request;
        request.python = QStringLiteral("/App/Contents/Resources/mlx-runtime/bin/python3");
        request.serveScript = QStringLiteral("/App/Contents/Resources/giga_mlx_serve.py");
        request.modelFolder = QStringLiteral("/models/Qwen2.5 0.5B");
        request.host = QStringLiteral("127.0.0.1");
        request.port = QStringLiteral("8080");
        request.contextSize = QStringLiteral("32768");
        request.prefillStep = QStringLiteral("auto");
        return request;
    }

private slots:
    void loopbackCommand() {
        const auto launch = MlxLaunch::assemble(request(), QProcessEnvironment());
        QVERIFY2(launch.ok(), qPrintable(launch.error()));
        QCOMPARE(
            launch.value().argv,
            (QStringList{QStringLiteral("/App/Contents/Resources/mlx-runtime/bin/python3"),
                         QStringLiteral("-I"), QStringLiteral("-B"), QStringLiteral("-u"),
                         QStringLiteral("/App/Contents/Resources/giga_mlx_serve.py"), QStringLiteral("--model"),
                         QStringLiteral("/models/Qwen2.5 0.5B"), QStringLiteral("--host"),
                         QStringLiteral("127.0.0.1"), QStringLiteral("--port"), QStringLiteral("8080"),
                         QStringLiteral("--max-kv-size"), QStringLiteral("32768")}));
        QCOMPARE(launch.value().logLines.size(), 1);
        QVERIFY(launch.value().logLines[0].startsWith(QStringLiteral("[LAUNCHER] Executing command: ")));
        QVERIFY(launch.value().logLines[0].contains(QStringLiteral("\"/models/Qwen2.5 0.5B\"")));
    }

    void lanKvBitsPrefillAndExtra() {
        MlxLaunchRequest lan = request();
        lan.host = QStringLiteral("0.0.0.0");
        lan.contextSize = QString();
        lan.kvBits = QStringLiteral("8");
        lan.prefillStep = QStringLiteral("1024");
        lan.extra = QStringLiteral("--max-tokens 4096 --enable-thinking");
        const QStringList argv = MlxLaunch::assemble(lan, QProcessEnvironment()).value().argv;
        QCOMPARE(argv.mid(7),
                 (QStringList{QStringLiteral("--host"), QStringLiteral("0.0.0.0"), QStringLiteral("--port"),
                              QStringLiteral("8080"), QStringLiteral("--kv-bits"), QStringLiteral("8"),
                              QStringLiteral("--prefill-step-size"), QStringLiteral("1024"),
                              QStringLiteral("--max-tokens"), QStringLiteral("4096"),
                              QStringLiteral("--enable-thinking")}));
    }

    void badValuesAreSentences() {
        MlxLaunchRequest bad = request();
        bad.contextSize = QStringLiteral("lots");
        QCOMPARE(MlxLaunch::assemble(bad, QProcessEnvironment()).error(),
                 QStringLiteral("Context must be a whole number above 0, not \"lots\"."));
        bad = request();
        bad.kvBits = QStringLiteral("16");
        QVERIFY(MlxLaunch::assemble(bad, QProcessEnvironment())
                    .error()
                    .startsWith(QStringLiteral("KV cache bits")));
        bad = request();
        bad.extra = QStringLiteral("\"unbalanced");
        QVERIFY(!MlxLaunch::assemble(bad, QProcessEnvironment()).ok());
    }

    void environmentIsOfflineAndClean() {
        QProcessEnvironment system;
        system.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin"));
        system.insert(QStringLiteral("PYTHONPATH"), QStringLiteral("/somewhere"));
        system.insert(QStringLiteral("VIRTUAL_ENV"), QStringLiteral("/venv"));
        const QProcessEnvironment environment = MlxLaunch::environment(system);
        QCOMPARE(environment.value(QStringLiteral("HF_HUB_OFFLINE")), QStringLiteral("1"));
        QCOMPARE(environment.value(QStringLiteral("PATH")), QStringLiteral("/usr/bin"));
        QVERIFY(!environment.contains(QStringLiteral("PYTHONPATH")));
        QVERIFY(!environment.contains(QStringLiteral("VIRTUAL_ENV")));
    }
};

QTEST_GUILESS_MAIN(TestMlxLaunch)
#include "test_mlx_launch.moc"
