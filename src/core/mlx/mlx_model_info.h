#pragma once

#include <QString>

// What an MLX model folder's config.json and file sizes say, without importing MLX (MLX plan
// section 3): the Models table row fields, what MlxSupport needs to decide whether the bundled
// mlx-vlm can run it, and the KV cache shape the fit check (section 5) estimates from.
struct MlxModelInfo {
    QString modelType;       // config.json "model_type" (or "speculators_model_type") as written
    QString quant;           // "MLX 4-bit", "MLX 4/8-bit", "MLX MXFP4", or the dtype ("BF16")
    qint64 weightBytes = 0;  // every *.safetensors in the folder
    int files = 0;           // *.safetensors count
    qint64 firstWeightsModifiedNs = 0;
    int experts = 0;             // routed experts, 0 for dense
    bool hasVision = false;      // a vision_config: mlx-vlm loads the vision tower with the model
    bool hasCustomCode = false;  // a "model_file" entry: needs --trust-remote-code (not offered)
    int kvLayers = 0;            // layers that keep a KV cache (full or sliding attention)
    int kvHeads = 0;
    int headDim = 0;
};
