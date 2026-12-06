#include "common/path_key.h"

#include <QtTest>

class TestPathKey : public QObject {
    Q_OBJECT

private slots:
#ifdef Q_OS_WIN
    void keyIsLowercaseNativeAndCollapsed() {
        QCOMPARE(path_key::of(QStringLiteral("N:/Models/GLM/../GLM/A.GGUF")), QStringLiteral("n:\\models\\glm\\a.gguf"));
    }

    void parentDirectoryMatchesPythonDirname() {
        QCOMPARE(path_key::parentDirectory(QStringLiteral("N:\\Models\\m.gguf")), QStringLiteral("N:\\Models"));
        QCOMPARE(path_key::parentDirectory(QStringLiteral("N:\\m.gguf")), QStringLiteral("N:\\"));
    }

    void joinAddsOneSeparator() {
        QCOMPARE(path_key::join(QStringLiteral("N:\\a"), QStringLiteral("models")), QStringLiteral("N:\\a\\models"));
        QCOMPARE(path_key::join(QStringLiteral("N:\\"), QStringLiteral("models")), QStringLiteral("N:\\models"));
    }
#else
    // macOS: '/' is native and '\' is not a separator (QDir::toNativeSeparators is a no-op).
    void keyIsLowercaseAndCollapsed() {
        QCOMPARE(path_key::of(QStringLiteral("/Models/GLM/../GLM/A.GGUF")), QStringLiteral("/models/glm/a.gguf"));
    }

    void parentDirectoryMatchesPythonDirname() {
        QCOMPARE(path_key::parentDirectory(QStringLiteral("/Models/m.gguf")), QStringLiteral("/Models"));
        QCOMPARE(path_key::parentDirectory(QStringLiteral("/m.gguf")), QStringLiteral("/"));
    }

    void joinAddsOneSeparator() {
        QCOMPARE(path_key::join(QStringLiteral("/a"), QStringLiteral("models")), QStringLiteral("/a/models"));
        QCOMPARE(path_key::join(QStringLiteral("/"), QStringLiteral("models")), QStringLiteral("/models"));
    }
#endif
};

QTEST_APPLESS_MAIN(TestPathKey)
#include "test_path_key.moc"
