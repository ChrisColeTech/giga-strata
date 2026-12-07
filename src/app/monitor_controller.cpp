#include "monitor_controller.h"

#include "common/constants.h"
#include "hardware/gpu_info.h"
#include "hardware/ram_info.h"

#include <QJSEngine>
#include <QVariantMap>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <utility>

MonitorController::MonitorController(HardwareProbe probe, QObject *parent) : QObject(parent), m_probe(std::move(probe)) {
    m_timer.setInterval(POLL_INTERVAL_MS);
    connect(&m_timer, &QTimer::timeout, this, &MonitorController::poll);
    connect(&m_watcher, &QFutureWatcher<Reading>::finished, this, &MonitorController::applyReading);
    m_timer.start();
    poll();
}

MonitorController::~MonitorController() {
    stop();
}

void MonitorController::provide(MonitorController *instance) {
    Q_ASSERT(!s_instance);
    s_instance = instance;
}

MonitorController *MonitorController::create(QQmlEngine *, QJSEngine *) {
    Q_ASSERT_X(s_instance, "MonitorController::create",
               "main.cpp must call MonitorController::provide() before loading QML");
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

QVariantList MonitorController::gpus() const {
    QVariantList list;
    for (const Gpu &gpu : m_reading.gaugeGpus) {
        list.append(QVariantMap{
            {QStringLiteral("index"), gpu.index},
            {QStringLiteral("name"), gpu.name},
            {QStringLiteral("shortName"), GpuInfo::shortName(gpu.name)},
            {QStringLiteral("freeMib"), static_cast<double>(gpu.freeMib)},
            {QStringLiteral("totalMib"), static_cast<double>(gpu.totalMib)},
        });
    }
    return list;
}

std::optional<HardwareSnapshot> MonitorController::snapshot() const {
    if (!m_hasReading) {
        return std::nullopt;
    }
    return HardwareSnapshot{m_reading.gpus, m_reading.freeRamBytes};
}

void MonitorController::setPaused(bool isPaused) {
    if (m_isPaused == isPaused || m_isStopped) {
        return;
    }
    m_isPaused = isPaused;
    if (m_isPaused) {
        m_timer.stop();
    } else {
        m_timer.start();
        poll();
    }
    emit pausedChanged();
}

void MonitorController::setProbe(const HardwareProbe &probe) {
    // poll() copies m_probe on this (the GUI) thread before handing it to the worker, so a swap
    // here never races a running poll.
    m_probe = probe;
}

void MonitorController::stop() {
    m_isStopped = true;
    m_timer.stop();
    m_watcher.waitForFinished();
}

void MonitorController::poll() {
    if (m_isStopped || m_watcher.isRunning()) {
        return;
    }
    const HardwareProbe probe = m_probe;
    m_watcher.setFuture(QtConcurrent::run([probe] {
        Reading reading;
        const Result<QVector<Gpu>> gpus = probe.queryGpus();
        if (gpus.ok()) {
            reading.gpus = gpus.value();
        } else {
            reading.gpuError = gpus.error();
        }
        reading.totalRamBytes = RamInfo::totalBytes();
#ifdef Q_OS_MACOS
        // The RAM tier is what is left of the unified pool after the synthetic GPU's working set
        // and the OS reserve, so the two tiers never double-count (mac plan section 5.3).
        const qint64 gpuCapacityBytes =
            reading.gpus.isEmpty() ? 0 : qint64(reading.gpus.constFirst().totalMib) * constants::MIB;
        reading.freeRamBytes = RamInfo::ramTierBytes(gpuCapacityBytes);
        // Those planning numbers are constants, so the gauges read live memory instead: wired
        // pages against the working set (Metal's cap is a wired-memory cap), and the machine's
        // available memory against hw.memsize.
        reading.gaugeGpus = reading.gpus;
        if (const std::optional<qint64> wired = RamInfo::wiredBytes()) {
            for (Gpu &gpu : reading.gaugeGpus) {
                gpu.freeMib = std::max<qint64>(gpu.totalMib - *wired / constants::MIB, 0);
            }
        }
        reading.gaugeFreeRamBytes = RamInfo::freeBytes();
#else
        reading.freeRamBytes = RamInfo::freeBytes();
        reading.gaugeGpus = reading.gpus;
        reading.gaugeFreeRamBytes = reading.freeRamBytes;
#endif
        return reading;
    }));
}

void MonitorController::applyReading() {
    if (m_isStopped) {
        return;
    }
    m_reading = m_watcher.result();
    m_hasReading = true;
    emit readingChanged();
}
