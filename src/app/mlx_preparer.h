#pragma once

#include "common/result.h"
#include "launch/launch_assembler.h"

#include <QString>
#include <QVariantMap>

class MlxRuntime;

// The MLX counterpart of LaunchPreparer (docs/08 sections 4 and 5): a model's run values
// (PlannerRunner::runValues) mapped onto mlx_vlm.server's options. No planning: MLX loads the
// whole model into unified memory.
class MlxPreparer {
public:
    // ctx -> --max-kv-size, kv_bits -> --kv-bits, ubatch -> --prefill-step-size, extra verbatim.
    static Result<AssembledLaunch> prepare(const MlxRuntime &runtime, const QString &python,
                                           const QVariantMap &values);

    // Where the app asks for readiness: the engine always answers on this Mac's loopback.
    static QString healthUrl(const QVariantMap &values);
};
