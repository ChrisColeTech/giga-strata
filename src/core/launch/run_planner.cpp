#include "launch/run_planner.h"

#include "common/constants.h"
#include "gguf/draft_finder.h"
#include "gguf/layout_reader.h"
#include "gguf/mmproj_finder.h"
#include "gguf/model_source.h"
#include "launch/expert_usage_args.h"
#include "plan/buffer_model.h"
#include "plan/placement_planner.h"
#include "plan/tuning_tables.h"

#include <algorithm>
#include <limits>

namespace {

// --spec-draft-n-max, as CommandBuilder passes it.
constexpr int DRAFT_TOKENS = 3;
// Standard sizes for "-ub auto"; NemoChonk has one more long-context fallback.
constexpr int DRAFT_SIZING_MICRO_BATCH = 2048;
constexpr int DRAFT_SIZING_SMALL_MICRO_BATCH = 512;

// One Run in progress: the log so far and the model layout, read once (02 D4).
class RunState {
public:
    RunState(const RunSettings &settings, const RunEnvironment &environment)
        : m_settings(settings), m_environment(environment) {}

    RunPlan &run() { return m_run; }
    void log(const QString &line) { m_run.logLines.append(line); }

    bool fail(const QString &error) {
        m_run.error = error;
        m_run.plan.reset();
        log(RunPlanner::criticalLine(error));
        return false;
    }

    bool readLayout() {
        if (m_run.layout) {
            return true;
        }
        const auto layout = LayoutReader::read(*m_environment.models, m_settings.modelPath);
        if (!layout.ok()) {
            return fail(layout.error());
        }
        m_run.layout = layout.value();
        return true;
    }

    // find_draft
    bool findDraft() {
        if (!m_settings.useMtp) {
            return true;
        }
        if (!readLayout()) {
            return false;
        }
        if (m_run.layout->embeddedDraftBytes > 0) {
            m_run.useEmbeddedDraft = m_environment.flags.contains(QStringLiteral("draft-mtp"));
            log(m_run.useEmbeddedDraft ? QStringLiteral("[MTP] Using embedded NemoChonk draft\n")
                                      : QStringLiteral("[MTP] Server lacks draft-mtp; skipping embedded draft\n"));
            return true;
        }
        if (!TuningTables::speculationFor(m_run.layout->arch)) {
            return true;
        }
        const auto draft = DraftFinder::find(*m_environment.models, m_settings.modelPath,
                                             {m_environment.modelsDirectory});
        if (!draft) {
            return true;
        }
        if (!m_environment.flags.contains(QStringLiteral("draft-mtp"))) {
            log(QStringLiteral("[MTP] Found %1, but this llama-server build can't use MTP drafts; not speculating\n")
                    .arg(*draft));
            return true;
        }
        log(QStringLiteral("[MTP] Speculating with %1\n").arg(*draft));
        m_run.draftPath = draft;
        return true;
    }

    // find_mmproj
    bool findMmproj() {
        if (!m_settings.useVision) {
            return true;
        }
        const ModelSource &models = *m_environment.models;
        const auto path = !m_settings.mmprojPath.isEmpty()
                              ? std::optional<QString>(m_settings.mmprojPath)
                              : MmprojFinder::find(models, m_settings.modelPath, {m_environment.modelsDirectory});
        if (!path) {
            log(QStringLiteral("[VISION] No vision projector (mmproj) found for this model; text only\n"));
            return true;
        }
        if (!models.exists(*path)) {
            return fail(QStringLiteral("vision projector not found: %1").arg(*path));
        }
        if (!MmprojFinder::matches(models, m_settings.modelPath, *path)) {
            log(QStringLiteral("[VISION] WARNING: %1 does not look like a projector for this model (embedding width "
                               "differs); the server will probably refuse it\n")
                    .arg(*path));
        }
        if (!m_environment.flags.contains(QStringLiteral("--mmproj-device"))) {
            log(QStringLiteral("[VISION] This llama-server build has no --mmproj-device; the projector goes to the "
                               "first GPU\n"));
        }
        log(QStringLiteral("[VISION] Image input with %1\n").arg(*path));
        m_run.mmprojPath = path;
        return true;
    }

    // The draft and the projector run on the last GPU. autoBatch is the micro-batch the draft is
    // sized for when the setting is "auto".
    bool reserveBytes(qint64 &reserve, int autoBatch) {
        reserve = 0;
        const ModelSource &models = *m_environment.models;
        if (m_run.draftPath || m_run.useEmbeddedDraft) {
            const auto size = m_run.useEmbeddedDraft ? std::optional<qint64>(m_run.layout->embeddedDraftBytes)
                                                     : models.fileSize(*m_run.draftPath);
            if (!size) {
                return fail(QStringLiteral("Cannot read %1.").arg(*m_run.draftPath));
            }
            if (!readLayout()) {
                return false;
            }
            const int micro = m_settings.microBatch.value_or(-1);
            reserve = BufferModel::draftReserveBytes(*m_run.layout, *size, micro >= 0 ? micro : autoBatch,
                                                     m_settings.contextSize);
        }
        if (m_run.mmprojPath) {
            const auto projector = MmprojFinder::reserveBytes(models, *m_run.mmprojPath);
            if (!projector) {
                return fail(QStringLiteral("Cannot read %1.").arg(*m_run.mmprojPath));
            }
            reserve += *projector;
        }
        return true;
    }

