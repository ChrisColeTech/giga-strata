#pragma once

#include "model_entry.h"

#include <QString>
#include <QStringList>
#include <QVector>

class MlxSupport;
class ModelSource;

// What the scan knows about the MLX engine: its architecture table, or why there is none.
struct MlxCatalog {
    bool isEnabled = false;  // macOS only; elsewhere MLX folders are skipped entirely
    const MlxSupport *support = nullptr;
    QString missingReason;  // the reason every MLX row gets when there is no table
};

// The MLX half of the library scan (docs/08 section 3): every folder under `folders` with a
// config.json and *.safetensors that MlxModelReader calls MLX becomes one row. Hidden folders
// (.cache/huggingface working copies) are skipped. Architectures the engine cannot run stay
// listed, with the reason, so a model never silently disappears.
class MlxModelScanner {
public:
    static QVector<ModelEntry> scan(const ModelSource &source, const QStringList &folders,
                                    const MlxCatalog &catalog);
};
