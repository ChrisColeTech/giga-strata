#include "mlx/mlx_model_reader.h"

#include "gguf/model_source.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <set>

namespace {

// Mixed-precision checkpoints list a quantization entry per layer; 300 KB is typical, so this
// bounds a malformed file, not a real one.
constexpr qint64 CONFIG_MAX_BYTES = 64LL << 20;

QString childPath(const QString &folder, const QString &name) {
    return QDir::toNativeSeparators(QDir(folder).filePath(name));
}

std::optional<QJsonObject> readConfig(const ModelSource &source, const QString &folder) {
    const auto bytes = source.readPrefix(childPath(folder, QStringLiteral("config.json")), CONFIG_MAX_BYTES);
    if (!bytes) {
        return std::nullopt;
    }
    const QJsonDocument document = QJsonDocument::fromJson(*bytes);
    return document.isObject() ? std::optional<QJsonObject>(document.object()) : std::nullopt;
}

int firstInt(const QJsonObject &config, std::initializer_list<const char *> keys) {
    for (const char *key : keys) {
        const int value = config.value(QLatin1String(key)).toInt();
        if (value > 0) {
            return value;
        }
    }
    return 0;
}

// The quantization MLX wrote ("quantization"; older converters also mirror it as
// "quantization_config"): base bits plus per-layer overrides, so "MLX 4/8-bit" for a mixed one.
QString quantOf(const QJsonObject &config, const QJsonObject &text) {
    QJsonObject quantization = config.value(QStringLiteral("quantization")).toObject();
    if (quantization.isEmpty()) {
        quantization = config.value(QStringLiteral("quantization_config")).toObject();
    }
    const QString mode = quantization.value(QStringLiteral("mode")).toString();
    if (!mode.isEmpty() && mode != QLatin1String("affine")) {
        return QStringLiteral("MLX ") + mode.toUpper();
    }
    std::set<double> bits;
    if (quantization.value(QStringLiteral("bits")).isDouble()) {
        bits.insert(quantization.value(QStringLiteral("bits")).toDouble());
    }
    for (const QJsonValue &entry : quantization) {
        if (entry.isObject() && entry.toObject().value(QStringLiteral("bits")).isDouble()) {
            bits.insert(entry.toObject().value(QStringLiteral("bits")).toDouble());
        }
    }
    if (bits.empty()) {
        const QString method = quantization.value(QStringLiteral("quant_method")).toString();
        const QString dtype = config.value(QStringLiteral("torch_dtype"))
                                  .toString(config.value(QStringLiteral("dtype"))
                                                .toString(text.value(QStringLiteral("dtype")).toString()));
        return (method.isEmpty() ? dtype : method).toUpper();
    }
    QStringList parts;
    for (const double each : bits) {
        parts.append(QString::number(each));
    }
    return QStringLiteral("MLX %1-bit").arg(parts.join(u'/'));
}

// Hybrid models (Qwen3-Next, Qwen3.5/4) keep a KV cache only in their full-attention layers;
// the linear-attention ones hold a fixed-size state.
int kvLayersOf(const QJsonObject &text) {
    const int layers = firstInt(text, {"num_hidden_layers", "n_layers"});
    const QJsonArray types = text.value(QStringLiteral("layer_types")).toArray();
    if (!types.isEmpty()) {
        return int(std::count_if(types.begin(), types.end(), [](const QJsonValue &type) {
            return type.toString().endsWith(QLatin1String("attention")) &&
                   !type.toString().startsWith(QLatin1String("linear"));
        }));
    }
    const int interval = text.value(QStringLiteral("full_attention_interval")).toInt();
    return interval > 1 ? layers / interval : layers;
}

}  // namespace

Result<MlxModelInfo> MlxModelReader::read(const ModelSource &source, const QString &folder) {
    const auto config = readConfig(source, folder);
    if (!config) {
        return Result<MlxModelInfo>::failure(QStringLiteral("%1 has no readable config.json.").arg(folder));
    }
    MlxModelInfo info;
    const QStringList weights = source.listFiles(folder, QStringLiteral("*.safetensors"), false);
    for (const QString &file : weights) {
        info.weightBytes += source.fileSize(file).value_or(0);
    }
    info.files = int(weights.size());
    if (info.files == 0) {
        return Result<MlxModelInfo>::failure(QStringLiteral("%1 has no *.safetensors weights.").arg(folder));
    }
    info.firstWeightsModifiedNs = source.modifiedTimeNs(weights.constFirst()).value_or(0);
    const QJsonObject text = config->value(QStringLiteral("text_config")).toObject().isEmpty()
                                 ? *config
                                 : config->value(QStringLiteral("text_config")).toObject();
    info.modelType = config->value(QStringLiteral("model_type"))
                         .toString(config->value(QStringLiteral("speculators_model_type")).toString());
    info.quant = quantOf(*config, text);
    info.experts = firstInt(text, {"num_experts", "n_routed_experts", "num_local_experts"});
    info.hasVision = config->value(QStringLiteral("vision_config")).isObject();
    info.hasCustomCode = !config->value(QStringLiteral("model_file")).toString().isEmpty();
    const int heads = firstInt(text, {"num_attention_heads", "n_heads"});
    info.kvLayers = kvLayersOf(text);
    info.kvHeads = firstInt(text, {"num_key_value_heads", "n_kv_heads"});
    info.kvHeads = info.kvHeads > 0 ? info.kvHeads : heads;
    info.headDim = firstInt(text, {"head_dim"});
    if (info.headDim == 0 && heads > 0) {
        info.headDim = text.value(QStringLiteral("hidden_size")).toInt() / heads;
    }
    return Result<MlxModelInfo>::success(info);
}

bool MlxModelReader::isMlxFolder(const ModelSource &source, const QString &folder) {
    const auto config = readConfig(source, folder);
    if (!config || source.listFiles(folder, QStringLiteral("*.safetensors"), false).isEmpty()) {
        return false;
    }
    const bool isQuantizedForMlx =
        config->value(QStringLiteral("quantization")).isObject() ||
        config->value(QStringLiteral("quantization_config")).toObject().contains(QStringLiteral("group_size"));
    return isQuantizedForMlx || source.listFiles(folder, QStringLiteral("*.gguf"), false).isEmpty();
}
