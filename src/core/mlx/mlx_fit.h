#pragma once

#include "mlx/mlx_model_info.h"

#include <QString>

// The MLX fit check (MLX plan section 5): MLX keeps the whole model in unified memory, so the
// question is only whether weights plus the KV cache fit the Metal working set. Advises; never
// blocks a Serve.
struct MlxFit {
    qint64 weightBytes = 0;
    qint64 kvBytes = 0;          // 2 x KV layers x KV heads x head dim x context x bytes per value
    qint64 workingSetBytes = 0;  // 0 when unknown

    // `contextTokens` 0 or less counts no KV cache; `kvBits` 0 means 16-bit values.
    static MlxFit estimate(const MlxModelInfo &info, qint64 contextTokens, double kvBits,
                           qint64 workingSetBytes);

    qint64 totalBytes() const { return weightBytes + kvBytes; }
    bool fits() const { return workingSetBytes <= 0 || totalBytes() <= workingSetBytes; }
    // "Fits: 33.1 GB of 51.8 GB" or "May not fit: 60.2 GB of 51.8 GB; macOS will swap or end the run".
    QString line() const;
};
