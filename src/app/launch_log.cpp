#include "launch_log.h"

#include "log_model.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>

#include <utility>

namespace {

QString translated(const char *text) {
    return QCoreApplication::translate("LaunchController", text);
}

}  // namespace

LaunchLog::LaunchLog(LogModel &drawer, QString directory) :
    m_drawer(drawer), m_directory(std::move(directory)) {}

void LaunchLog::open(const QString &modelPath) {
    m_file.close();
    if (m_directory.isEmpty()) {
        return;
    }
    const QDateTime startedAt = QDateTime::currentDateTime();
    const Result<void> opened = m_file.open(m_directory, startedAt);
    if (!opened.ok()) {
        m_drawer.appendMessage(
            translated("[LAUNCHER] WARNING: %1 This run is not saved to a file.\n").arg(opened.error()));
        return;
    }
    m_file.appendText(translated("[LAUNCHER] Run started %1 for %2")
                          .arg(startedAt.toString(Qt::ISODate), QDir::toNativeSeparators(modelPath)));
    message(translated("[LAUNCHER] Log file: %1\n").arg(m_file.path()));
}

void LaunchLog::message(const QString &text) {
    m_drawer.appendMessage(text);
    m_file.appendText(text);
}

void LaunchLog::close(const QString &endLine) {
    if (!m_file.isOpen()) {
        return;
    }
    m_file.appendText(endLine);
    m_file.close();
}
