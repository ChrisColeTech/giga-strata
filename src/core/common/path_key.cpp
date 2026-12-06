#include "common/path_key.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace {

QString absoluteNative(const QString &path) {
    // A Windows drive path (N:\...) is absolute even when the host is macOS, where QFileInfo
    // would otherwise prepend the cwd. cleanPath keeps '\' on macOS, so it survives unchanged.
    const QString cleaned = QDir::cleanPath(path);
    const bool hasDrive = cleaned.size() >= 2 && cleaned.at(1) == u':';
    if (hasDrive || QDir::isAbsolutePath(cleaned)) {
        return QDir::toNativeSeparators(cleaned);
    }
    return QDir::toNativeSeparators(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
}

} // namespace

QString path_key::of(const QString &path) {
    // The reference's normcase is lowercase with backslashes; keep that on every host so cache
    // keys and de-duplication are byte-identical to the Windows recordings (mac plan 10.2).
    QString key = absoluteNative(path).toLower();
    key.replace(u'/', u'\\');
    return key;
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
    // Follow the separator the caller already uses: Windows-shaped fixture paths keep '\', a
    // native macOS directory keeps '/'. A hardcoded '\' is not a separator on macOS, so the
    // app's hot-cache and usage paths would otherwise be unusable (mac plan 5.3).
    const QChar separator = directory.lastIndexOf(u'/') > directory.lastIndexOf(u'\\') ? u'/' : u'\\';
    return directory + separator + name;
}
