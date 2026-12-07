#pragma once

#include "mlx/mlx_model_info.h"

#include "common/result.h"

#include <QString>

class ModelSource;

// Reads an MLX model folder (MLX plan section 3): config.json for the architecture, quantization,
// experts, vision tower and KV shape, plus the sizes of its *.safetensors. Fails when the folder
// has no config.json or no weights, so working folders and empty downloads are never rows.
class MlxModelReader {
public:
    static Result<MlxModelInfo> read(const ModelSource &source, const QString &folder);

    // True when a folder with config.json and weights is MLX's to serve: its config declares an
    // MLX quantization, or it holds no GGUF (an unquantized Hugging Face checkpoint).
    static bool isMlxFolder(const ModelSource &source, const QString &folder);
};
