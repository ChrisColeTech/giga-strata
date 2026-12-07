#include "mlx/mlx_fit.h"

namespace {

constexpr double BYTES_PER_GB = 1024.0 * 1024.0 * 1024.0;

QString gigabytes(qint64 bytes) {
    return QString::number(double(bytes) / BYTES_PER_GB, 'f', 1);
}

}  // namespace

MlxFit MlxFit::estimate(const MlxModelInfo &info, qint64 contextTokens, double kvBits, qint64 workingSetBytes) {
    MlxFit fit;
    fit.weightBytes = info.weightBytes;
    fit.workingSetBytes = workingSetBytes;
    if (contextTokens > 0) {
        const double bytesPerValue = kvBits > 0 ? kvBits / 8.0 : 2.0;
        fit.kvBytes =
            qint64(2.0 * info.kvLayers * info.kvHeads * info.headDim * double(contextTokens) * bytesPerValue);
    }
    return fit;
}

QString MlxFit::line() const {
    if (workingSetBytes <= 0) {
        return QStringLiteral("Needs %1 GB (the Metal working set is not known yet)")
            .arg(gigabytes(totalBytes()));
    }
    if (fits()) {
        return QStringLiteral("Fits: %1 GB of %2 GB").arg(gigabytes(totalBytes()), gigabytes(workingSetBytes));
    }
    return QStringLiteral("May not fit: %1 GB of %2 GB; macOS will swap or end the run")
        .arg(gigabytes(totalBytes()), gigabytes(workingSetBytes));
}
