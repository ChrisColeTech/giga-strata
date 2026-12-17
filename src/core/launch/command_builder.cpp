#include "launch/command_builder.h"

#include "launch/command_line.h"
#include "plan/tuning_tables.h"

namespace {

bool hasFlag(const LaunchRequest &request, const char *flag) {
    return request.flags.contains(QLatin1String(flag));
}

void appendMemoryMode(const LaunchRequest &request, const Plan &plan, QStringList &argv) {
    if (hasFlag(request, "--load-mode")) {
        // The RAM-budget server registers mmap'd expert tensors only in auto mode.
        const QString mode = plan.directCacheMib > 0 ? QStringLiteral("auto")
                           : plan.useMmap ? QStringLiteral("mmap") : QStringLiteral("none");
        argv << QStringLiteral("-lm") << mode;
    } else if (!plan.useMmap) {
        argv << QStringLiteral("--no-mmap");
    }
}

void appendTuning(const LaunchRequest &request, const Plan &plan, LaunchCommand &command) {
    const auto tuning = TuningTables::tuningFor(plan.arch);
    if (!tuning) {
        return;
    }
    QStringList tuned = tuning->args;
    for (const auto &optional : tuning->argsIfSupported) {
        if (request.flags.contains(optional.first)) {
            tuned += optional.second;
        }
    }
    QString environmentText;
    for (const auto &variable : tuning->environment) {
        command.environment.append(variable);
        environmentText += QStringLiteral(" %1=%2").arg(variable.first, variable.second);
    }
    command.logLines.append(QStringLiteral("[LAUNCHER] %1 tuning: %2%3").arg(plan.arch, CommandLine::join(tuned), environmentText));
    command.argv += tuned;
}

void appendSpeculation(const LaunchRequest &request, const Plan &plan, QStringList &argv) {
    if (request.useEmbeddedDraft) {
        argv << QStringLiteral("--spec-type") << QStringLiteral("draft-mtp")
             << QStringLiteral("--spec-draft-n-max") << QStringLiteral("1");
        return;
    }
    const auto speculation = TuningTables::speculationFor(plan.arch);
    if (!request.draftPath || !speculation) {
        return;
    }
    const bool isNgram = speculation->argsWithNgram && hasFlag(request, "ngram-mod");
    argv << QStringLiteral("-md") << *request.draftPath << QStringLiteral("-devd")
         << QStringLiteral("%1%2").arg(plan.devicePrefix).arg(request.gpuCount - 1) << QStringLiteral("-ngld")
         << QStringLiteral("999");
    argv += isNgram ? *speculation->argsWithNgram : speculation->args;
}

} // namespace

LaunchCommand CommandBuilder::build(const LaunchRequest &request, const Plan &plan) {
    LaunchCommand command;
    if (!request.flags.isEmpty() && !hasFlag(request, "--override-tensor")) {
        command.logLines.append(QStringLiteral("[LAUNCHER] WARNING: this llama-server build has no --override-tensor; "
                                               "expert placement will not work. Use a newer llama.cpp build."));
    }
    QStringList &argv = command.argv;
    argv << request.binary << QStringLiteral("-m") << request.modelPath;
    argv += plan.args;
    argv << QStringLiteral("--host") << request.host << QStringLiteral("--port") << request.port;
    // API clients see the file name instead of the full path; -a in extra args overrides it
    const bool hasOwnAlias = request.extraArgs.contains(QStringLiteral("-a")) || request.extraArgs.contains(QStringLiteral("--alias"));
    if (hasFlag(request, "--alias") && !hasOwnAlias) {
        argv << QStringLiteral("--alias") << request.alias;
    }
    if (hasFlag(request, "--fit")) {
        argv << QStringLiteral("--fit") << QStringLiteral("off"); // keep llama.cpp from overriding the plan
    }
    appendMemoryMode(request, plan, argv);
    if (plan.directCacheMib > 0) {
        argv << QStringLiteral("--moe-cache-mib") << QString::number(plan.directCacheMib);
        command.environment.append({QStringLiteral("LLAMA_MOE_CACHE_DIRECT_IO"), QStringLiteral("1")});
        command.environment.append({QStringLiteral("STRATA_MOE_RAM_MIB"), QString::number(plan.ramBudgetMib)});
    }
    if (plan.arch == QLatin1String("deepseek41") && plan.useMmap) {
        // The Engram table is accessed by row. A bulk read of all expert
        // shards would also churn the page cache on an SSD-tier launch.
        if (hasFlag(request, "--lazy-mode")) {
            argv << QStringLiteral("--lazy-mode") << QStringLiteral("on");
        }
        // Respect CPU expert placement during prefill. On 2x 5090 with IQ3,
        // staging host operations took CUDA0 scratch from 279 to 3521 MiB.
        if (plan.devicePrefix == QLatin1String("CUDA") && !plan.cpuExpertLayers.isEmpty() &&
            hasFlag(request, "--no-op-offload") && !request.extraArgs.contains(QStringLiteral("--op-offload")) &&
            !request.extraArgs.contains(QStringLiteral("--no-op-offload"))) {
            argv << QStringLiteral("--no-op-offload");
        }
        command.environment.append({QStringLiteral("STRATA_SKIP_BULK_PREFETCH"), QStringLiteral("1")});
        command.logLines.append(QStringLiteral("[LAUNCHER] DeepSeek SSD tier: requesting on-demand weight reads"));
    }
    if (request.useFlashAttention) {
        argv << QStringLiteral("-fa") << QStringLiteral("on");
    }
    appendTuning(request, plan, command);
    appendSpeculation(request, plan, argv);
    if (request.mmprojPath) {
        argv << QStringLiteral("--mmproj") << *request.mmprojPath;
        if (hasFlag(request, "--mmproj-device")) {
            argv << QStringLiteral("--mmproj-device")
                 << QStringLiteral("%1%2").arg(plan.devicePrefix).arg(request.gpuCount - 1);
        }
    }
    argv += request.extraArgs;
    return command;
}
