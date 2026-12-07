#include "model_files.h"

#include "gguf/local_model_source.h"
#include "gguf/shard_finder.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace {

QString translated(const char *text) {
    return QCoreApplication::translate("ModelLibrary", text);
}

}  // namespace

Result<void> ModelFiles::remove(const QString &path) {
    if (QFileInfo(path).isDir()) {
        if (!QFile::moveToTrash(path)) {
            return Result<void>::failure(
                translated("Could not move %1 to the Trash. Stop the server if it is using "
                           "this model, then try again.")
                    .arg(QDir::toNativeSeparators(path)));
        }
        return Result<void>::success();
    }
    const auto shards = ShardFinder::shardPaths(LocalModelSource(), path);
    const QStringList files = shards.ok() ? shards.value() : QStringList{path};
    for (const QString &file : files) {
        if (QFile::exists(file) && !QFile::remove(file)) {
            return Result<void>::failure(
                translated("Could not delete %1. Stop the server if it is using this model, "
                           "then try again.")
                    .arg(QDir::toNativeSeparators(file)));
        }
    }
    return Result<void>::success();
}
