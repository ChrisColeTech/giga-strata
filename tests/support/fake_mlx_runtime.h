#pragma once

#include <QDir>
#include <QFile>
#include <QString>

// A stand-in MLX runtime folder for app tests (docs/08 section 7 layout): bin/python3, the
// architecture table mlx-vlm 0.8.3 reported (tests/core/data/mlx/mlx_models.json) and a launcher
// script. `python` may be copied from a test tool (fake_mlx_server) so it can actually run.
class FakeMlxRuntime {
public:
    // Returns <root>/bin/python3; the launcher script is <root>/giga_mlx_serve.py.
    static QString write(const QString &root, const QString &pythonSource) {
        QDir().mkpath(root + QStringLiteral("/bin"));
        const QString python = root + QStringLiteral("/bin/python3");
        QFile::copy(pythonSource, python);
        QFile(python).setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QFile::copy(QStringLiteral(GIGA_STRATA_TEST_DATA "/mlx/mlx_models.json"),
                    root + QStringLiteral("/mlx_models.json"));
        QFile launcher(script(root));
        if (launcher.open(QIODevice::WriteOnly)) {
            launcher.write("# test stand-in\n");
        }
        return python;
    }

    static QString script(const QString &root) { return root + QStringLiteral("/giga_mlx_serve.py"); }
};
