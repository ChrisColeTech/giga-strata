#include "mlx_runtime.h"

#include "mlx/mlx_launch.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>

#include <utility>

namespace {

// A cold import of mlx_vlm (first run after install, Gatekeeper scanning every .so) is slow.
constexpr int LIST_TIMEOUT_MS = 60000;

}  // namespace

MlxRuntime::MlxRuntime(QString bundledPython, QString serveScript) :
    m_bundledPython(std::move(bundledPython)), m_serveScript(std::move(serveScript)) {}

QString MlxRuntime::pythonFor(const QString &overridePath) const {
    const QString trimmed = overridePath.trimmed();
    return trimmed.isEmpty() ? m_bundledPython : trimmed;
}

bool MlxRuntime::exists(const QString &python) const {
    const QFileInfo info(python);
    return info.isFile() && info.isExecutable() && QFileInfo::exists(m_serveScript);
}

Result<MlxSupport> MlxRuntime::supportFor(const QString &python) {
    const QMutexLocker lock(&m_mutex);
    const auto cached = m_tables.constFind(python);
    if (cached != m_tables.constEnd()) {
        return Result<MlxSupport>::success(*cached);
    }
    if (!exists(python)) {
        return Result<MlxSupport>::failure(QStringLiteral("No MLX engine: %1 was not found.").arg(python));
    }
    const auto table = tableOf(python);
    if (!table.ok()) {
        return Result<MlxSupport>::failure(table.error());
    }
    const auto support = MlxSupport::fromJson(table.value());
    if (support.ok()) {
        m_tables.insert(python, support.value());
    }
    return support;
}

Result<QByteArray> MlxRuntime::tableOf(const QString &python) const {
    // <runtime>/bin/python3 -> <runtime>/mlx_models.json
    QFile stored(QDir(QFileInfo(python).absolutePath()).filePath(QStringLiteral("../mlx_models.json")));
    if (stored.open(QIODevice::ReadOnly)) {
        return Result<QByteArray>::success(stored.readAll());
    }
    QProcess process;
    process.setProcessEnvironment(MlxLaunch::environment(QProcessEnvironment::systemEnvironment()));
    process.start(python,
                  {QStringLiteral("-I"), QStringLiteral("-B"), m_serveScript, QStringLiteral("--list-models")});
    if (!process.waitForFinished(LIST_TIMEOUT_MS) || process.exitStatus() != QProcess::NormalExit ||
        process.exitCode() != 0) {
        process.kill();
        process.waitForFinished();
        const QString detail = QString::fromUtf8(process.readAllStandardError()).trimmed().section(u'\n', -1);
        return Result<QByteArray>::failure(QStringLiteral("%1 could not list its MLX models: %2")
                                               .arg(QDir::toNativeSeparators(python), detail));
    }
    return Result<QByteArray>::success(process.readAllStandardOutput());
}
