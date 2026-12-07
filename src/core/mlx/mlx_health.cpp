#include "mlx/mlx_health.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace {

constexpr int CHECKPOINT_SHARE = 10;

}  // namespace

std::optional<MlxHealth> MlxHealth::parse(const QByteArray &body) {
    const QJsonObject root = QJsonDocument::fromJson(body).object();
    if (!root.contains(QStringLiteral("model_ready"))) {
        return std::nullopt;
    }
    MlxHealth health;
    health.isReady = root.value(QStringLiteral("model_ready")).toBool();
    const QJsonObject progress = root.value(QStringLiteral("model_load_progress")).toObject();
    health.stage = progress.value(QStringLiteral("stage")).toString();
    const QString unit = health.stage == QLatin1String("loading_checkpoint") ? QStringLiteral("files")
                                                                             : QStringLiteral("layers");
    health.completed = progress.value(QStringLiteral("completed_") + unit).toInt(-1);
    health.total = progress.value(QStringLiteral("total_") + unit).toInt(-1);
    const QJsonObject failures = root.value(QStringLiteral("preload_failures")).toObject();
    const QJsonObject language = failures.value(QStringLiteral("text_generation")).toObject();
    health.failure = language.value(QStringLiteral("error")).toString();
    if (health.failure.isEmpty() && health.stage == QLatin1String("failed")) {
        health.failure = QStringLiteral("the model did not load");
    }
    return health;
}

int MlxHealth::progressPercent() const {
    if (isReady) {
        return 100;
    }
    if (total <= 0 || completed < 0) {
        return -1;
    }
    const double done = double(std::min(completed, total)) / total;
    if (stage == QLatin1String("loading_checkpoint")) {
        return int(done * CHECKPOINT_SHARE);
    }
    if (stage == QLatin1String("evaluating_layers")) {
        return std::min(99, CHECKPOINT_SHARE + int(done * (100 - CHECKPOINT_SHARE)));
    }
    return -1;
}
