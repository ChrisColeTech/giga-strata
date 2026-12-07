#pragma once

#include <QString>
#include <QVector>

// strata_planner.Gpu: one row of nvidia-smi, or on macOS the single synthetic Apple GPU
// (mac plan section 5.3): index 0, the chip name, and the Metal working set as its capacity.
struct Gpu {
    int index = 0;        // nvidia-smi / PCI bus order index
    QString name;
    qint64 freeMib = 0;
    qint64 totalMib = 0;
};

// The device-name prefix llama.cpp accepts for -ot / -devd / --mmproj-device: "CUDA" on NVIDIA,
// "MTL" on the Metal backend (mac plan section 5.4). Derived from the GPU rows so the NVIDIA-shaped
// golden harness keeps emitting CUDA0/CUDA1 byte-for-byte.
inline QString gpuDevicePrefix(const QVector<Gpu> &gpus) {
    for (const Gpu &gpu : gpus) {
        if (gpu.name.contains(QLatin1String("Apple"), Qt::CaseInsensitive)) {
            return QStringLiteral("MTL");
        }
    }
    return QStringLiteral("CUDA");
}
