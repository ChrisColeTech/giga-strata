#pragma once

#include "mlx/mlx_model_info.h"

#include "common/result.h"

#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QString>

// Which architectures the MLX engine can run (MLX plan section 3), decided the way mlx-vlm
// decides before it reads any weights (mlx_vlm/utils.py get_model_type + get_model_and_args):
// lowercase the model_type, apply MODEL_REMAPPING, and look for a model package of that name.
// The table comes from `giga_mlx_serve.py --list-models`, which scripts/build-mlx-runtime.sh
// stores as mlx-runtime/mlx_models.json.
class MlxSupport {
public:
    // {"mlx_vlm": "0.8.3", "model_types": [...], "remapping": {"mistral": "llama", ...}}
    static Result<MlxSupport> fromJson(const QByteArray &json);

    // Why the engine cannot run the model, in one sentence; empty when it can.
    QString reasonFor(const MlxModelInfo &info) const;

    // The package name mlx-vlm would import for `modelType`.
    QString resolved(const QString &modelType) const;

    const QString &version() const { return m_version; }

private:
    QString m_version;
    QSet<QString> m_modelTypes;
    QHash<QString, QString> m_remapping;
};
