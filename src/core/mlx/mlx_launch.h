#pragma once

#include "common/result.h"
#include "launch/launch_assembler.h"

#include <QProcessEnvironment>
#include <QString>

// One MLX serve's inputs: the runtime, the folder and the model's saved parameters (MLX plan
// section 5). Text fields are as the config file holds them; empty or "auto" means the engine's
// default.
struct MlxLaunchRequest {
    QString python;       // <runtime>/bin/python3, or the Settings > Server "MLX Python" override
    QString serveScript;  // giga_mlx_serve.py
    QString modelFolder;
    QString host;  // 127.0.0.1, or 0.0.0.0 with Serve on LAN
    QString port;
    QString contextSize;  // ctx -> --max-kv-size
    QString kvBits;       // kv_bits -> --kv-bits
    QString prefillStep;  // ubatch -> --prefill-step-size
    QString extra;        // appended verbatim, split like the llama-server extra args
};

// The command and environment of an MLX run (MLX plan section 4):
// <python> -I -B -u giga_mlx_serve.py --model <folder> --host <host> --port <port> [mapped] [extra].
// -I keeps the user's PYTHONPATH, site-packages and current folder out of the runtime; -B keeps
// Python from writing __pycache__ into the signed .app (the runtime ships compiled); -u stops
// Python from holding log lines back in a pipe buffer. HF_HUB_OFFLINE=1 makes a stray load target
// fail instead of downloading.
class MlxLaunch {
public:
    static Result<AssembledLaunch> assemble(const MlxLaunchRequest &request, const QProcessEnvironment &system);

    static QProcessEnvironment environment(const QProcessEnvironment &system);
};
