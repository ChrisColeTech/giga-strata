#include "launch/run_log_file.h"

#include <QCoreApplication>
#include <QDir>

#include <algorithm>

namespace {

const QString NAME_PREFIX = QStringLiteral("server-run-");
const QString NAME_SUFFIX = QStringLiteral(".log");
// Two runs started in the same second get "-2", "-3"...; past this something else is wrong.
constexpr int MAX_ATTEMPTS = 100;

} // namespace

Result<void> RunLogFile::open(const QString &directory, const QDateTime &startedAt) {
    close();
    if (!QDir().mkpath(directory)) {
        return Result<void>::failure(QCoreApplication::translate("RunLogFile", "Could not create the log folder %1.")
                                         .arg(QDir::toNativeSeparators(directory)));
    }
    for (int attempt = 1; attempt <= MAX_ATTEMPTS; ++attempt) {
        m_file.setFileName(QDir(directory).filePath(fileName(startedAt, attempt)));
        if (m_file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            prune(directory, KEEP_COUNT);
            return Result<void>::success();
        }
    }
    m_file.setFileName(QString());
    return Result<void>::failure(QCoreApplication::translate("RunLogFile", "Could not create a log file in %1.")
                                     .arg(QDir::toNativeSeparators(directory)));
}

QString RunLogFile::path() const {
    return isOpen() ? QDir::toNativeSeparators(m_file.fileName()) : QString();
}

void RunLogFile::appendText(const QString &text) {
    if (!isOpen()) {
        return;
    }
    QByteArray bytes = text.toUtf8();
    if (!bytes.endsWith('\n')) {
        bytes += '\n';
    }
    appendRaw(bytes);
}

void RunLogFile::appendRaw(const QByteArray &bytes) {
    if (!isOpen() || bytes.isEmpty()) {
        return;
    }
    m_file.write(bytes);
    m_file.flush();
}

void RunLogFile::close() {
    if (isOpen()) {
        m_file.close();
    }
}

QStringList RunLogFile::prune(const QString &directory, int keepCount) {
    QStringList names = QDir(directory).entryList({NAME_PREFIX + u'*' + NAME_SUFFIX}, QDir::Files);
    // Names sort by start time; the base name is compared so "...-120000" comes before "...-120000-2".
    std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) {
        return a.chopped(NAME_SUFFIX.size()) < b.chopped(NAME_SUFFIX.size());
    });
    QStringList deleted;
    for (qsizetype i = 0; i + keepCount < names.size(); ++i) {
        if (QFile::remove(QDir(directory).filePath(names[i]))) {
            deleted.append(names[i]);
        }
    }
    return deleted;
}

QString RunLogFile::fileName(const QDateTime &startedAt, int attempt) {
    const QString stamp = startedAt.toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString suffix = attempt > 1 ? QStringLiteral("-%1").arg(attempt) : QString();
    return NAME_PREFIX + stamp + suffix + NAME_SUFFIX;
}
