#include "common/paths.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class TestPaths : public QObject {
    Q_OBJECT

private slots:
    void layoutMatchesPythonLauncher() {
#ifdef Q_OS_WIN
        const Paths paths(QStringLiteral("D:/Projects/giga-strata"));
        QCOMPARE(paths.projectRoot(), QStringLiteral("D:\\Projects\\giga-strata"));
        QCOMPARE(paths.settingsFile(), QStringLiteral("D:\\Projects\\giga-strata\\launcher_settings.json"));
        QCOMPARE(paths.usageDirectory(), QStringLiteral("D:\\Projects\\giga-strata\\moe_usage"));
        QCOMPARE(paths.hotDirectory(), QStringLiteral("D:\\Projects\\giga-strata\\moe_usage\\hot"));
        QCOMPARE(paths.modelsDirectory(), QStringLiteral("D:\\Projects\\giga-strata\\models"));
        QCOMPARE(paths.runLogDirectory(), QStringLiteral("D:\\Projects\\giga-strata\\logs"));
#else
        const Paths paths(QStringLiteral("/Projects/giga-strata"));
        QCOMPARE(paths.projectRoot(), QStringLiteral("/Projects/giga-strata"));
        QCOMPARE(paths.settingsFile(), QStringLiteral("/Projects/giga-strata/launcher_settings.json"));
        QCOMPARE(paths.usageDirectory(), QStringLiteral("/Projects/giga-strata/moe_usage"));
        QCOMPARE(paths.hotDirectory(), QStringLiteral("/Projects/giga-strata/moe_usage/hot"));
        QCOMPARE(paths.modelsDirectory(), QStringLiteral("/Projects/giga-strata/models"));
        QCOMPARE(paths.runLogDirectory(), QStringLiteral("/Projects/giga-strata/logs"));
#endif
    }

    void dataRootLayoutIsSelfContained() {
        // mac plan section 6: a shipped .app keeps everything under one writable data root and
        // its run logs under a separate log root.
        const Paths paths = Paths::forDataRoot(QStringLiteral("/Users/me/Library/Application Support/giga-strata"),
                                               QStringLiteral("/Users/me/Library/Logs/giga-strata"));
        QCOMPARE(paths.usageDirectory(), QDir::toNativeSeparators(QStringLiteral("/Users/me/Library/Application Support/giga-strata/moe_usage")));
        QCOMPARE(paths.hotDirectory(), QDir::toNativeSeparators(QStringLiteral("/Users/me/Library/Application Support/giga-strata/moe_usage/hot")));
        QCOMPARE(paths.modelsDirectory(), QDir::toNativeSeparators(QStringLiteral("/Users/me/Library/Application Support/giga-strata/models")));
        QCOMPARE(paths.settingsFile(), QDir::toNativeSeparators(QStringLiteral("/Users/me/Library/Application Support/giga-strata/launcher_settings.json")));
        QCOMPARE(paths.runLogDirectory(), QDir::toNativeSeparators(QStringLiteral("/Users/me/Library/Logs/giga-strata")));
    }

    void findsRootAboveBuildFolder() {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QDir(root.path()).mkpath(QStringLiteral("src"));
        QDir(root.path()).mkpath(QStringLiteral("build/release/bin"));
        QFile marker(root.filePath(QStringLiteral("src/main.cpp")));
        QVERIFY(marker.open(QIODevice::WriteOnly));
        marker.close();

        const QString found = Paths::findProjectRoot(root.filePath(QStringLiteral("build/release/bin")));
        QCOMPARE(QDir(found).canonicalPath(), QDir(root.path()).canonicalPath());
    }

    void fallsBackToStartWithoutMarker() {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QCOMPARE(QDir(Paths::findProjectRoot(root.path())).canonicalPath(), QDir(root.path()).canonicalPath());
    }
};

QTEST_APPLESS_MAIN(TestPaths)
#include "test_paths.moc"
