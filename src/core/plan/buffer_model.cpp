#include "plan/buffer_model.h"

#include "common/constants.h"

#include <algorithm>

namespace {

constexpr qint64 BYTES_PER_LOGIT = 6;
constexpr qint64 ACTIVATION_FACTOR = 4 * 48;
constexpr qint64 DRAFT_KV_BYTES_PER_TOKEN = 1800;
constexpr qint64 DRAFT_FIXED_BYTES = 512 * constants::MIB;

qint64 orDefault(qint64 value, qint64 fallback) {
    return value != 0 ? value : fallback;
}

// qwen4exp's sparse-attention indexer scratch, per context token: 8 bytes for each micro-batch row
// plus a fixed part. Measured on Qwen4-35B-A3B (-fa on, -lm none): ctx x ub from 64K x 512 to
// 1M x 2048 fits ctx * (8 * ub + 583) within 0.3 %; the generic 6 bytes/cell left 1M x 2048 4.5 GiB
// short (OOM). Other indexer models keep the generic estimate, which their goldens were recorded with.
constexpr qint64 QWEN4_INDEXER_BYTES_PER_CELL = 8;
constexpr qint64 QWEN4_INDEXER_BYTES_PER_TOKEN = 640;

qint64 indexerScoreBytes(const ModelLayout &layout, qint64 microBatch, qint64 contextSize) {
    if (!layout.hasIndexer) {
        return 0;
    }
    if (layout.arch == QLatin1String("qwen4exp")) {
        return contextSize * (microBatch * QWEN4_INDEXER_BYTES_PER_CELL + QWEN4_INDEXER_BYTES_PER_TOKEN);
    }
    if (layout.arch == QLatin1String("nemochonk")) {
        // With Strata's tensor overrides at 1M, CUDA reserved 1476 MiB at ub128
        // and 5903 MiB at ub512. Host expert placement raised ub128 to 1822 MiB.
        // Allow 12 bytes per score cell plus staging on each participating GPU.
        const qint64 padded = (contextSize + 255) / 256 * 256;
        return padded * (12 * microBatch + 384);
    }
    return microBatch * contextSize * BYTES_PER_LOGIT;
}

} // namespace

qint64 BufferModel::computeBufferBytes(const ModelLayout &layout, qint64 microBatch, bool isOutputGpu,
                                       qint64 contextSize) {
    const qint64 activations =
        microBatch * orDefault(layout.embeddingLength, constants::DEFAULT_EMBEDDING_LENGTH) * ACTIVATION_FACTOR;
    const qint64 logits =
        isOutputGpu ? microBatch * orDefault(layout.vocabSize, constants::DEFAULT_VOCAB_SIZE) * BYTES_PER_LOGIT : 0;
    return activations + std::max(logits, indexerScoreBytes(layout, microBatch, contextSize));
}

qint64 BufferModel::draftReserveBytes(const ModelLayout &layout, qint64 draftFileBytes, qint64 microBatch,
                                      qint64 contextSize) {
    const qint64 logits = microBatch * orDefault(layout.vocabSize, constants::DEFAULT_VOCAB_SIZE) * BYTES_PER_LOGIT;
    return draftFileBytes + std::max(logits, indexerScoreBytes(layout, microBatch, contextSize)) +
           contextSize * DRAFT_KV_BYTES_PER_TOKEN + DRAFT_FIXED_BYTES;
}

qint64 BufferModel::layerCacheBytes(const ModelLayout &layout, int layer, qint64 contextSize, int recurrentSets) {
    const qint64 attention = layout.kvBytesPerToken.value(layer);
    if (attention == 0) {
        return layout.recurrentStateBytes * recurrentSets;
    }
    return (attention + layout.indexerCacheBytesPerToken) * contextSize;
}
