#pragma once

#include "common/result.h"
#include "mlx/mlx_support.h"

#include <QHash>
#include <QMutex>
#include <QString>

// Which MLX engine the app runs (docs/08 section 7): the runtime bundled in
// Contents/Resources/mlx-runtime, or the Settings > Server "MLX Python" override (option C, for
// development). Also where giga_mlx_serve.py is, and which architectures the engine can run.
class MlxRuntime {
public:
    MlxRuntime(QString bundledPython, QString serveScript);

    // `overridePath` is SettingsStore.mlxPython; empty means the bundled runtime.
    QString pythonFor(const QString &overridePath) const;
    bool exists(const QString &python) const;
    const QString &serveScript() const { return m_serveScript; }

    // The architecture table of `python`'s mlx-vlm: mlx_models.json at the runtime's root (written
    // by scripts/build-mlx-runtime.sh), else `python giga_mlx_serve.py --list-models`, asked once
    // per Python for the life of the app. Blocks (an import takes about a second): call it on a
    // worker. Thread-safe.
    Result<MlxSupport> supportFor(const QString &python);

private:
    Result<QByteArray> tableOf(const QString &python) const;

    QString m_bundledPython;
    QString m_serveScript;
    QMutex m_mutex;
    QHash<QString, MlxSupport> m_tables;
};
