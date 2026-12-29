// SPDX-License-Identifier: MIT
// Offline, current-colour marks like Werk's settings/provider-avatar.tsx.
#include "brands.hpp"
#include <QApplication>
#include <QFile>
#include <QHash>
#include <QIconEngine>
#include <QImage>
#include <QPainter>
#include <QPalette>
#include <QRegularExpression>

namespace werkapp {
void BrandMark::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setPen(palette().color(QPalette::WindowText));
    icon_.paint(&painter,rect().adjusted(2,2,-2,-2));
}
namespace {
constexpr int tile = 96;

class BrandIcon final : public QIconEngine {
public:
    explicit BrandIcon(int index) : index_(index) {}
    QIconEngine* clone() const override { return new BrandIcon(index_); }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        QPixmap result(size);
        result.fill(Qt::transparent);
        QPainter painter(&result);
        painter.setPen(Qt::NoPen); // Use the current theme in the absence of a caller's pen.
        paint(&painter, result.rect(), mode, state);
        return result;
    }
    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override {
        auto result = pixmap(size * scale, mode, state);
        result.setDevicePixelRatio(scale);
        return result;
    }
    void paint(QPainter* p, const QRect& rect, QIcon::Mode mode, QIcon::State) override {
        if (rect.isEmpty()) return;
        const auto role = mode == QIcon::Selected ? QPalette::HighlightedText : QPalette::ButtonText;
        auto ink = p->pen().style() == Qt::NoPen ? QApplication::palette().color(role) : p->pen().color();
        if (mode == QIcon::Disabled) ink.setAlphaF(ink.alphaF() * .5f);
        const int side = qMin(rect.width(), rect.height());
        const int pixels = qBound(1, qRound(side * p->device()->devicePixelRatioF()), tile);
        if (tinted_.width() != pixels || ink != ink_) {
            static const QImage atlas(":/werk/brands/marks.png");
            const int columns = atlas.width() / tile;
            if (!columns) return;
            const auto mask = atlas.copy(index_ % columns * tile, index_ / columns * tile, tile, tile);
            tinted_ = mask.convertToFormat(QImage::Format_ARGB32_Premultiplied)
                          .scaled(pixels, pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            QPainter tint(&tinted_);
            tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
            tint.fillRect(tinted_.rect(), ink);
            ink_ = ink;
        }
        p->save();
        p->setRenderHint(QPainter::SmoothPixmapTransform);
        p->drawImage(QRect(rect.x() + (rect.width() - side) / 2, rect.y() + (rect.height() - side) / 2,
                           side, side), tinted_);
        p->restore();
    }
private:
    int index_;
    QImage tinted_;
    QColor ink_;
};

QString key(QString value) {
    static const QRegularExpression separators("[.\\s_-]+");
    return value.remove(separators).toLower();
}

QIcon mark(const QString& label) {
    if (label.isEmpty()) return {};
    // One row per atlas cell, canonical provider ID followed by spelling and product aliases.
    static const auto indices = [] {
        QHash<QString, int> result;
        QFile file(":/werk/brands/marks.txt");
        if (!file.open(QIODevice::ReadOnly)) return result;
        for (int i = 0; !file.atEnd(); ++i) {
            const auto names = QString::fromLatin1(file.readLine()).split(' ', Qt::SkipEmptyParts);
            for (const auto& name : names) result.insert(key(name), i);
        }
        return result;
    }();
    const int index = indices.value(key(label), -1);
    return index < 0 ? QIcon{} : QIcon(new BrandIcon(index));
}

QIcon family(const QString& model) {
    // Match whole family words, allowing attached version numbers (qwen3, llama4, gpt4o).
    // First family wins for e.g. deepseek-r1-distill-qwen-32b.
    static const QHash<QString, QString> authors{
        {"deepseek", "deepseek"}, {"claude", "anthropic"}, {"sonnet", "anthropic"},
        {"opus", "anthropic"}, {"haiku", "anthropic"}, {"gpt", "openai"}, {"chatgpt", "openai"},
        {"codex", "openai"}, {"o1", "openai"}, {"o3", "openai"}, {"o4", "openai"},
        {"whisper", "openai"}, {"sora", "openai"}, {"gemini", "google"}, {"gemma", "google"},
        {"imagen", "google"}, {"veo", "google"}, {"qwen", "qwen"}, {"qwq", "qwen"}, {"qvq", "qwen"},
        {"llama", "meta"}, {"codellama", "meta"}, {"mistral", "mistral"}, {"mixtral", "mistral"},
        {"ministral", "mistral"}, {"codestral", "mistral"}, {"devstral", "mistral"}, {"pixtral", "mistral"},
        {"grok", "xai"}, {"kimi", "moonshotai"}, {"moonshot", "moonshotai"}, {"minimax", "minimax"},
        {"glm", "zai"}, {"chatglm", "zai"}, {"sonar", "perplexity"}, {"nemotron", "nvidia"},
        {"mimo", "xiaomi"}, {"hunyuan", "tencent"}, {"cohere", "cohere"}, {"longcat", "longcat"}
    };
    static const QRegularExpression words("o[134](?![a-z0-9])|[a-z]+");
    const auto lower = model.toLower();
    auto matches = words.globalMatch(lower);
    while (matches.hasNext()) {
        const auto it = authors.constFind(matches.next().captured());
        if (it != authors.cend()) return mark(it.value());
    }
    return {};
}
} // namespace

QIcon providerIcon(const QString& id, const QString& name) {
    const auto icon = mark(id);
    return icon.isNull() ? mark(name) : icon;
}

QIcon modelIcon(const QString& modelId, const QString& modelName,
                const QString& providerId, const QString& providerName) {
    // Prefer the model over its transport, e.g. fireworks:accounts/fireworks/models/deepseek-v3
    // or "Fireworks AI / DeepSeek V4.1 Flash 1214". Also handle Ollama's model:tag form.
    static const QRegularExpression separators("[/:]");
    const auto ids = modelId.split(separators, Qt::SkipEmptyParts);
    const auto names = modelName.split(separators, Qt::SkipEmptyParts);
    for (const auto& part : {ids.value(ids.size() - 1), names.value(names.size() - 1), modelId, modelName}) {
        if (auto icon = family(part); !icon.isNull()) return icon;
    }
    for (const auto* path : {&ids, &names}) {
        for (auto it = path->crbegin(); it != path->crend(); ++it) {
            if (auto icon = mark(*it); !icon.isNull()) return icon;
        }
    }
    return providerIcon(providerId, providerName);
}
} // namespace werkapp
