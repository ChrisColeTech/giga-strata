#include "mlx_model_scanner.h"

#include "common/path_key.h"
#include "gguf/model_source.h"
#include "mlx/mlx_model_reader.h"
#include "mlx/mlx_support.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSet>

#include <algorithm>

namespace {

bool isHidden(const QString &root, const QString &folder) {
    const QStringList parts = QDir(root).relativeFilePath(folder).split(u'/', Qt::SkipEmptyParts);
    return std::any_of(parts.cbegin(), parts.cend(), [](const QString &part) { return part.startsWith(u'.'); });
}

// Folders holding a config.json, once each across overlapping roots.
QStringList candidateFolders(const ModelSource &source, const QStringList &roots) {
    QStringList folders;
    QSet<QString> seen;
    for (const QString &root : roots) {
        for (const QString &config : source.listFiles(root, QStringLiteral("config.json"), true)) {
            const QString folder = QDir::toNativeSeparators(QFileInfo(config).absolutePath());
            const QString key = path_key::of(folder);
            if (!seen.contains(key) && !isHidden(root, folder)) {
                seen.insert(key);
                folders.append(folder);
            }
        }
    }
    return folders;
}

ModelEntry entryFor(const QString &folder, const MlxModelInfo &info, const MlxCatalog &catalog) {
    ModelEntry entry;
    entry.name = QFileInfo(folder).fileName();
    entry.path = folder;
    entry.type = info.modelType;
    entry.quant = info.quant;
    entry.sizeBytes = info.weightBytes;
    entry.experts = info.experts;
    entry.files = info.files;
    entry.modified = QDateTime::fromMSecsSinceEpoch(info.firstWeightsModifiedNs / 1000000);
    entry.hasProjector = info.hasVision;
    entry.engine = QStringLiteral("MLX");
    entry.unsupportedReason = catalog.support ? catalog.support->reasonFor(info) : catalog.missingReason;
    return entry;
}

}  // namespace

QVector<ModelEntry> MlxModelScanner::scan(const ModelSource &source, const QStringList &folders,
                                          const MlxCatalog &catalog) {
    QVector<ModelEntry> entries;
    if (!catalog.isEnabled) {
        return entries;
    }
    for (const QString &folder : candidateFolders(source, folders)) {
        if (!MlxModelReader::isMlxFolder(source, folder)) {
            continue;
        }
        const auto info = MlxModelReader::read(source, folder);
        if (info.ok()) {
            entries.append(entryFor(folder, info.value(), catalog));
        }
    }
    return entries;
}
