#include "mlx_fit_job.h"

#include "gguf/local_model_source.h"
#include "mlx/mlx_fit.h"
#include "mlx/mlx_model_reader.h"

namespace {

constexpr qint64 BYTES_PER_MIB = qint64(1) << 20;

}  // namespace

PlanJobResult MlxFitJob::run(const PlanJobInput &input) {
    PlanJobResult result;
    const QString folder = input.values.value(QStringLiteral("model")).toString();
    const auto info = MlxModelReader::read(LocalModelSource(), folder);
    if (!info.ok()) {
        result.error = info.error();
        return result;
    }
    // Apple silicon has one Metal device; its working set is what MLX may wire.
    const qint64 workingSet =
        input.hardware.gpus.isEmpty() ? 0 : input.hardware.gpus.constFirst().totalMib * BYTES_PER_MIB;
    const qint64 context = input.values.value(QStringLiteral("ctx")).toString().toLongLong();
    const double kvBits = input.values.value(QStringLiteral("kv_bits")).toString().toDouble();
    const MlxFit fit = MlxFit::estimate(info.value(), context, kvBits, workingSet);
    result.modelInfo = {{QStringLiteral("engine"), QStringLiteral("MLX")},
                        {QStringLiteral("type"), info.value().modelType},
                        {QStringLiteral("quant"), info.value().quant},
                        {QStringLiteral("experts"), info.value().experts},
                        {QStringLiteral("sizeBytes"), double(info.value().weightBytes)},
                        {QStringLiteral("files"), info.value().files},
                        {QStringLiteral("hasVision"), info.value().hasVision},
                        {QStringLiteral("kvBytes"), double(fit.kvBytes)},
                        {QStringLiteral("fitBytes"), double(fit.totalBytes())},
                        {QStringLiteral("workingSetBytes"), double(fit.workingSetBytes)},
                        {QStringLiteral("fits"), fit.fits()}};
    result.summary = fit.line();
    return result;
}
