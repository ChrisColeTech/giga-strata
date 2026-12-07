#pragma once

#include <QByteArray>
#include <QString>

#include <optional>

// One reading of mlx-vlm's GET /health (MLX plan section 4): readiness comes from here, not from
// a log line. While the model loads, model_load_progress counts checkpoint files, then layers.
struct MlxHealth {
    bool isReady = false;
    QString stage;       // "starting", "loading_checkpoint", "evaluating_layers", "ready", "failed"
    int completed = -1;  // files or layers done in the current stage
    int total = -1;
    QString failure;  // preload_failures' error for the language model, empty while fine

    // nullopt when the body is not the health JSON (e.g. another server answers on the port).
    static std::optional<MlxHealth> parse(const QByteArray &body);

    // Load progress for the status pill, -1 when unknown. Reading the checkpoint is the first
    // tenth; evaluating layers (where the time goes) is the rest.
    int progressPercent() const;
};