    // make_plan, launcher side: reserve, per-expert arguments, the planner, its report.
    bool makePlan(const std::atomic<bool> *cancel) {
        log(QStringLiteral("[PLANNER] Reading model layout and measuring free VRAM / RAM...\n"));
        qint64 reserve = 0;
        qint64 smallReserve = 0;
        if (!reserveBytes(reserve, DRAFT_SIZING_MICRO_BATCH) ||
            !reserveBytes(smallReserve, DRAFT_SIZING_SMALL_MICRO_BATCH)) {
            return false;
        }
        const auto perExpert = ExpertUsageArgs::decide(m_settings, m_environment, reserve);
        if (!perExpert.ok()) {
            return fail(perExpert.error());
        }
        m_run.logLines += perExpert.value().logLines;
        if (perExpert.value().request) {
            m_run.hotPathToPrune = perExpert.value().request->hotFilePath;
        }
        if (!readLayout()) {
            return false;
        }
        PlanRequest request;
        request.layout = *m_run.layout;
        request.gpuIds = m_settings.gpuIds;
        request.contextSize = m_settings.contextSize;
        request.marginMib = m_settings.marginMib;
        request.allowSsd = m_settings.useMmap;
        request.ramOffload = m_settings.ramOffload;
        request.ramBudgetMib = m_settings.ramBudgetMib;
        request.microBatch = m_settings.microBatch;
        request.reserveLastBytes = reserve;
        request.smallBatchReserveBytes = smallReserve;
        if (!request.microBatch && request.layout.arch == QLatin1String("nemochonk")) {
            qint64 nemoReserve = 0;
            if (!reserveBytes(nemoReserve, PlanRequest::NEMO_SMALL_BATCH)) {
                return false;
            }
            request.nemoSmallBatchReserveBytes = nemoReserve;
        }
        if (m_run.useEmbeddedDraft) {
            request.recurrentSets *= 2; // one speculative token
        } else if (m_run.draftPath) {
            request.recurrentSets *= 1 + DRAFT_TOKENS;
        }
        request.perExpert = perExpert.value().request;
        auto plan = PlacementPlanner::plan(request, m_environment.hardware, cancel);
        if (!plan.ok()) {
            return fail(plan.error());
        }
        const bool isOverflowing = plan.value().useMmap && !plan.value().cpuExpertLayers.isEmpty();
        const bool canBudget = m_environment.flags.contains(QStringLiteral("--moe-cache-mib")) &&
                               m_environment.flags.contains(QStringLiteral("--load-mode")) &&
                               m_environment.flags.contains(QStringLiteral("STRATA_MOE_RAM_MIB")) && !request.perExpert;
        const bool hasLoadOverride =
            std::any_of(m_settings.extraArgs.cbegin(), m_settings.extraArgs.cend(), [](const QString &arg) {
                return arg == QLatin1String("-lm") || arg.startsWith(QLatin1String("--load-mode")) ||
                       arg.startsWith(QLatin1String("--moe-cache"));
            });
        if (!request.ramBudgetMib && isOverflowing && canBudget && !hasLoadOverride && m_environment.hardware.freeRamBytes) {
            // Auto: paging the overflow through mmap exhausts RAM and thrashes (Flash IQ3_XXS read
            // prompts at 13 tok/s against 60). Fill free RAM and stream the rest with direct I/O.
            request.ramBudgetMib = std::numeric_limits<qint64>::max() / constants::MIB;
        }
        if (request.ramBudgetMib && isOverflowing) {
            if (!canBudget) {
                return fail(QStringLiteral("Manual RAM overflow needs a RAM-budget capable llama-server and whole-layer placement. Use Auto or increase RAM allocation."));
            }
            if (hasLoadOverride) {
                return fail(QStringLiteral("Remove load-mode and MoE cache overrides to stream beyond the RAM allocation."));
            }
            request.directCacheMib = 2048;
            // The server divides the cache by tensor split. Leave extra room for staging buffers.
            request.marginMib += 128 + request.directCacheMib / std::max(1, int(request.gpuIds.size()));
            plan = PlacementPlanner::plan(request, m_environment.hardware, cancel);
            if (!plan.ok()) {
                return fail(plan.error());
            }
        }
        for (const QString &line : plan.value().report) {
            log(QStringLiteral("[PLANNER] %1\n").arg(line));
        }
        for (const QString &line : plan.value().warnings) {
            log(QStringLiteral("[PLANNER] WARNING: %1\n").arg(line));
        }
        m_run.plan = plan.value();
        m_run.reserveLastBytes = plan.value().reserveLastBytes;
        return true;
    }

private:
    const RunSettings &m_settings;
    const RunEnvironment &m_environment;
    RunPlan m_run;
};

} // namespace

RunPlan RunPlanner::plan(const RunSettings &settings, const RunEnvironment &environment,
                         const std::atomic<bool> *cancel) {
    RunState state(settings, environment);
    if (state.findDraft() && state.findMmproj()) {
        state.makePlan(cancel);
    }
    return state.run();
}

QString RunPlanner::criticalLine(const QString &error) {
    return QStringLiteral("\n[CRITICAL RUNTIME ERROR]: %1\n").arg(error);
}
