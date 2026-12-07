#include "mlx/mlx_launch.h"

#include "launch/command_line.h"
#include "launch/extra_args.h"

namespace {

// A positive whole number, or nullopt for empty/"auto".
Result<QString> wholeNumber(const QString &text, const QString &name) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() || trimmed.compare(QLatin1String("auto"), Qt::CaseInsensitive) == 0) {
        return Result<QString>::success(QString());
    }
    bool isNumber = false;
    const qint64 value = trimmed.toLongLong(&isNumber);
    if (!isNumber || value <= 0) {
        return Result<QString>::failure(
            QStringLiteral("%1 must be a whole number above 0, not \"%2\".").arg(name, trimmed));
    }
    return Result<QString>::success(QString::number(value));
}

Result<QString> kvBits(const QString &text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() || trimmed == QLatin1String("0")) {
        return Result<QString>::success(QString());
    }
    bool isNumber = false;
    const double value = trimmed.toDouble(&isNumber);
    if (!isNumber || value <= 0 || value > 8) {
        return Result<QString>::failure(
            QStringLiteral("KV cache bits must be between 1 and 8, not \"%1\".").arg(trimmed));
    }
    return Result<QString>::success(trimmed);
}

void appendOption(QStringList &argv, const char *flag, const QString &value) {
    if (!value.isEmpty()) {
        argv << QString::fromLatin1(flag) << value;
    }
}

}  // namespace

Result<AssembledLaunch> MlxLaunch::assemble(const MlxLaunchRequest &request,
                                            const QProcessEnvironment &system) {
    const auto context = wholeNumber(request.contextSize, QStringLiteral("Context"));
    const auto prefill = wholeNumber(request.prefillStep, QStringLiteral("Prefill step"));
    const auto bits = kvBits(request.kvBits);
    const auto extra = ExtraArgs::split(request.extra);
    for (const QString &error : {context.error(), prefill.error(), bits.error(), extra.error()}) {
        if (!error.isEmpty()) {
            return Result<AssembledLaunch>::failure(error);
        }
    }
    AssembledLaunch launch;
    launch.argv = QStringList{request.python,
                              QStringLiteral("-I"),
                              QStringLiteral("-u"),
                              request.serveScript,
                              QStringLiteral("--model"),
                              request.modelFolder,
                              QStringLiteral("--host"),
                              request.host,
                              QStringLiteral("--port"),
                              request.port};
    appendOption(launch.argv, "--max-kv-size", context.value());
    appendOption(launch.argv, "--kv-bits", bits.value());
    appendOption(launch.argv, "--prefill-step-size", prefill.value());
    launch.argv << extra.value();
    launch.environment = environment(system);
    launch.logLines.append(
        QStringLiteral("[LAUNCHER] Executing command: %1\n").arg(CommandLine::join(launch.argv)));
    return Result<AssembledLaunch>::success(launch);
}

QProcessEnvironment MlxLaunch::environment(const QProcessEnvironment &system) {
    QProcessEnvironment environment = system;
    // -I already ignores PYTHON*; a venv's markers would still mislead tools the engine runs.
    for (const char *name : {"PYTHONPATH", "PYTHONHOME", "PYTHONSTARTUP", "VIRTUAL_ENV", "CONDA_PREFIX"}) {
        environment.remove(QString::fromLatin1(name));
    }
    environment.insert(QStringLiteral("HF_HUB_OFFLINE"), QStringLiteral("1"));
    environment.insert(QStringLiteral("TRANSFORMERS_OFFLINE"), QStringLiteral("1"));
    environment.insert(QStringLiteral("HF_HUB_DISABLE_TELEMETRY"), QStringLiteral("1"));
    return environment;
}
