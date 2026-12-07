#include "mlx/mlx_exit.h"

#include <QDir>

namespace {

constexpr quint32 SIGNAL_KILL = 9;

}  // namespace

ServerOutcome MlxExit::interpret(quint32 exitCode, bool wasStopRequested, const LogSummary &summary,
                                 bool isCrash) {
    if (wasStopRequested) {
        return {false, QStringLiteral("Server stopped.")};
    }
    if (!summary.loadError.isEmpty()) {
        return {true, QStringLiteral("The MLX engine could not load the model: %1").arg(summary.loadError)};
    }
    if (isCrash && exitCode == SIGNAL_KILL) {
        return {true, QStringLiteral(
                          "The MLX engine was killed (signal 9). macOS ends processes this way when memory "
                          "runs out; the model may be too large for this Mac.")};
    }
    if (isCrash) {
        return {true, QStringLiteral("The MLX engine crashed (signal %1).").arg(exitCode)};
    }
    if (exitCode == 0) {
        return {false, QStringLiteral("Server exited.")};
    }
    if (!summary.lastErrorLine.isEmpty()) {
        return {true, QStringLiteral("The MLX engine stopped: %1").arg(summary.lastErrorLine.trimmed())};
    }
    if (summary.isListening) {
        return {true, QStringLiteral("The MLX engine stopped unexpectedly (exit code %1).").arg(exitCode)};
    }
    return {true, QStringLiteral("The MLX engine exited with code %1 before it was ready.").arg(exitCode)};
}

QString MlxExit::missingRuntime(const QString &python, bool isOverride) {
    if (isOverride) {
        return QStringLiteral("The MLX Python was not found at %1. Choose another in Settings > Server.")
            .arg(QDir::toNativeSeparators(python));
    }
    return QStringLiteral(
        "The MLX engine is missing from this app; rebuild with scripts/build-mlx-runtime.sh, or "
        "choose an MLX Python in Settings > Server.");
}
