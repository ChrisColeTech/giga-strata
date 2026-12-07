#pragma once

#include <QByteArray>
#include <QtGlobal>

#include <optional>

// System RAM for the fallback RAM tier: GlobalMemoryStatusEx on Windows, Mach host_statistics64
// + sysctl hw.memsize on macOS, /proc/meminfo MemAvailable/MemTotal on Linux. nullopt when the
// OS does not answer, so the planner can treat RAM as unknown.
class RamInfo {
public:
    static std::optional<qint64> freeBytes();
    static std::optional<qint64> totalBytes();
    // One "<key>: <n> kB" field of /proc/meminfo text, in bytes. Public and platform-free so the
    // Linux parser is tested on every host (linux plan section 9).
    static std::optional<qint64> meminfoBytes(const QByteArray &meminfo, const char *key);

#if defined(Q_OS_MACOS)
    // Apple Silicon has one unified memory pool shared by CPU and GPU. The synthetic Apple GPU
    // (HardwareProbe) takes Metal's recommended working set; the RAM tier is what is left after a
    // fixed OS reserve, so gpu + ram + reserve never exceeds the machine and no byte is counted
    // twice (mac plan section 5.3 "Budget subtlety").
    static constexpr qint64 OS_RESERVE_BYTES = qint64(4) * 1024 * 1024 * 1024;
    static std::optional<qint64> ramTierBytes(qint64 gpuCapacityBytes);
    // Wired (non-pageable) memory: Metal makes a resident model's buffers wired, and the Metal
    // working set is a cap on wired memory, so this is what the "Unified memory" gauge shows as
    // used. Includes the kernel's own wired pages (a few GB at idle). Display only, never planning.
    static std::optional<qint64> wiredBytes();
#endif
};
