#include <QByteArray>
#include <QFile>
#include <QThread>

#include <cstdio>
#include <cstring>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

// Stands in for llama-server in LaunchController tests, so no test ever loads a model or touches
// a GPU. `--help` prints every optional flag the launcher looks for. Otherwise it records its raw
// command line to GIGA_STRATA_FAKE_ARGS (if set), prints the captured log GIGA_STRATA_FAKE_LOG
// (tests/golden/fixtures/logs) line by line, then either waits to be killed
// (GIGA_STRATA_FAKE_HOLD=1) or exits with GIGA_STRATA_FAKE_EXIT (default 0).
// `--list-devices` prints one Metal-shaped device line (the macOS HardwareProbe parses it) and
// appends one byte to GIGA_STRATA_FAKE_LIST_COUNT (if set), so tests can count invocations.
namespace {

constexpr unsigned long LINE_DELAY_MS = 2;

void printHelp() {
    std::fputs("--fit --load-mode --override-tensor --lazy-mode --backend-sampling --spec-type draft-mtp,ngram-mod "
               "--moe-hot --alias --mmproj-device\n",
               stdout);
}

void recordCommandLine(int argc, char *argv[]) {
    const QByteArray path = qgetenv("GIGA_STRATA_FAKE_ARGS");
    QFile out(QString::fromLocal8Bit(path));
    if (path.isEmpty() || !out.open(QIODevice::WriteOnly)) {
        return;
    }
#ifdef Q_OS_WIN
    // Windows reads the raw command line; argc/argv are unused there.
    Q_UNUSED(argc);
    Q_UNUSED(argv);
    out.write(QString::fromWCharArray(GetCommandLineW()).toUtf8());
#else
    // POSIX passes argv as an array; join it the way the Windows command line would read.
    QByteArray line;
    for (int at = 0; at < argc; ++at) {
        if (at > 0) {
            line += ' ';
        }
        line += argv[at];
    }
    out.write(line);
#endif
}

void printLog() {
    QFile log(QString::fromLocal8Bit(qgetenv("GIGA_STRATA_FAKE_LOG")));
    if (!log.open(QIODevice::ReadOnly)) {
        return;
    }
    while (!log.atEnd()) {
        const QByteArray line = log.readLine();
        std::fwrite(line.constData(), 1, size_t(line.size()), stdout);
        std::fflush(stdout);
        QThread::msleep(LINE_DELAY_MS);
    }
}

void listDevices() {
    QFile counter(QString::fromLocal8Bit(qgetenv("GIGA_STRATA_FAKE_LIST_COUNT")));
    if (counter.fileName().size() > 0 && counter.open(QIODevice::Append)) {
        counter.write("x");
    }
    std::fputs("Available devices:\n  MTL0: Fake Apple GPU (12345 MiB, 12345 MiB free)\n", stdout);
}

} // namespace

int main(int argc, char *argv[]) {
    for (int at = 1; at < argc; ++at) {
        if (std::strcmp(argv[at], "--help") == 0) {
            printHelp();
            return 0;
        }
        if (std::strcmp(argv[at], "--list-devices") == 0) {
            listDevices();
            return 0;
        }
    }
    recordCommandLine(argc, argv);
    printLog();
    if (qgetenv("GIGA_STRATA_FAKE_HOLD") == "1") {
        for (;;) {
            QThread::sleep(1);
        }
    }
    return int(qgetenv("GIGA_STRATA_FAKE_EXIT").toUInt());
}
