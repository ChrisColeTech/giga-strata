#pragma once

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

// Small MLX model folders for scanner and reader tests: a config.json and placeholder
// *.safetensors of a chosen size (never loaded, only measured).
class MlxFolder {
public:
    // Writes `config` and one weights file per entry of `weightBytes`; returns the folder.
    static QString write(const QString &folder, const QJsonObject &config, const QList<qint64> &weightBytes) {
        QDir().mkpath(folder);
        QFile file(QDir(folder).filePath(QStringLiteral("config.json")));
        if (file.open(QIODevice::WriteOnly)) {
            file.write(QJsonDocument(config).toJson());
        }
        const int count = int(weightBytes.size());
        for (int at = 0; at < count; ++at) {
            const QString name = count == 1 ? QStringLiteral("model.safetensors")
                                            : QStringLiteral("model-%1-of-%2.safetensors")
                                                  .arg(at + 1, 5, 10, QLatin1Char('0'))
                                                  .arg(count, 5, 10, QLatin1Char('0'));
            QFile weights(QDir(folder).filePath(name));
            if (weights.open(QIODevice::WriteOnly)) {
                weights.write(QByteArray(int(weightBytes[at]), '\0'));
            }
        }
        return QDir::toNativeSeparators(folder);
    }

    // A 4-bit dense model like lmstudio-community/Qwen2.5-0.5B-Instruct-MLX-4bit.
    static QJsonObject denseQuantized() {
        return QJsonObject{{QStringLiteral("model_type"), QStringLiteral("qwen2")},
                           {QStringLiteral("num_hidden_layers"), 24},
                           {QStringLiteral("num_attention_heads"), 14},
                           {QStringLiteral("num_key_value_heads"), 2},
                           {QStringLiteral("hidden_size"), 896},
                           {QStringLiteral("quantization"),
                            QJsonObject{{QStringLiteral("group_size"), 64}, {QStringLiteral("bits"), 4}}}};
    }

    // A mixed 4/8-bit vision MoE like AtomicChat/Qwen4-35B-A3B-Uncensored-MLX-AD-4bit: text_config,
    // 256 experts, a full-attention layer every 4th, per-layer quantization overrides.
    static QJsonObject mixedMoe() {
        const QJsonObject text{{QStringLiteral("model_type"), QStringLiteral("qwen4_moe_text")},
                               {QStringLiteral("num_hidden_layers"), 40},
                               {QStringLiteral("num_attention_heads"), 16},
                               {QStringLiteral("num_key_value_heads"), 2},
                               {QStringLiteral("head_dim"), 256},
                               {QStringLiteral("full_attention_interval"), 4},
                               {QStringLiteral("num_experts"), 256}};
        const QJsonObject override8{{QStringLiteral("group_size"), 64}, {QStringLiteral("bits"), 8}};
        const QJsonObject quantization{{QStringLiteral("group_size"), 64},
                                       {QStringLiteral("bits"), 4},
                                       {QStringLiteral("mode"), QStringLiteral("affine")},
                                       {QStringLiteral("language_model.model.layers.0.mlp.gate"), override8}};
        return QJsonObject{{QStringLiteral("model_type"), QStringLiteral("qwen4_moe")},
                           {QStringLiteral("text_config"), text},
                           {QStringLiteral("vision_config"), QJsonObject{{QStringLiteral("depth"), 27}}},
                           {QStringLiteral("quantization"), quantization},
                           {QStringLiteral("quantization_config"), quantization}};
    }
};
