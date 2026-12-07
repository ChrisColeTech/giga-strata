#include "launch/server_exit.h"

#include "common/constants.h"

namespace {

constexpr quint32 EXIT_CODE_ACCESS_VIOLATION = 0xC0000005;
constexpr quint32 FIRST_NTSTATUS_ERROR = 0xC0000000;

QString codeText(quint32 exitCode) {
    // NTSTATUS crash codes read better in hex, the way Windows documents them.
    if (exitCode >= FIRST_NTSTATUS_ERROR) {
        return QStringLiteral("0x") + QString::number(exitCode, 16).toUpper().rightJustified(8, u'0');
    }
    return QString::number(exitCode);
}

#ifdef Q_OS_UNIX
// The dynamic loader aborts the server before main when a library is missing: dyld says
// "Library not loaded: @rpath/libfoo.dylib", glibc's ld.so "error while loading shared
// libraries: libcublas.so.13" and exits 127. ServerExit turns either into one sentence.
constexpr quint32 EXIT_CODE_LOADER_FAILED = 127;

bool mentionsMissingLibrary(const LogSummary &summary) {
    for (const QString &text : {summary.loadError, summary.startupError, summary.lastErrorLine}) {
        if (text.contains(QStringLiteral("Library not loaded"), Qt::CaseInsensitive)
            || text.contains(QStringLiteral("dyld:"), Qt::CaseInsensitive)
            || text.contains(QStringLiteral("error while loading shared libraries"), Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

QString missingLibrarySentence() {
#ifdef Q_OS_MACOS
    return QStringLiteral("The server could not start: a shared library it needs is missing. "
                          "Rebuild the server or check its dylib search paths.");
#else
    return QStringLiteral("The server could not start: a shared library it needs is missing (e.g. the CUDA "
                          "runtime). Install the NVIDIA driver, or put the folder with libcudart.so on "
                          "LD_LIBRARY_PATH.");
#endif
}
#endif

} // namespace

ServerOutcome ServerExit::interpret(quint32 exitCode, bool wasStopRequested, const LogSummary &summary, bool isCrash) {
#ifdef Q_OS_WIN
    // isCrash is only set where QProcess reports a signal death (Unix); Windows uses NTSTATUS.
    Q_UNUSED(isCrash);
#endif
    if (exitCode == constants::EXIT_CODE_DLL_NOT_FOUND) {
        return {true, missingDllHint()};
    }
    if (wasStopRequested) {
        return {false, QStringLiteral("Server stopped.")};
    }
#ifdef Q_OS_UNIX
    if (mentionsMissingLibrary(summary) || (exitCode == EXIT_CODE_LOADER_FAILED && !summary.hasStartedLoading)) {
        return {true, missingLibrarySentence()};
    }
#endif
    if (!summary.loadError.isEmpty() || !summary.startupError.isEmpty()) {
        const QString reason = summary.loadError.isEmpty() ? summary.startupError : summary.loadError;
        return {true, QStringLiteral("The server could not load the model: %1").arg(reason)};
    }
    if (!summary.argumentError.isEmpty()) {
        return {true, QStringLiteral("The server rejected its arguments: %1").arg(summary.argumentError)};
    }
    const bool isLoading = summary.hasStartedLoading && !summary.isListening;
    if (exitCode == EXIT_CODE_ACCESS_VIOLATION) {
        return {true, isLoading ? QStringLiteral("The server crashed while loading the model (access violation, "
                                                 "0xC0000005). This build probably cannot load this file.")
                                : QStringLiteral("The server crashed (access violation, 0xC0000005).")};
    }
#ifdef Q_OS_UNIX
    if (isCrash) {
        // A Unix signal death (SIGSEGV/SIGABRT): QProcess::exitCode() is the signal number.
        return {true, isLoading ? QStringLiteral("The server crashed while loading the model (signal %1). "
                                                 "This build probably cannot load this file.")
                                      .arg(exitCode)
                                : QStringLiteral("The server crashed (signal %1).").arg(exitCode)};
    }
#endif
    if (exitCode == 0) {
        return {false, QStringLiteral("Server exited.")};
    }
    if (summary.isListening) {
        return {true, QStringLiteral("The server stopped unexpectedly (exit code %1).").arg(codeText(exitCode))};
    }
    return {true, QStringLiteral("The server exited with code %1 before it was ready.").arg(codeText(exitCode))};
}

QStringList ServerExit::launcherLines(quint32 exitCode) {
    QStringList lines{QStringLiteral("\n[LAUNCHER] Server exited with code %1\n").arg(exitCode)};
    if (exitCode == constants::EXIT_CODE_DLL_NOT_FOUND) {
        lines.append(QStringLiteral("[LAUNCHER] ") + missingDllHint() + u'\n');
    }
    return lines;
}

QString ServerExit::missingDllHint() {
    // Kept byte-identical to the Python reference for golden parity (mac plan section 10.4); on
    // macOS and Linux a real missing library is reported through mentionsMissingLibrary() instead.
    return QStringLiteral("Windows could not find a DLL the server needs (e.g. the CUDA runtime). Put the folder with "
                          "cudart64_*.dll on PATH or next to llama-server.exe.");
}
