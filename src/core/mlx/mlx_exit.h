#pragma once

#include "launch/log_summary.h"
#include "launch/server_exit.h"

#include <QString>

// How an MLX run ended (MLX plan section 4), the mlx-vlm counterpart of ServerExit: a Stop
// always reads as stopped; otherwise the failed preload, a traceback's last line, or the signal
// that killed the engine (SIGKILL usually means macOS ran out of memory) becomes one sentence.
class MlxExit {
public:
    // isCrash: QProcess::CrashExit, where exitCode is the signal number.
    static ServerOutcome interpret(quint32 exitCode, bool wasStopRequested, const LogSummary &summary,
                                   bool isCrash);

    // The sentence shown when the app has no MLX runtime to start.
    static QString missingRuntime(const QString &python, bool isOverride);
};
