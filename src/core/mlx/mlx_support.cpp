#include "mlx/mlx_support.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

Result<MlxSupport> MlxSupport::fromJson(const QByteArray &json) {
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    const QJsonArray types = root.value(QStringLiteral("model_types")).toArray();
    if (types.isEmpty()) {
        return Result<MlxSupport>::failure(
            QStringLiteral("The MLX engine's model list is empty or unreadable."));
    }
    MlxSupport support;
    support.m_version = root.value(QStringLiteral("mlx_vlm")).toString();
    for (const QJsonValue &type : types) {
        support.m_modelTypes.insert(type.toString());
    }
    const QJsonObject remapping = root.value(QStringLiteral("remapping")).toObject();
    for (auto it = remapping.begin(); it != remapping.end(); ++it) {
        support.m_remapping.insert(it.key(), it.value().toString());
    }
    return Result<MlxSupport>::success(support);
}

QString MlxSupport::resolved(const QString &modelType) const {
    const QString lowered = modelType.toLower();
    return m_remapping.value(lowered, lowered);
}

QString MlxSupport::reasonFor(const MlxModelInfo &info) const {
    if (info.hasCustomCode) {
        return QStringLiteral(
            "This model needs its own Python code (model_file in config.json), which the app does "
            "not run.");
    }
    if (info.modelType.isEmpty()) {
        return QStringLiteral("config.json does not say which architecture this is (no model_type).");
    }
    if (!m_modelTypes.contains(resolved(info.modelType))) {
        return QStringLiteral("The MLX engine (mlx-vlm %1) cannot run the %2 architecture.")
            .arg(m_version, info.modelType);
    }
    return QString();
}
