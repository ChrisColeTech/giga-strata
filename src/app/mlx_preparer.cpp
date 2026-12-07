#include "mlx_preparer.h"

#include "mlx_runtime.h"

#include "mlx/mlx_launch.h"

#include <QProcessEnvironment>

namespace {

QString text(const QVariantMap &values, const char *key) {
    return values.value(QLatin1String(key)).toString();
}

}  // namespace

Result<AssembledLaunch> MlxPreparer::prepare(const MlxRuntime &runtime, const QString &python,
                                             const QVariantMap &values) {
    MlxLaunchRequest request;
    request.python = python;
    request.serveScript = runtime.serveScript();
    request.modelFolder = text(values, "model");
    request.host = text(values, "host");
    request.port = text(values, "port");
    request.contextSize = text(values, "ctx");
    request.kvBits = text(values, "kv_bits");
    request.prefillStep = text(values, "ubatch");
    request.extra = text(values, "extra");
    return MlxLaunch::assemble(request, QProcessEnvironment::systemEnvironment());
}

QString MlxPreparer::healthUrl(const QVariantMap &values) {
    return QStringLiteral("http://127.0.0.1:%1/health").arg(text(values, "port"));
}
