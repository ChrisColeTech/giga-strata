#pragma once

#include "plan_job.h"

// The live view of an MLX model (docs/08 section 5): MLX loads the whole model into unified
// memory, so instead of a GPU/RAM/SSD plan it reports the fit check. Runs where PlanJob runs (a
// worker), on the same input. modelInfo carries engine "MLX", the config's facts and the fit
// figures; summary is the fit line.
class MlxFitJob {
public:
    static PlanJobResult run(const PlanJobInput &input);
};
