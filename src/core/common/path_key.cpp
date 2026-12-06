#include "common/path_key.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace {

QString absoluteNative(const QString &path) {
    return QDir::toNativeSeparators(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
}

} // namespace

QString path_key::of(const QString &path) {
    return absoluteNative(path).toLower();
}

QString path_key::parentDirectory(const QString &path) {
    const QString absolute = absoluteNative(path);
    // Both separators: the fixtures carry Windows paths, macOS uses '/'.
    const qsizetype cut = std::max(absolute.lastIndexOf(u'\\'), absolute.lastIndexOf(u'/'));
    // "N:\file" keeps its root separator, like Python's dirname.
    return cut <= 2 ? absolute.left(cut + 1) : absolute.left(cut);
}

QString path_key::join(const QString &directory, const QString &name) {
    if (directory.isEmpty() || directory.endsWith(u'\\') || directory.endsWith(u'/')) {
        return directory + name;
    }
    // QDir::separator() is '\' on Windows and '/' on macOS; a hardcoded '\' is not a separator
    // on macOS, so native is required for the hot-cache and usage paths to resolve.
    return directory + QDir::separator() + name;
}
