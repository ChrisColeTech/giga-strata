#include "hardware/ram_info.h"

#include <QFile>
#include <QList>

#ifdef Q_OS_WIN
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <mach/mach.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#endif

#include <algorithm>

namespace {

#ifdef Q_OS_WIN

std::optional<MEMORYSTATUSEX> memoryStatus() {
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx(&status)) {
        return std::nullopt;
    }
    return status;
}

#elif defined(Q_OS_MACOS)

std::optional<vm_statistics64_data_t> vmStatistics() {
    vm_statistics64_data_t statistics{};
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    if (host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&statistics), &count)
        != KERN_SUCCESS) {
        return std::nullopt;
    }
    return statistics;
}

std::optional<quint64> pageBytes() {
    vm_size_t pageSize = 0;
    if (host_page_size(mach_host_self(), &pageSize) != KERN_SUCCESS || pageSize == 0) {
        return std::nullopt;
    }
    return quint64(pageSize);
}

std::optional<quint64> sysctlValue(const char *name) {
    quint64 value = 0;
    size_t size = sizeof(value);
    if (sysctlbyname(name, &value, &size, nullptr, 0) != 0) {
        return std::nullopt;
    }
    return value;
}

#else

// /proc/meminfo, read whole (it is a few KB and generated on read).
std::optional<qint64> procMeminfo(const char *key) {
    QFile file(QStringLiteral("/proc/meminfo"));
    if (!file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    return RamInfo::meminfoBytes(file.readAll(), key);
}

#endif

} // namespace

std::optional<qint64> RamInfo::meminfoBytes(const QByteArray &meminfo, const char *key) {
    const QByteArray prefix = QByteArray(key) + ':';
    for (const QByteArray &line : meminfo.split('\n')) {
        if (!line.startsWith(prefix)) {
            continue;
        }
        // "MemAvailable:   12345678 kB": the kernel always reports kibibytes.
        const QList<QByteArray> fields = line.mid(prefix.size()).simplified().split(' ');
        bool isNumber = false;
        const qint64 kib = fields.value(0).toLongLong(&isNumber);
        if (!isNumber || kib < 0) {
            return std::nullopt;
        }
        return kib * 1024;
    }
    return std::nullopt;
}

std::optional<qint64> RamInfo::freeBytes() {
#ifdef Q_OS_WIN
    const std::optional<MEMORYSTATUSEX> status = memoryStatus();
    return status ? std::optional<qint64>(static_cast<qint64>(status->ullAvailPhys)) : std::nullopt;
#elif defined(Q_OS_MACOS)
    // Python's psutil-adjacent "available": free + inactive + speculative, short of counting
    // file-backed and purgeable pages that a memory-hungry load will still reclaim.
    const std::optional<vm_statistics64_data_t> statistics = vmStatistics();
    const std::optional<quint64> pageSize = pageBytes();
    if (!statistics || !pageSize) {
        return std::nullopt;
    }
    const quint64 pages = quint64(statistics->free_count) + quint64(statistics->inactive_count)
                          + quint64(statistics->speculative_count);
    return qint64(pages * *pageSize);
#else
    // MemAvailable (kernel 3.14+) is exactly what psutil's "available" reports on Linux.
    return procMeminfo("MemAvailable");
#endif
}

std::optional<qint64> RamInfo::totalBytes() {
#ifdef Q_OS_WIN
    const std::optional<MEMORYSTATUSEX> status = memoryStatus();
    return status ? std::optional<qint64>(static_cast<qint64>(status->ullTotalPhys)) : std::nullopt;
#elif defined(Q_OS_MACOS)
    const std::optional<quint64> bytes = sysctlValue("hw.memsize");
    return bytes ? std::optional<qint64>(qint64(*bytes)) : std::nullopt;
#else
    return procMeminfo("MemTotal");
#endif
}

#if defined(Q_OS_MACOS)
std::optional<qint64> RamInfo::ramTierBytes(qint64 gpuCapacityBytes) {
    const std::optional<qint64> total = totalBytes();
    if (!total) {
        return std::nullopt;
    }
    return std::max<qint64>(*total - gpuCapacityBytes - OS_RESERVE_BYTES, 0);
}

std::optional<qint64> RamInfo::wiredBytes() {
    const std::optional<vm_statistics64_data_t> statistics = vmStatistics();
    const std::optional<quint64> pageSize = pageBytes();
    if (!statistics || !pageSize) {
        return std::nullopt;
    }
    return qint64(quint64(statistics->wire_count) * *pageSize);
}
#endif
