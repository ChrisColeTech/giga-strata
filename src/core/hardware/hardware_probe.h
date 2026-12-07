#pragma once

#include "common/result.h"
#include "hardware/gpu.h"
#include "hardware/hardware_snapshot.h"

#include <QString>
#include <QVector>

// The only code that reads GPU memory. On Windows it runs nvidia-smi (02 section 2); on macOS
// it fabricates one "Apple GPU" over the unified pool (mac plan section 5.3). Blocking: callers
// run it on a worker thread (R27). The program is injectable so tests can point it at something
// that fails; on mac it is the llama-server binary whose `--list-devices` reports the Metal
// working set, and an empty/absent program falls back to 0.75 x hw.memsize.
class HardwareProbe {
public:
    static constexpr int TIMEOUT_MS = 5000;

#ifdef Q_OS_MACOS
    explicit HardwareProbe(QString program = QString());
#else
    explicit HardwareProbe(QString program = QStringLiteral("nvidia-smi"));
#endif

    Result<QVector<Gpu>> queryGpus() const;
    // GPUs are empty when nvidia-smi fails; queryGpus() says why.
    HardwareSnapshot snapshot() const;

private:
    QString m_program;
};
