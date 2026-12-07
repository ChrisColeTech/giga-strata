#include "hardware/hardware_probe.h"

#include "hardware/gpu_info.h"
#include "hardware/ram_info.h"

#include <QCoreApplication>
#include <QProcess>
#include <QRegularExpression>

#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

#ifdef Q_OS_MACOS
#include <sys/sysctl.h>
#endif

namespace {

QString translated(const char *text) {
    return QCoreApplication::translate("HardwareProbe", text);
}

#ifdef Q_OS_MACOS

constexpr qint64 MIB = 1024 * 1024;
constexpr double FALLBACK_WORKING_SET_SHARE = 0.75;
constexpr int LIST_DEVICES_START_MS = 1500;
constexpr int LIST_DEVICES_FINISH_MS = 3000;

// sysctl machdep.cpu.brand_string, e.g. "Apple M2 Ultra"; a generic name when it is missing.
QString cpuBrand() {
    char buffer[256] = {};
    size_t size = sizeof(buffer) - 1;
    if (sysctlbyname("machdep.cpu.brand_string", buffer, &size, nullptr, 0) != 0 || buffer[0] == '\0') {
        return QStringLiteral("Apple GPU");
    }
    return QString::fromLatin1(buffer);
}

// The `MTL0: Apple M2 Ultra (53084 MiB, 53083 MiB free)` line of `llama-server --list-devices`
// is Metal's recommendedMaxWorkingSetSize, the closest true "VRAM" analog (mac plan section 5.1).
std::optional<qint64> metalWorkingSetMib(const QString &program) {
    if (program.isEmpty()) {
        return std::nullopt;
    }
    QProcess process;
    process.start(program, {QStringLiteral("--list-devices")});
    if (!process.waitForStarted(LIST_DEVICES_START_MS)) {
        return std::nullopt;
    }
    if (!process.waitForFinished(LIST_DEVICES_FINISH_MS)) {
        process.kill();
        process.waitForFinished();
        return std::nullopt;
    }
    const QString output =
        QString::fromUtf8(process.readAllStandardOutput()) + QString::fromUtf8(process.readAllStandardError());
    static const QRegularExpression mtlLine(QStringLiteral("MTL0:[^(]*\\(\\s*(\\d+)\\s*MiB"));
    const QRegularExpressionMatch match = mtlLine.match(output);
    bool isNumber = false;
    const qint64 mib = match.hasMatch() ? match.captured(1).toLongLong(&isNumber) : 0;
    return isNumber ? std::optional<qint64>(mib) : std::nullopt;
}

qint64 workingSetBytes(qint64 totalBytes, const QString &program) {
    if (const std::optional<qint64> mib = metalWorkingSetMib(program)) {
        return *mib * MIB;
    }
    return qint64(double(totalBytes) * FALLBACK_WORKING_SET_SHARE);
}

#endif // Q_OS_MACOS

} // namespace

HardwareProbe::HardwareProbe(QString program) : m_program(std::move(program)) {}

#ifdef Q_OS_MACOS

Result<QVector<Gpu>> HardwareProbe::queryGpus() const {
    // One synthetic Apple GPU whose capacity is the Metal working set (mac plan section 5.3).
    const std::optional<qint64> total = RamInfo::totalBytes();
    if (!total) {
        return Result<QVector<Gpu>>::failure(translated("Could not read the unified memory size from the system."));
    }
    const qint64 capacityBytes = workingSetBytes(*total, m_program);
    Gpu gpu;
    gpu.index = 0;
    gpu.name = cpuBrand();
    gpu.totalMib = capacityBytes / MIB;
    gpu.freeMib = gpu.totalMib;
    return Result<QVector<Gpu>>::success(QVector<Gpu>{gpu});
}

HardwareSnapshot HardwareProbe::snapshot() const {
    HardwareSnapshot snapshot;
    const Result<QVector<Gpu>> gpus = queryGpus();
    if (gpus.ok()) {
        snapshot.gpus = gpus.value();
    }
    const qint64 gpuCapacityBytes =
        snapshot.gpus.isEmpty() ? 0 : qint64(snapshot.gpus.constFirst().totalMib) * MIB;
    snapshot.freeRamBytes = RamInfo::ramTierBytes(gpuCapacityBytes);
    return snapshot;
}

#else

Result<QVector<Gpu>> HardwareProbe::queryGpus() const {
    QProcess process;
    // Same as Python's CREATE_NO_WINDOW: polling must not flash a console every second.
    process.setCreateProcessArgumentsModifier(
        [](QProcess::CreateProcessArguments *arguments) { arguments->flags |= CREATE_NO_WINDOW; });
    process.start(m_program, GpuInfo::nvidiaSmiArguments());
    if (!process.waitForStarted(TIMEOUT_MS)) {
        return Result<QVector<Gpu>>::failure(
            translated("nvidia-smi was not found. Install the NVIDIA driver to see GPU memory."));
    }
    if (!process.waitForFinished(TIMEOUT_MS)) {
        process.kill();
        process.waitForFinished();
        return Result<QVector<Gpu>>::failure(translated("nvidia-smi did not answer within 5 seconds."));
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        return Result<QVector<Gpu>>::failure(
            translated("nvidia-smi failed with exit code %1. Check the NVIDIA driver.").arg(process.exitCode()));
    }
    return GpuInfo::parseCsv(QString::fromLocal8Bit(process.readAllStandardOutput()));
}

HardwareSnapshot HardwareProbe::snapshot() const {
    HardwareSnapshot snapshot;
    const Result<QVector<Gpu>> gpus = queryGpus();
    if (gpus.ok()) {
        snapshot.gpus = gpus.value();
    }
    snapshot.freeRamBytes = RamInfo::freeBytes();
    return snapshot;
}

#endif // Q_OS_MACOS
