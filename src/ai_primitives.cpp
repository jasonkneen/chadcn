// SPDX-License-Identifier: MIT
// Design source: shadcn-ui/ui @ 7d685c2 (commit 4233ed1: trace, code-block and shimmer).
#include <shadcn/ai.hpp>

#include "accessibility.hpp"
#include "animation_repaint.hpp"
#include "code_font.hpp"
#include "focus_ring.hpp"
#include "glyphs.hpp"
#include "kept_colour.hpp"
#include "scrollbar_style.hpp"

#include <QAbstractTextDocumentLayout>
#include <QAccessible>
#include <QApplication>
#include <QClipboard>
#include <QEasingCurve>
#include <QEnterEvent>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QPointer>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace shadcn {

namespace {

const Style* installedStyle(const QWidget& widget) {
    if (const auto* style = Style::resolve(widget)) return style;
    if (qApp) return qobject_cast<const Style*>(qApp->style());
    return nullptr;
}

const Theme& themeFor(const QWidget& widget) {
    if (const auto* style = installedStyle(widget)) return style->theme();
    static const auto fallback = Theme::neutral();
    return fallback;
}

bool reducedMotion(const QWidget& widget) {
    if (const auto* style = installedStyle(widget))
        return style->motion() == MotionPolicy::Reduced;
    return false;
}

QColor colour(const QWidget& widget, Role role) {
    const auto c = themeFor(widget).color(role);
    return QColor::fromRgbF(static_cast<float>(c.r), static_cast<float>(c.g),
                            static_cast<float>(c.b), static_cast<float>(c.a));
}

QColor withAlpha(QColor c, double factor) {
    c.setAlphaF(static_cast<float>(std::clamp(static_cast<double>(c.alphaF()) * factor, 0.0, 1.0)));
    return c;
}

double radius(const QWidget& widget) {
    return std::max(0.0, themeFor(widget).radius() - 2.0);
}

void rounded(QPainter& painter, const QRectF& rect, double cornerRadius,
             const QColor& fill, const QColor& border = QColor(Qt::transparent),
             double width = 1.0) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(fill);
    painter.setPen(border.alpha() == 0 ? Qt::NoPen : QPen(border, width));
    const auto clamped = std::min(cornerRadius, std::min(rect.width(), rect.height()) / 2.0);
    painter.drawRoundedRect(rect, clamped, clamped);
}

void announcePolite(QObject* object, const QString& message) {
    if (object) detail::speak(*object, message);
}

void paintGlyph(QPainter& painter, const QRectF& bounds, TraceGlyph glyph,
                const QColor& color, double rotationDeg = 0.0) {
    if (glyph == TraceGlyph::None) return;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const auto center = bounds.center();
    painter.translate(center);
    if (std::abs(rotationDeg) > 0.01) painter.rotate(rotationDeg);
    const auto side = std::min(bounds.width(), bounds.height());
    const auto scale = side / 24.0;
    painter.scale(scale, scale);
    painter.translate(-12.0, -12.0);
    painter.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);

    QPainterPath path;
    switch (glyph) {
    case TraceGlyph::None:
        break;
    case TraceGlyph::Sparkle:
        path.moveTo(12, 3);
        path.quadTo(13, 10, 21, 12);
        path.quadTo(13, 14, 12, 21);
        path.quadTo(11, 14, 3, 12);
        path.quadTo(11, 10, 12, 3);
        break;
    case TraceGlyph::Terminal:
        path.moveTo(4, 17);
        path.lineTo(10, 11);
        path.lineTo(4, 5);
        path.moveTo(12, 19);
        path.lineTo(20, 19);
        break;
    case TraceGlyph::Search:
        path.addEllipse(QPointF(11, 11), 7, 7);
        path.moveTo(16.2, 16.2);
        path.lineTo(21, 21);
        break;
    case TraceGlyph::Globe:
        path.addEllipse(QPointF(12, 12), 9, 9);
        path.addEllipse(QPointF(12, 12), 4, 9);
        path.moveTo(3.5, 9);
        path.lineTo(20.5, 9);
        path.moveTo(3.5, 15);
        path.lineTo(20.5, 15);
        break;
    case TraceGlyph::Check:
        path.moveTo(5, 13);
        path.lineTo(10, 18);
        path.lineTo(19, 6);
        break;
    case TraceGlyph::Circle:
        path.addEllipse(QPointF(12, 12), 8, 8);
        break;
    case TraceGlyph::Alert:
        path.addEllipse(QPointF(12, 12), 9, 9);
        path.moveTo(12, 8);
        path.lineTo(12, 13);
        path.moveTo(12, 16.5);
        path.lineTo(12, 16.6);
        break;
    case TraceGlyph::CircleX:
        path.addEllipse(QPointF(12, 12), 10, 10);
        path.moveTo(15, 9);
        path.lineTo(9, 15);
        path.moveTo(9, 9);
        path.lineTo(15, 15);
        break;
    case TraceGlyph::CircleCheck:
        path.addEllipse(QPointF(12, 12), 10, 10);
        path.moveTo(9, 12);
        path.lineTo(11, 14);
        path.lineTo(15, 10);
        break;
    case TraceGlyph::CircleDot:
        path.addEllipse(QPointF(12, 12), 10, 10);
        path.addEllipse(QPointF(12, 12), 1, 1);
        break;
    case TraceGlyph::CircleDashed:
        for (int i = 0; i < 8; ++i) {
            path.arcMoveTo(QRectF(2, 2, 20, 20), i * 45.0 + 12.0);
            path.arcTo(QRectF(2, 2, 20, 20), i * 45.0 + 12.0, 21.0);
        }
        break;
    case TraceGlyph::Pencil:
        path.moveTo(21.2, 6.8);
        path.cubicTo(22.3, 5.7, 22.3, 3.9, 21.2, 2.8);
        path.cubicTo(20.1, 1.7, 18.3, 1.7, 17.2, 2.8);
        path.lineTo(3.8, 16.2);
        path.lineTo(2, 22);
        path.lineTo(7.8, 20.2);
        path.closeSubpath();
        path.moveTo(15, 5);
        path.lineTo(19, 9);
        break;
    case TraceGlyph::Trash:
        path.moveTo(3, 6);
        path.lineTo(21, 6);
        path.moveTo(19, 6);
        path.lineTo(19, 20);
        path.quadTo(19, 22, 17, 22);
        path.lineTo(7, 22);
        path.quadTo(5, 22, 5, 20);
        path.lineTo(5, 6);
        path.moveTo(8, 6);
        path.lineTo(8, 4);
        path.quadTo(8, 2, 10, 2);
        path.lineTo(14, 2);
        path.quadTo(16, 2, 16, 4);
        path.lineTo(16, 6);
        path.moveTo(10, 11);
        path.lineTo(10, 17);
        path.moveTo(14, 11);
        path.lineTo(14, 17);
        break;
    case TraceGlyph::Cross:
        path.moveTo(18, 6);
        path.lineTo(6, 18);
        path.moveTo(6, 6);
        path.lineTo(18, 18);
        break;
    case TraceGlyph::Flask:
        path.moveTo(8.5, 2);
        path.lineTo(15.5, 2);
        path.moveTo(10, 2);
        path.lineTo(10, 8.5);
        path.lineTo(4, 20);
        path.quadTo(4, 22, 6, 22);
        path.lineTo(18, 22);
        path.quadTo(20, 22, 20, 20);
        path.lineTo(14, 8.5);
        path.lineTo(14, 2);
        path.moveTo(7, 15);
        path.lineTo(17, 15);
        break;
    case TraceGlyph::Route:
        path.addEllipse(QPointF(6, 19), 3, 3);
        path.addEllipse(QPointF(18, 5), 3, 3);
        path.moveTo(9, 19);
        path.lineTo(17.5, 19);
        path.arcTo(QRectF(14, 12, 7, 7), -90, 180);
        path.lineTo(6.5, 12);
        path.arcTo(QRectF(3, 5, 7, 7), 270, -180);
        path.lineTo(15, 5);
        break;
    case TraceGlyph::FileCode:
        path.moveTo(14, 2);
        path.lineTo(6, 2);
        path.lineTo(6, 22);
        path.lineTo(18, 22);
        path.lineTo(18, 6);
        path.closeSubpath();
        path.moveTo(10, 13);
        path.lineTo(8, 15);
        path.lineTo(10, 17);
        path.moveTo(14, 13);
        path.lineTo(16, 15);
        path.lineTo(14, 17);
        break;
    case TraceGlyph::Layers:
        path.moveTo(12, 3);
        path.lineTo(21, 8);
        path.lineTo(12, 13);
        path.lineTo(3, 8);
        path.closeSubpath();
        path.moveTo(3, 12.5);
        path.lineTo(12, 17.5);
        path.lineTo(21, 12.5);
        path.moveTo(3, 16.5);
        path.lineTo(12, 21.5);
        path.lineTo(21, 16.5);
        break;
    case TraceGlyph::GitCommit:
        path.addEllipse(QPointF(12, 12), 3.5, 3.5);
        path.moveTo(3, 12);
        path.lineTo(8.5, 12);
        path.moveTo(15.5, 12);
        path.lineTo(21, 12);
        break;
    case TraceGlyph::ListChecks:
        path.moveTo(3, 6);
        path.lineTo(5, 8);
        path.lineTo(8, 5);
        path.moveTo(11, 6.5);
        path.lineTo(21, 6.5);
        path.moveTo(3, 12);
        path.lineTo(5, 14);
        path.lineTo(8, 11);
        path.moveTo(11, 12.5);
        path.lineTo(21, 12.5);
        path.moveTo(3, 18);
        path.lineTo(5, 20);
        path.lineTo(8, 17);
        path.moveTo(11, 18.5);
        path.lineTo(21, 18.5);
        break;
    case TraceGlyph::ListTodo:
        path.addRoundedRect(QRectF(3, 5, 6, 6), 1, 1);
        path.moveTo(3, 17);
        path.lineTo(5, 19);
        path.lineTo(9, 15);
        path.moveTo(13, 6);
        path.lineTo(21, 6);
        path.moveTo(13, 12);
        path.lineTo(21, 12);
        path.moveTo(13, 18);
        path.lineTo(21, 18);
        break;
    case TraceGlyph::Code:
        path.moveTo(16, 18);
        path.lineTo(22, 12);
        path.lineTo(16, 6);
        path.moveTo(8, 6);
        path.lineTo(2, 12);
        path.lineTo(8, 18);
        break;
    case TraceGlyph::Clock:
        path.addEllipse(QPointF(12, 12), 10, 10);
        path.moveTo(12, 6);
        path.lineTo(12, 12);
        path.lineTo(16, 14);
        break;
    case TraceGlyph::ChevronDown:
        path.moveTo(6, 9);
        path.lineTo(12, 15);
        path.lineTo(18, 9);
        break;
    case TraceGlyph::ChevronsUpDown:
        path.moveTo(7, 15);
        path.lineTo(12, 20);
        path.lineTo(17, 15);
        path.moveTo(7, 9);
        path.lineTo(12, 4);
        path.lineTo(17, 9);
        break;
    case TraceGlyph::Pause:
        path.addRoundedRect(QRectF(5, 3, 5, 18), 1, 1);
        path.addRoundedRect(QRectF(14, 3, 5, 18), 1, 1);
        break;
    case TraceGlyph::SeekBackward:
        path.arcMoveTo(QRectF(3, 3, 18, 18), 180);
        path.arcTo(QRectF(3, 3, 18, 18), 180, 311);
        path.lineTo(3, 8);
        path.moveTo(3, 3);
        path.lineTo(3, 8);
        path.lineTo(8, 8);
        break;
    case TraceGlyph::SeekForward:
        path.arcMoveTo(QRectF(3, 3, 18, 18), 0);
        path.arcTo(QRectF(3, 3, 18, 18), 0, -311);
        path.lineTo(21, 8);
        path.moveTo(21, 3);
        path.lineTo(21, 8);
        path.lineTo(16, 8);
        break;
    case TraceGlyph::Volume:
    case TraceGlyph::VolumeLow:
    case TraceGlyph::VolumeOff:
        path.moveTo(11, 5);
        path.lineTo(6, 9);
        path.lineTo(2, 9);
        path.lineTo(2, 15);
        path.lineTo(6, 15);
        path.lineTo(11, 19);
        path.closeSubpath();
        if (glyph != TraceGlyph::VolumeOff) {
            path.arcMoveTo(QRectF(7, 7, 10, 10), 45);
            path.arcTo(QRectF(7, 7, 10, 10), 45, -90);
            if (glyph == TraceGlyph::VolumeLow) break;
            path.arcMoveTo(QRectF(2, 2, 20, 20), 45);
            path.arcTo(QRectF(2, 2, 20, 20), 45, -90);
        } else {
            path.moveTo(22, 9);
            path.lineTo(16, 15);
            path.moveTo(16, 9);
            path.lineTo(22, 15);
        }
        break;
    case TraceGlyph::Bot:
        path.addRoundedRect(QRectF(4, 8, 16, 12), 3, 3);
        path.moveTo(12, 4);
        path.lineTo(12, 8);
        path.moveTo(9, 13.5);
        path.lineTo(9, 14.5);
        path.moveTo(15, 13.5);
        path.lineTo(15, 14.5);
        path.moveTo(2, 14);
        path.lineTo(4, 14);
        path.moveTo(20, 14);
        path.lineTo(22, 14);
        break;
    case TraceGlyph::ChevronRight:
        path.moveTo(9, 18);
        path.lineTo(15, 12);
        path.lineTo(9, 6);
        break;
    case TraceGlyph::ArrowUpRight:
        path.moveTo(7, 17);
        path.lineTo(17, 7);
        path.moveTo(8, 7);
        path.lineTo(17, 7);
        path.lineTo(17, 16);
        break;
    case TraceGlyph::Folder:
        path.moveTo(3, 7);
        path.lineTo(9, 7);
        path.lineTo(11, 9);
        path.lineTo(21, 9);
        path.lineTo(21, 19);
        path.lineTo(3, 19);
        path.closeSubpath();
        break;
    case TraceGlyph::File:
        path.moveTo(14, 2);
        path.lineTo(6, 2);
        path.lineTo(6, 22);
        path.lineTo(18, 22);
        path.lineTo(18, 6);
        path.closeSubpath();
        path.moveTo(14, 2);
        path.lineTo(14, 6);
        path.lineTo(18, 6);
        break;
    case TraceGlyph::Wrench:
        path.moveTo(14.7, 6.3);
        path.lineTo(17.7, 9.3);
        path.moveTo(15, 4);
        path.lineTo(9, 10);
        path.lineTo(4, 15);
        path.lineTo(9, 20);
        path.lineTo(14, 15);
        path.lineTo(20, 9);
        break;
    case TraceGlyph::Play:
        path.moveTo(6, 4);
        path.lineTo(20, 12);
        path.lineTo(6, 20);
        path.closeSubpath();
        break;
    case TraceGlyph::Shield:
        path.moveTo(12, 3);
        path.lineTo(20, 6);
        path.lineTo(20, 12);
        path.quadTo(20, 18, 12, 21);
        path.quadTo(4, 18, 4, 12);
        path.lineTo(4, 6);
        path.closeSubpath();
        break;
    }
    painter.drawPath(path);
    painter.restore();
}

/// Lightweight theme-aware syntax highlighter supporting common languages without external deps.
class SimpleCodeHighlighter final : public QSyntaxHighlighter {
public:
    explicit SimpleCodeHighlighter(QTextDocument* doc, const QWidget* owner)
        : QSyntaxHighlighter(doc), owner_(owner) {}

    void setLanguage(const QString& language) {
        const auto normalized = language.trimmed().toLower();
        if (language_ == normalized) return;
        language_ = normalized;
        rebuildRules();
        rehighlight();
    }

    void refreshColors() {
        rebuildRules();
        rehighlight();
    }

protected:
    void highlightBlock(const QString& text) override {
        if (language_ == QStringLiteral("diff")) {
            if (text.startsWith(QLatin1Char('+'))) setFormat(0, static_cast<int>(text.size()), fmtAdded_);
            else if (text.startsWith(QLatin1Char('-'))) setFormat(0, static_cast<int>(text.size()), fmtRemoved_);
            else if (text.startsWith(QStringLiteral("@@"))) setFormat(0, static_cast<int>(text.size()), fmtKeyword_);
            return;
        }
        for (const auto& rule : rules_) {
            auto it = rule.pattern.globalMatch(text);
            while (it.hasNext()) {
                const auto match = it.next();
                setFormat(static_cast<int>(match.capturedStart()),
                          static_cast<int>(match.capturedLength()), rule.format);
            }
        }
    }

private:
    struct Rule {
        QRegularExpression pattern;
        QTextCharFormat format;
    };

    void rebuildRules() {
        rules_.clear();
        const auto dark = owner_ && themeFor(*owner_).mode() == ColorMode::Dark;

        QTextCharFormat fmtKeyword;
        fmtKeyword.setForeground(dark ? QColor(QStringLiteral("#c084fc")) : QColor(QStringLiteral("#7c3aed")));
        QTextCharFormat fmtString;
        fmtString.setForeground(dark ? QColor(QStringLiteral("#86efac")) : QColor(QStringLiteral("#15803d")));
        QTextCharFormat fmtComment;
        fmtComment.setForeground(owner_ ? colour(*owner_, Role::MutedForeground) : QColor(QStringLiteral("#6b7280")));
        fmtComment.setFontItalic(true);
        QTextCharFormat fmtNumber;
        fmtNumber.setForeground(dark ? QColor(QStringLiteral("#fdba74")) : QColor(QStringLiteral("#c2410c")));
        QTextCharFormat fmtType;
        fmtType.setForeground(dark ? QColor(QStringLiteral("#7dd3fc")) : QColor(QStringLiteral("#0369a1")));
        QTextCharFormat fmtFunc;
        fmtFunc.setForeground(dark ? QColor(QStringLiteral("#93c5fd")) : QColor(QStringLiteral("#1d4ed8")));

        fmtAdded_.setForeground(dark ? QColor(QStringLiteral("#86efac")) : QColor(QStringLiteral("#15803d")));
        fmtRemoved_.setForeground(dark ? QColor(QStringLiteral("#fca5a5")) : QColor(QStringLiteral("#b91c1c")));
        fmtKeyword_ = fmtKeyword;

        if (language_.isEmpty() || language_ == QStringLiteral("text") ||
            language_ == QStringLiteral("plain") || language_ == QStringLiteral("txt")) {
            return;
        }

        const auto isJson = language_ == QStringLiteral("json");
        const auto isShell = language_ == QStringLiteral("bash") || language_ == QStringLiteral("sh") ||
                             language_ == QStringLiteral("zsh") || language_ == QStringLiteral("shell");
        const auto isPython = language_ == QStringLiteral("py") || language_ == QStringLiteral("python");
        const auto isCpp = language_ == QStringLiteral("cpp") || language_ == QStringLiteral("c++") ||
                           language_ == QStringLiteral("c") || language_ == QStringLiteral("hpp") ||
                           language_ == QStringLiteral("h") || language_ == QStringLiteral("rust") ||
                           language_ == QStringLiteral("rs") || language_ == QStringLiteral("go");

        if (isJson) {
            rules_.push_back({QRegularExpression(QStringLiteral(R"(\"(?:\\.|[^\"\\])*\"\s*(?=:))")), fmtType});
            rules_.push_back({QRegularExpression(QStringLiteral(R"(:\s*\"(?:\\.|[^\"\\])*\")")), fmtString});
            rules_.push_back({QRegularExpression(QStringLiteral(R"(\b(?:true|false|null)\b)")), fmtKeyword});
            rules_.push_back({QRegularExpression(QStringLiteral(R"(-?\b\d+(?:\.\d+)?(?:[eE][+-]?\d+)?\b)")), fmtNumber});
            return;
        }

        QStringList keywords;
        if (isPython) {
            keywords = {QStringLiteral("def"), QStringLiteral("class"), QStringLiteral("return"),
                        QStringLiteral("import"), QStringLiteral("from"), QStringLiteral("as"),
                        QStringLiteral("if"), QStringLiteral("elif"), QStringLiteral("else"),
                        QStringLiteral("for"), QStringLiteral("while"), QStringLiteral("in"),
                        QStringLiteral("True"), QStringLiteral("False"), QStringLiteral("None"),
                        QStringLiteral("and"), QStringLiteral("or"), QStringLiteral("not"),
                        QStringLiteral("async"), QStringLiteral("await"), QStringLiteral("with"),
                        QStringLiteral("try"), QStringLiteral("except"), QStringLiteral("raise")};
        } else if (isShell) {
            keywords = {QStringLiteral("echo"), QStringLiteral("cd"), QStringLiteral("export"),
                        QStringLiteral("if"), QStringLiteral("then"), QStringLiteral("else"),
                        QStringLiteral("fi"), QStringLiteral("for"), QStringLiteral("do"),
                        QStringLiteral("done"), QStringLiteral("npm"), QStringLiteral("npx"),
                        QStringLiteral("pnpm"), QStringLiteral("cmake"), QStringLiteral("ctest"),
                        QStringLiteral("git"), QStringLiteral("cargo")};
        } else if (isCpp) {
            keywords = {QStringLiteral("auto"), QStringLiteral("bool"), QStringLiteral("char"),
                        QStringLiteral("class"), QStringLiteral("const"), QStringLiteral("constexpr"),
                        QStringLiteral("double"), QStringLiteral("else"), QStringLiteral("enum"),
                        QStringLiteral("explicit"), QStringLiteral("false"), QStringLiteral("float"),
                        QStringLiteral("fn"), QStringLiteral("for"), QStringLiteral("func"),
                        QStringLiteral("if"), QStringLiteral("include"), QStringLiteral("int"),
                        QStringLiteral("let"), QStringLiteral("namespace"), QStringLiteral("new"),
                        QStringLiteral("nullptr"), QStringLiteral("override"), QStringLiteral("public"),
                        QStringLiteral("private"), QStringLiteral("return"), QStringLiteral("struct"),
                        QStringLiteral("template"), QStringLiteral("true"), QStringLiteral("typename"),
                        QStringLiteral("using"), QStringLiteral("void"), QStringLiteral("while")};
        } else {
            keywords = {QStringLiteral("async"), QStringLiteral("await"), QStringLiteral("const"),
                        QStringLiteral("default"), QStringLiteral("else"), QStringLiteral("export"),
                        QStringLiteral("false"), QStringLiteral("for"), QStringLiteral("from"),
                        QStringLiteral("function"), QStringLiteral("if"), QStringLiteral("import"),
                        QStringLiteral("interface"), QStringLiteral("let"), QStringLiteral("new"),
                        QStringLiteral("null"), QStringLiteral("return"), QStringLiteral("switch"),
                        QStringLiteral("true"), QStringLiteral("type"), QStringLiteral("undefined"),
                        QStringLiteral("var"), QStringLiteral("while")};
        }

        const auto joined = QStringLiteral("\\b(?:%1)\\b").arg(keywords.join(QLatin1Char('|')));
        rules_.push_back({QRegularExpression(QStringLiteral(R"(\b[A-Z][A-Za-z0-9_]*\b)")), fmtType});
        rules_.push_back({QRegularExpression(QStringLiteral(R"(\b[a-zA-Z_][A-Za-z0-9_]*(?=\s*\())")), fmtFunc});
        rules_.push_back({QRegularExpression(joined), fmtKeyword});
        rules_.push_back({QRegularExpression(QStringLiteral(R"(\b\d+(?:\.\d+)?\b)")), fmtNumber});
        rules_.push_back({QRegularExpression(QStringLiteral(R"(\"(?:\\.|[^\"\\])*\"|'(?:\\.|[^'\\])*'|`[^`]*`)")), fmtString});
        if (isPython || isShell) {
            rules_.push_back({QRegularExpression(QStringLiteral(R"(#[^\n]*)")), fmtComment});
        } else {
            rules_.push_back({QRegularExpression(QStringLiteral(R"(//[^\n]*)")), fmtComment});
        }
    }

    const QWidget* owner_;
    QString language_;
    QList<Rule> rules_;
    QTextCharFormat fmtAdded_;
    QTextCharFormat fmtRemoved_;
    QTextCharFormat fmtKeyword_;
};

} // namespace

// Helper gutter widget for CodeBlockContent.
class CodeBlockGutter final : public QWidget {
public:
    explicit CodeBlockGutter(CodeBlockContent* editor) : QWidget(editor), editor_(editor) {}
    QSize sizeHint() const override { return {editor_->gutterWidth(), 0}; }

protected:
    void paintEvent(QPaintEvent* event) override { editor_->paintGutter(event); }

private:
    CodeBlockContent* editor_;
};

// ============================================================================
// ShimmerLabel
// ============================================================================

ShimmerLabel::ShimmerLabel(const QString& text, QWidget* parent)
    : QWidget(parent), text_(text) {
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    timer_.setInterval(33);
    connect(&timer_, &QTimer::timeout, this, [this] {
        if (!clock_.isValid() || duration_ <= 0) return;
        const double elapsed = static_cast<double>(clock_.elapsed());
        const double progress = elapsed / static_cast<double>(duration_);
        if (playOnce_ && progress >= 1.0) {
            phase_ = 1.0;
            timer_.stop();
            update();
            return;
        }
        phase_ = std::fmod(progress, 1.0);
        detail::gpu::repaint(*this);
    });
}

void ShimmerLabel::setText(const QString& text) {
    if (text_ == text) return;
    text_ = text;
    setAccessibleName(text);
    updateGeometry();
    update();
}

void ShimmerLabel::setShimmering(bool shimmering) {
    if (shimmering_ == shimmering) return;
    shimmering_ = shimmering;
    updateAnimation();
    update();
}

void ShimmerLabel::setDuration(int milliseconds) {
    duration_ = std::max(200, milliseconds);
    if (timer_.isActive()) clock_.restart();
}

void ShimmerLabel::setPlayOnce(bool once) {
    playOnce_ = once;
    updateAnimation();
}

void ShimmerLabel::setReversed(bool reversed) {
    if (reversed_ == reversed) return;
    reversed_ = reversed;
    update();
}

void ShimmerLabel::setElideMode(Qt::TextElideMode mode) {
    if (elideMode_ == mode) return;
    elideMode_ = mode;
    update();
}

void ShimmerLabel::setTextRole(Role role) {
    textRole_ = role;
    hasCustomColor_ = false;
    update();
}

void ShimmerLabel::setCustomColor(const QColor& color) {
    customColor_ = color;
    hasCustomColor_ = true;
    update();
}

void ShimmerLabel::clearCustomColor() {
    hasCustomColor_ = false;
    update();
}

QSize ShimmerLabel::sizeHint() const {
    const QFontMetrics fm(font());
    return {fm.horizontalAdvance(text_) + 2, fm.height() + 2};
}

QSize ShimmerLabel::minimumSizeHint() const {
    const QFontMetrics fm(font());
    return {std::min(24, fm.horizontalAdvance(text_) + 2), fm.height() + 2};
}

QColor ShimmerLabel::baseColor() const {
    return hasCustomColor_ ? customColor_ : colour(*this, textRole_);
}

void ShimmerLabel::updateAnimation() {
    const bool active = shimmering_ && isVisible() && !reducedMotion(*this);
    if (active) {
        if (!timer_.isActive()) {
            clock_.restart();
            phase_ = 0.0;
            timer_.start();
        }
    } else {
        timer_.stop();
        phase_ = 0.0;
    }
}

void ShimmerLabel::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    updateAnimation();
}

void ShimmerLabel::hideEvent(QHideEvent* event) {
    timer_.stop();
    QWidget::hideEvent(event);
}

void ShimmerLabel::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) {
        updateAnimation();
        update();
    } else if (event->type() == QEvent::FontChange) {
        updateGeometry();
        update();
    }
}

void ShimmerLabel::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::TextAntialiasing);
    const QFontMetrics fm(font());
    const auto shown = fm.elidedText(text_, elideMode_, std::max(0, width()));
    const auto base = baseColor();
    const auto textRect = rect();

    if (!shimmering_ || reducedMotion(*this) || shown.isEmpty()) {
        painter.setPen(base);
        painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeading, shown);
        return;
    }

    const bool rtl = layoutDirection() == Qt::RightToLeft;
    const bool rev = rtl ? !reversed_ : reversed_;
    const double t = rev ? (1.0 - phase_) : phase_;
    const double w = static_cast<double>(std::max(1, fm.horizontalAdvance(shown)));
    const double sweep = w + 80.0;
    const double center = -40.0 + sweep * t;
    const double spread = std::clamp(w * 0.25 + 24.0, 32.0, 96.0);

    const auto dark = themeFor(*this).mode() == ColorMode::Dark;
    const auto peak = dark ? QColor(255, 255, 255, std::min(255, base.alpha() + 60))
                           : colour(*this, Role::Foreground);

    QLinearGradient grad(center - spread, 0.0, center + spread, static_cast<double>(height()) * 0.35);
    grad.setColorAt(0.0, base);
    grad.setColorAt(0.5, peak);
    grad.setColorAt(1.0, base);

    painter.setPen(QPen(QBrush(grad), 1.0));
    painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeading, shown);
}

// ============================================================================
// CodeBlockCopyButton
// ============================================================================

CodeBlockCopyButton::CodeBlockCopyButton(const QString& value, QWidget* parent)
    : Button(QString{}, parent), value_(value) {
    setVariant(Variant::Ghost);
    setButtonSize(ButtonSize::IconXs);
    resetTimer_.setSingleShot(true);
    resetTimer_.setInterval(2000);
    connect(&resetTimer_, &QTimer::timeout, this, [this] {
        if (!copied_) return;
        copied_ = false;
        updateAccessible();
        emit copiedChanged(false);
        update();
    });
    connect(this, &QPushButton::clicked, this, &CodeBlockCopyButton::triggerCopy);
    updateAccessible();
}

void CodeBlockCopyButton::setValue(const QString& value) { value_ = value; }

void CodeBlockCopyButton::triggerCopy() {
    if (auto* cb = QApplication::clipboard()) cb->setText(value_);
    const bool changed = !copied_;
    copied_ = true;
    resetTimer_.start();
    updateAccessible();
    announcePolite(this, QStringLiteral("Copied"));
    if (changed) emit copiedChanged(true);
    update();
}

void CodeBlockCopyButton::updateAccessible() {
    const auto label = copied_ ? QStringLiteral("Copied") : QStringLiteral("Copy");
    setAccessibleName(label);
    setToolTip(label);
}

void CodeBlockCopyButton::paintEvent(QPaintEvent* event) {
    Button::paintEvent(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const auto iconColor = isEnabled() ? colour(*this, Role::MutedForeground)
                                       : withAlpha(colour(*this, Role::MutedForeground), 0.5);
    const auto side = 14.0;
    const auto box = QRectF((width() - side) / 2.0, (height() - side) / 2.0, side, side);
    if (copied_) {
        paintGlyph(painter, box, TraceGlyph::Check, iconColor);
        return;
    }
    painter.save();
    painter.translate(box.topLeft());
    const auto scale = side / 24.0;
    painter.scale(scale, scale);
    painter.setPen(QPen(iconColor, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(QRectF(9, 9, 12, 12), 2, 2);
    QPainterPath back;
    back.moveTo(5, 15);
    back.lineTo(4, 15);
    back.quadTo(3, 15, 3, 14);
    back.lineTo(3, 4);
    back.quadTo(3, 3, 4, 3);
    back.lineTo(14, 3);
    back.quadTo(15, 3, 15, 4);
    back.lineTo(15, 5);
    painter.drawPath(back);
    painter.restore();
}

// ============================================================================
// CodeBlockTitle / Actions / Header / Footer
// ============================================================================

CodeBlockTitle::CodeBlockTitle(const QString& text, QWidget* parent)
    : QWidget(parent), icon_(new QLabel(this)), label_(new QLabel(text, this)) {
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);
    icon_->setFixedSize(14, 14);
    icon_->setScaledContents(true);
    icon_->setVisible(false);
    label_->setTextFormat(Qt::PlainText);
    row->addWidget(icon_);
    row->addWidget(label_, 1);
    refreshStyle();
}

void CodeBlockTitle::setText(const QString& text) {
    label_->setText(text);
    updateGeometry();
}

void CodeBlockTitle::setIcon(const QPixmap& icon) {
    icon_->setPixmap(icon);
    icon_->setVisible(!icon.isNull());
}

void CodeBlockTitle::setBlockSize(CodeBlockSize size) {
    size_ = size;
    refreshStyle();
}

void CodeBlockTitle::setDestructive(bool destructive) {
    destructive_ = destructive;
    refreshStyle();
}

void CodeBlockTitle::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)
        refreshStyle();
}

void CodeBlockTitle::refreshStyle() {
    auto f = font();
    f.setPixelSize(size_ == CodeBlockSize::Sm ? 12 : 14);
    f.setWeight(QFont::Medium);
    label_->setFont(f);
    const auto role = destructive_ ? Role::Destructive : Role::Foreground;
    detail::keepColour(*label_, *this, QPalette::WindowText,
                       [role](const QWidget& w) { return colour(w, role); });
}

CodeBlockActions::CodeBlockActions(QWidget* parent)
    : QWidget(parent), layout_(new QHBoxLayout(this)) {
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(4);
}

void CodeBlockActions::addWidget(QWidget& widget) { layout_->addWidget(&widget); }

CodeBlockHeader::CodeBlockHeader(QWidget* parent)
    : QFrame(parent), layout_(new QHBoxLayout(this)),
      title_(new CodeBlockTitle(QString{}, this)),
      actions_(new CodeBlockActions(this)) {
    setFrameStyle(QFrame::NoFrame);
    layout_->setContentsMargins(12, 12, 10, 0);
    layout_->setSpacing(8);
    layout_->addWidget(title_, 1);
    layout_->addWidget(actions_, 0, Qt::AlignRight | Qt::AlignVCenter);
}

void CodeBlockHeader::setBlockSize(CodeBlockSize size) {
    if (size == CodeBlockSize::Sm) layout_->setContentsMargins(10, 10, 8, 0);
    else layout_->setContentsMargins(12, 12, 10, 0);
    title_->setBlockSize(size);
}

void CodeBlockHeader::setDestructive(bool destructive) {
    title_->setDestructive(destructive);
}

CodeBlockFooter::CodeBlockFooter(QWidget* parent)
    : QFrame(parent), layout_(new QHBoxLayout(this)), label_(new QLabel(this)) {
    setFrameStyle(QFrame::NoFrame);
    layout_->setContentsMargins(12, 0, 12, 12);
    layout_->setSpacing(8);
    label_->setTextFormat(Qt::PlainText);
    layout_->addWidget(label_, 1);
    refreshStyle();
}

void CodeBlockFooter::setText(const QString& text) {
    label_->setText(text);
    label_->setVisible(!text.isEmpty());
}

void CodeBlockFooter::addWidget(QWidget& widget) { layout_->addWidget(&widget); }

void CodeBlockFooter::setBlockSize(CodeBlockSize size) {
    size_ = size;
    if (size == CodeBlockSize::Sm) layout_->setContentsMargins(10, 0, 10, 10);
    else layout_->setContentsMargins(12, 0, 12, 12);
    refreshStyle();
}

void CodeBlockFooter::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)
        refreshStyle();
}

void CodeBlockFooter::refreshStyle() {
    auto f = font();
    f.setPixelSize(size_ == CodeBlockSize::Sm ? 11 : 12);
    label_->setFont(f);
    detail::keepColour(*label_, *this, QPalette::WindowText,
                       [](const QWidget& w) { return colour(w, Role::MutedForeground); });
}

// ============================================================================
// CodeBlockContent
// ============================================================================

CodeBlockContent::CodeBlockContent(QWidget* parent)
    : QPlainTextEdit(parent),
      gutter_(new CodeBlockGutter(this)),
      highlighter_(new SimpleCodeHighlighter(document(), this)) {
    setFrameStyle(QFrame::NoFrame);
    setReadOnly(true);
    setAccessibleName(tr("Code"));
    setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    setFocusPolicy(Qt::StrongFocus);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    viewport()->setAutoFillBackground(false);
    setAutoFillBackground(false);
    new detail::FocusRing(*this);

    connect(this, &QPlainTextEdit::blockCountChanged, this, &CodeBlockContent::updateGutter);
    connect(this, &QPlainTextEdit::updateRequest, this,
            [this](const QRect& rect, int dy) {
                if (dy != 0) gutter_->scroll(0, dy);
                else gutter_->update(0, rect.y(), gutter_->width(), rect.height());
            });
    // A horizontal scrollbar (e.g. a long one-line command) takes up its own
    // strip at the bottom of the viewport; without reserving room for it the
    // box stayed sized for just the text and the scrollbar was drawn
    // overlapping the last/only line. rangeChanged fires once Qt has worked
    // out whether one is actually needed for the current width, so geometry
    // only grows (or shrinks back) once that's genuinely known.
    connect(horizontalScrollBar(), &QScrollBar::rangeChanged, this, &CodeBlockContent::updateGeometryMetrics);
    connect(document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, this,
            &CodeBlockContent::updateGeometryMetrics);
    refreshTheme();
    updateGutter();
}

void CodeBlockContent::setCode(const QString& code, const QString& language) {
    lineVariants_.clear();
    if (!language.isEmpty()) setLanguage(language);
    setPlainText(code);
    updateLineSelections();
    updateGutter();
    updateGeometryMetrics();
}

void CodeBlockContent::setLines(const QList<CodeLine>& lines, const QString& language) {
    QStringList texts;
    texts.reserve(lines.size());
    lineVariants_.clear();
    lineVariants_.reserve(lines.size());
    for (const auto& line : lines) {
        texts.append(line.text);
        lineVariants_.append(line.variant);
    }
    if (!language.isEmpty()) setLanguage(language);
    setPlainText(texts.join(QLatin1Char('\n')));
    updateLineSelections();
    updateGutter();
    updateGeometryMetrics();
}

void CodeBlockContent::setLanguage(const QString& language) {
    language_ = language;
    setAccessibleName(language.isEmpty() ? tr("Code") : tr("Code, %1").arg(language));
    static_cast<SimpleCodeHighlighter*>(highlighter_)->setLanguage(language);
}

void CodeBlockContent::setLineNumbersVisible(bool visible) {
    if (lineNumbers_ == visible) return;
    lineNumbers_ = visible;
    updateGutter();
    updateGeometryMetrics();
}

void CodeBlockContent::setStartLine(int startLine) {
    startLine_ = std::max(1, startLine);
    updateGutter();
}

void CodeBlockContent::setWordWrap(bool wrap) {
    if (wordWrap_ == wrap) return;
    wordWrap_ = wrap;
    setLineWrapMode(wrap ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
    updateGeometryMetrics();
}

void CodeBlockContent::setBlockSize(CodeBlockSize size) {
    if (size_ == size) return;
    size_ = size;
    refreshTheme();
    updateGutter();
    updateGeometryMetrics();
}

void CodeBlockContent::setVariant(CodeBlockVariant variant) {
    if (variant_ == variant) return;
    variant_ = variant;
    refreshTheme();
    updateLineSelections();
}

void CodeBlockContent::setMaxContentHeight(int maxHeight) {
    maxContentHeight_ = std::max(0, maxHeight);
    updateGeometryMetrics();
}

bool CodeBlockContent::hasDiffMarkers() const {
    return std::any_of(lineVariants_.cbegin(), lineVariants_.cend(), [](CodeBlockLineVariant v) {
        return v == CodeBlockLineVariant::Added || v == CodeBlockLineVariant::Removed;
    });
}

int CodeBlockContent::gutterWidth() const {
    const bool showDiff = hasDiffMarkers();
    if (!lineNumbers_ && !showDiff) return 0;
    const QFontMetrics fm(font());
    int width = 8;
    if (lineNumbers_) {
        const int maxLine = startLine_ + std::max(1, blockCount()) - 1;
        const int digits = std::max(2, static_cast<int>(QString::number(maxLine).size()));
        width += fm.horizontalAdvance(QLatin1Char('9')) * digits + 10;
    }
    if (showDiff) width += 14;
    return width;
}

int CodeBlockContent::verticalPadding() const {
    // Must match updateGutter()'s setViewportMargins() top/bottom plus the
    // QTextDocument's own documentMargin() (applied *inside* the viewport),
    // or sizeHint() silently under-measures by a couple of pixels and Qt's
    // "as needed" vertical scrollbar appears even for content that fits.
    const auto vm = viewportMargins();
    // Qt also wants one spare pixel before it counts the last line as visible.
    return vm.top() + vm.bottom() + qRound(document()->documentMargin() * 2) + 1;
}

int CodeBlockContent::horizontalScrollBarReservation() const {
    // horizontalScrollBar()->maximum() > 0 means Qt has already determined,
    // for the current width, that content overflows horizontally -- query it
    // live rather than re-deriving it, since only Qt's own layout actually
    // knows the rendered line width.
    return horizontalScrollBar()->maximum() > 0 ? horizontalScrollBar()->sizeHint().height() : 0;
}

qreal CodeBlockContent::lineHeight() const {
    // Laid-out text is a fraction taller than the font's rounded line spacing,
    // which over a long block adds up to more than a line.
    const auto* text = document()->firstBlock().layout();
    return text->lineCount() > 0 ? text->lineAt(0).height() : QFontMetricsF(font()).lineSpacing();
}

QSize CodeBlockContent::sizeHint() const {
    // A plain text document measures its height in lines, counting the wrapped ones.
    const int lines = std::max(blockCount(), qRound(document()->size().height()));
    int h = qCeil(lines * lineHeight()) + verticalPadding() + horizontalScrollBarReservation();
    if (maxContentHeight_ > 0) h = std::min(h, maxContentHeight_);
    return {360, std::max(minimumSizeHint().height(), h)};
}

QSize CodeBlockContent::minimumSizeHint() const {
    return {80, qCeil(lineHeight()) + verticalPadding() + horizontalScrollBarReservation()};
}

void CodeBlockContent::resizeEvent(QResizeEvent* event) {
    QPlainTextEdit::resizeEvent(event);
    const auto cr = contentsRect();
    gutter_->setGeometry(cr.left(), cr.top(), gutterWidth(), cr.height());
    // Wrapped text needs fewer lines once it is wider.
    if (lineWrapMode() != QPlainTextEdit::NoWrap && event->size().width() != event->oldSize().width())
        updateGeometryMetrics();
}

void CodeBlockContent::changeEvent(QEvent* event) {
    QPlainTextEdit::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        updateGutter();
        updateGeometryMetrics();
    }
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) {
        refreshTheme();
        updateLineSelections();
    }
}

bool CodeBlockContent::event(QEvent* event) {
    const auto res = QPlainTextEdit::event(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)
        detail::refreshScrollBars(*this);
    return res;
}

void CodeBlockContent::refreshTheme() {
    auto mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setFamily(detail::inlineCodeFontFamily());
    const int overridePixels = property("shadcnCodePixels").toInt();
    mono.setPixelSize(overridePixels > 0 ? overridePixels : detail::inlineCodeFontPixels(size_ == CodeBlockSize::Sm ? 12 : 13));
    setFont(mono);
    const auto textColor = variant_ == CodeBlockVariant::Destructive
                               ? colour(*this, Role::Destructive)
                               : colour(*this, Role::Foreground);
    auto pal = palette();
    pal.setColor(QPalette::Text, textColor);
    pal.setColor(QPalette::Base, Qt::transparent);
    pal.setColor(QPalette::Window, Qt::transparent);
    setPalette(pal);
    detail::refreshScrollBars(*this);
    static_cast<SimpleCodeHighlighter*>(highlighter_)->refreshColors();
    gutter_->update();
}

void CodeBlockContent::updateGutter() {
    const int gw = gutterWidth();
    const int padX = size_ == CodeBlockSize::Sm ? 6 : 8;
    setViewportMargins(gw + padX, size_ == CodeBlockSize::Sm ? 4 : 6, padX + rightReservation_,
                       size_ == CodeBlockSize::Sm ? 6 : 8);
    gutter_->setVisible(gw > 0);
    const auto cr = contentsRect();
    gutter_->setGeometry(cr.left(), cr.top(), gw, cr.height());
    gutter_->update();
}

void CodeBlockContent::setRightReservation(int px) {
    px = std::max(0, px);
    if (rightReservation_ == px) return;
    rightReservation_ = px;
    updateGutter();
}

void CodeBlockContent::updateLineSelections() {
    QList<QTextEdit::ExtraSelection> selections;
    if (lineVariants_.isEmpty()) {
        setExtraSelections(selections);
        return;
    }
    auto block = document()->begin();
    int idx = 0;
    while (block.isValid() && idx < lineVariants_.size()) {
        const auto v = lineVariants_[idx];
        if (v != CodeBlockLineVariant::Default) {
            QTextEdit::ExtraSelection sel;
            sel.cursor = QTextCursor(block);
            sel.format.setProperty(QTextFormat::FullWidthSelection, true);
            if (v == CodeBlockLineVariant::Removed)
                sel.format.setBackground(withAlpha(colour(*this, Role::Destructive), 0.12));
            else
                sel.format.setBackground(colour(*this, Role::Muted));
            selections.append(sel);
        }
        block = block.next();
        ++idx;
    }
    setExtraSelections(selections);
}

void CodeBlockContent::paintGutter(QPaintEvent* event) {
    const int gw = gutterWidth();
    if (gw <= 0) return;
    QPainter painter(gutter_);
    painter.fillRect(event->rect(), Qt::transparent);
    painter.setFont(font());

    const auto muted = colour(*this, Role::MutedForeground);
    const auto destructive = colour(*this, Role::Destructive);
    const bool showDiff = hasDiffMarkers();

    auto block = firstVisibleBlock();
    int blockNumber = block.blockNumber();
    double top = blockBoundingGeometry(block).translated(contentOffset()).top();
    double bottom = top + blockBoundingRect(block).height();

    while (block.isValid() && top <= event->rect().bottom()) {
        if (block.isVisible() && bottom >= event->rect().top()) {
            const int h = static_cast<int>(blockBoundingRect(block).height());
            const int y = static_cast<int>(top);
            const auto lineVar = (blockNumber >= 0 && blockNumber < lineVariants_.size())
                                     ? lineVariants_[blockNumber]
                                     : CodeBlockLineVariant::Default;
            if (lineVar == CodeBlockLineVariant::Removed)
                painter.fillRect(QRect(0, y, gw, h), withAlpha(destructive, 0.12));
            else if (lineVar == CodeBlockLineVariant::Added ||
                     lineVar == CodeBlockLineVariant::Highlighted)
                painter.fillRect(QRect(0, y, gw, h), colour(*this, Role::Muted));

            int rightEdge = gw - 4;
            if (showDiff) {
                const QString mark = lineVar == CodeBlockLineVariant::Added     ? QStringLiteral("+")
                                     : lineVar == CodeBlockLineVariant::Removed ? QStringLiteral("−")
                                                                                : QString{};
                if (!mark.isEmpty()) {
                    painter.setPen(lineVar == CodeBlockLineVariant::Removed ? destructive : muted);
                    painter.drawText(QRect(rightEdge - 10, y, 10, h),
                                     Qt::AlignCenter, mark);
                }
                rightEdge -= 14;
            }
            if (lineNumbers_) {
                painter.setPen(muted);
                painter.drawText(QRect(0, y, rightEdge, h),
                                 Qt::AlignRight | Qt::AlignVCenter,
                                 QString::number(startLine_ + blockNumber));
            }
        }
        block = block.next();
        top = bottom;
        bottom = top + blockBoundingRect(block).height();
        ++blockNumber;
    }
}

void CodeBlockContent::updateGeometryMetrics() {
    // The box is always as tall as its content, up to the cap when there is one,
    // so only a capped box ever needs to scroll vertically.
    setMaximumHeight(maxContentHeight_ > 0 ? maxContentHeight_ : QWIDGETSIZE_MAX);
    setMinimumHeight(sizeHint().height());
    setVerticalScrollBarPolicy(maxContentHeight_ > 0 ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    updateGeometry();
}

// ============================================================================
// CodeBlock
// ============================================================================

CodeBlock::CodeBlock(QWidget* parent)
    : QFrame(parent),
      layout_(new QVBoxLayout(this)),
      content_(new CodeBlockContent(this)),
      copy_(new CodeBlockCopyButton(QString{}, this)) {
    setFrameStyle(QFrame::NoFrame);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    layout_->setContentsMargins(1, 1, 1, 1);
    layout_->setSpacing(0);
    layout_->addWidget(content_, 1);
    copy_->raise();
    updatePadding();
}

void CodeBlock::setCode(const QString& code, const QString& language) {
    content_->setCode(code, language);
    copy_->setValue(code);
    updateGeometry();
    syncFloatingCopyPosition();
}

QString CodeBlock::code() const { return content_->toPlainText(); }

void CodeBlock::setLines(const QList<CodeLine>& lines, const QString& language) {
    content_->setLines(lines, language);
    copy_->setValue(content_->toPlainText());
    updateGeometry();
    syncFloatingCopyPosition();
}

void CodeBlock::setTitle(const QString& title) {
    header().title().setText(title);
    header().setVisible(!title.isEmpty() || header().actions().findChildren<QWidget*>().size() > 0);
}

QString CodeBlock::title() const {
    return header_ ? header_->title().text() : QString{};
}

void CodeBlock::setLanguage(const QString& language) { content_->setLanguage(language); }
QString CodeBlock::language() const { return content_->language(); }

void CodeBlock::setVariant(CodeBlockVariant variant) {
    if (variant_ == variant) return;
    variant_ = variant;
    content_->setVariant(variant);
    if (header_) header_->setDestructive(variant == CodeBlockVariant::Destructive);
    update();
}

void CodeBlock::setBlockSize(CodeBlockSize size) {
    if (size_ == size) return;
    size_ = size;
    content_->setBlockSize(size);
    if (header_) header_->setBlockSize(size);
    if (footer_) footer_->setBlockSize(size);
    updatePadding();
    syncFloatingCopyPosition();
    updateGeometry();
}

void CodeBlock::setLineNumbersVisible(bool visible) { content_->setLineNumbersVisible(visible); }
void CodeBlock::setStartLine(int startLine) { content_->setStartLine(startLine); }
void CodeBlock::setWordWrap(bool wrap) { content_->setWordWrap(wrap); }

void CodeBlock::setCopyButtonVisible(bool visible) {
    copyVisible_ = visible;
    copy_->setVisible(visible);
    syncFloatingCopyPosition();
}

void CodeBlock::setMaxContentHeight(int maxHeight) {
    content_->setMaxContentHeight(maxHeight);
    updateGeometry();
}

CodeBlockHeader& CodeBlock::header() {
    if (!header_) {
        header_ = new CodeBlockHeader(this);
        header_->setBlockSize(size_);
        header_->setDestructive(variant_ == CodeBlockVariant::Destructive);
        header_->actions().addWidget(*copy_);
        layout_->insertWidget(0, header_);
        copy_->setVisible(copyVisible_);
    }
    return *header_;
}

CodeBlockFooter& CodeBlock::footer() {
    if (!footer_) {
        footer_ = new CodeBlockFooter(this);
        footer_->setBlockSize(size_);
        layout_->addWidget(footer_);
    }
    return *footer_;
}

CodeBlockActions& CodeBlock::actions() { return header().actions(); }

QSize CodeBlock::sizeHint() const {
    const auto base = layout_->sizeHint();
    return {std::max(180, base.width()), base.height()};
}

void CodeBlock::updatePadding() {
    layout_->setContentsMargins(1, 1, 1, 1);
}

void CodeBlock::syncFloatingCopyPosition() {
    if (header_ && copy_->parentWidget() != this) return;
    // copy_ floats outside any layout (it's manually moved/raised), so Qt
    // never resizes it to its real sizeHint() on its own; left at its
    // default QWidget size (100x30) it was being positioned using that
    // stale width, landing well inside the real right edge instead of
    // flush against it.
    copy_->adjustSize();
    const int margin = size_ == CodeBlockSize::Sm ? 6 : 8;
    copy_->move(width() - copy_->width() - margin, margin);
    copy_->raise();
    // Headerless content floats the button directly over the first line;
    // reserve enough right-edge room in the text itself that it never runs
    // under the button.
    content_->setRightReservation(copy_->width() + margin * 2);
}

void CodeBlock::resizeEvent(QResizeEvent* event) {
    QFrame::resizeEvent(event);
    syncFloatingCopyPosition();
}

void CodeBlock::changeEvent(QEvent* event) {
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) update();
}

void CodeBlock::setBordered(bool bordered) {
    bordered_ = bordered;
    update();
}

void CodeBlock::paintEvent(QPaintEvent*) {
    if (!bordered_) return;
    QPainter painter(this);
    const auto dark = themeFor(*this).mode() == ColorMode::Dark;
    const bool dest = variant_ == CodeBlockVariant::Destructive;
    const auto fill = dest ? QColor(Qt::transparent)
                           : (dark ? withAlpha(colour(*this, Role::Input), 0.3)
                                   : colour(*this, Role::Background));
    const auto border = dest ? withAlpha(colour(*this, Role::Destructive), dark ? 0.4 : 0.3)
                             : colour(*this, Role::Input);
    rounded(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius(*this), fill, border);
}

namespace {
class TraceGlyphIcon final : public QIconEngine {
public:
    TraceGlyphIcon(TraceGlyph glyph, std::function<QColor()> colour) : glyph_(glyph), colour_(std::move(colour)) {}
    QIconEngine* clone() const override { return new TraceGlyphIcon(glyph_, colour_); }
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        QPixmap image(size);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setPen(QApplication::palette().color(QPalette::ButtonText));
        paint(&painter, QRect(QPoint{}, size), mode, state);
        return image;
    }
    void paint(QPainter* painter, const QRect& rect, QIcon::Mode, QIcon::State) override {
        paintGlyph(*painter, rect, glyph_, colour_ ? colour_() : painter->pen().color());
    }

private:
    TraceGlyph glyph_;
    std::function<QColor()> colour_;
};
} // namespace

QIcon detail::traceGlyph(TraceGlyph which, std::function<QColor()> colour) {
    return QIcon(new TraceGlyphIcon(which, std::move(colour)));
}

// ============================================================================
// TraceIcon
// ============================================================================

TraceIcon::TraceIcon(TraceGlyph glyph, QWidget* parent)
    : QWidget(parent), glyph_(glyph) {
    setFixedSize(16, 16);
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    timer_.setInterval(40);
    connect(&timer_, &QTimer::timeout, this, [this] {
        angle_ = (angle_ + 18) % 360;
        update();
    });
}

void TraceIcon::setGlyph(TraceGlyph glyph) {
    if (glyph_ == glyph) return;
    glyph_ = glyph;
    update();
}

void TraceIcon::setSpinning(bool spinning) {
    if (spinning_ == spinning) return;
    spinning_ = spinning;
    updateTimer();
    update();
}

void TraceIcon::setRotationDegrees(double degrees) {
    if (std::abs(rotation_ - degrees) < 0.01) return;
    rotation_ = degrees;
    update();
}

void TraceIcon::setColorRole(Role role) {
    role_ = role;
    hasCustomColor_ = false;
    update();
}

void TraceIcon::setCustomColor(const QColor& color) {
    customColor_ = color;
    hasCustomColor_ = true;
    update();
}

void TraceIcon::clearCustomColor() {
    hasCustomColor_ = false;
    update();
}

void TraceIcon::updateTimer() {
    if (spinning_ && isVisible() && !reducedMotion(*this)) {
        if (!timer_.isActive()) timer_.start();
    } else {
        timer_.stop();
    }
}

void TraceIcon::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    updateTimer();
}

void TraceIcon::hideEvent(QHideEvent* event) {
    timer_.stop();
    QWidget::hideEvent(event);
}

void TraceIcon::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) {
        updateTimer();
        update();
    }
}

void TraceIcon::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    const auto color = hasCustomColor_ ? customColor_ : colour(*this, role_);
    if (spinning_) {
        painter.setRenderHint(QPainter::Antialiasing);
        const auto box = QRectF(rect()).adjusted(2.5, 2.5, -2.5, -2.5);
        painter.setPen(QPen(withAlpha(color, 0.25), 1.8));
        painter.drawEllipse(box);
        painter.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap));
        painter.drawArc(box, (90 - angle_) * 16, -90 * 16);
        return;
    }
    paintGlyph(painter, QRectF(rect()).adjusted(1, 1, -1, -1), glyph_, color, rotation_);
}

// ============================================================================
// TraceTitle / TraceDescription / TraceLine
// ============================================================================

TraceTitle::TraceTitle(const QString& text, QWidget* parent) : ShimmerLabel(text, parent) {
    auto f = font();
    f.setPixelSize(14);
    setFont(f);
    setShimmering(false);
    setTextRole(Role::MutedForeground);
}

TraceDescription::TraceDescription(const QString& text, QWidget* parent) : QLabel(text, parent) {
    setTextFormat(Qt::PlainText);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    // Inside a button a label would otherwise take the button's text colour.
    setForegroundRole(QPalette::WindowText);
    refreshStyle();
}

void TraceDescription::changeEvent(QEvent* event) {
    QLabel::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)
        refreshStyle();
}

void TraceDescription::refreshStyle() {
    auto f = font();
    f.setPixelSize(14);
    setFont(f);
    auto pal = palette();
    pal.setColor(QPalette::WindowText, withAlpha(colour(*this, Role::MutedForeground), 0.7));
    setPalette(pal);
}

TraceLine::TraceLine(const QString& title, QWidget* parent)
    : QWidget(parent),
      layout_(new QHBoxLayout(this)),
      icon_(new TraceIcon(TraceGlyph::None, this)),
      title_(new TraceTitle(title, this)),
      description_(new TraceDescription(QString{}, this)),
      trailingIcon_(new TraceIcon(TraceGlyph::None, this)) {
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(8);
    icon_->setVisible(false);
    description_->setVisible(false);
    trailingIcon_->setVisible(false);
    layout_->addWidget(icon_, 0, Qt::AlignVCenter);
    layout_->addWidget(title_, 0, Qt::AlignVCenter);
    layout_->addWidget(description_, 0, Qt::AlignVCenter);
    layout_->addWidget(trailingIcon_, 0, Qt::AlignVCenter);
    layout_->addStretch();
    // The same height puts both texts on one baseline.
    description_->setMinimumHeight(title_->sizeHint().height());
    setSpread(false);
    refreshAppearance();
}

void TraceLine::setSpread(bool spread) {
    // Either way a long title gives up its own width first, and is cut with an ellipsis.
    title_->setSizePolicy(spread ? QSizePolicy::Expanding : QSizePolicy::Maximum, QSizePolicy::Fixed);
    layout_->setStretchFactor(title_, spread ? 1 : 0);
}

void TraceLine::setGlyph(TraceGlyph glyph) {
    icon_->setGlyph(glyph);
    refreshAppearance(); // which icons spin while running depends on the icon
}

void TraceLine::setTrailingGlyph(TraceGlyph glyph) {
    trailingIcon_->setGlyph(glyph);
    trailingIcon_->setVisible(glyph != TraceGlyph::None);
}

void TraceLine::setTrailingWidget(QWidget* widget) {
    if (trailingWidget_) {
        layout_->removeWidget(trailingWidget_);
        trailingWidget_->deleteLater();
        trailingWidget_ = nullptr;
    }
    trailingWidget_ = widget;
    if (widget) {
        widget->setParent(this);
        // Before trailingIcon_ (layout index 3: icon, title, description,
        // [trailingWidget], trailingIcon) so a status glyph, if any, still
        // reads as the rightmost element.
        layout_->insertWidget(3, widget, 0, Qt::AlignVCenter);
    }
}

void TraceLine::setTitle(const QString& title) {
    title_->setText(title);
    setAccessibleName(title);
}

void TraceLine::setDescription(const QString& description) {
    description_->setText(description);
    description_->setVisible(!description.isEmpty());
}

void TraceLine::setStatus(TraceStatus status) {
    if (status_ == status) return;
    status_ = status;
    refreshAppearance();
}

void TraceLine::setHovered(bool hovered) {
    if (hovered_ == hovered) return;
    hovered_ = hovered;
    refreshAppearance();
}

void TraceLine::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)
        refreshAppearance();
}

void TraceLine::refreshAppearance() {
    Role textRole = hovered_ ? Role::Foreground : Role::MutedForeground;
    bool spin = false;
    bool shimmer = false;
    double alpha = 1.0;

    switch (status_) {
    case TraceStatus::Idle:
        break;
    case TraceStatus::Running:
        shimmer = true;
        spin = icon_->glyph() == TraceGlyph::Circle;
        break;
    case TraceStatus::Error:
        textRole = Role::Destructive;
        break;
    case TraceStatus::Pending:
        alpha = 0.6;
        break;
    }

    title_->setTextRole(textRole);
    title_->setShimmering(shimmer);
    title_->setCustomColor(withAlpha(colour(*this, textRole), alpha));
    icon_->setSpinning(spin);
    icon_->setVisible(spin || icon_->glyph() != TraceGlyph::None);
    icon_->setCustomColor(withAlpha(colour(*this, textRole), alpha));
    trailingIcon_->setCustomColor(withAlpha(colour(*this, textRole), alpha));
    update();
}

// ============================================================================
// TraceCollapsibleTrigger / Content / Collapsible / Trace
// ============================================================================

TraceCollapsibleTrigger::TraceCollapsibleTrigger(const QString& title, QWidget* parent)
    : QAbstractButton(parent),
      layout_(new QHBoxLayout(this)),
      line_(new TraceLine(title, this)),
      chevron_(new TraceIcon(TraceGlyph::ChevronRight, this)),
      chevronAnim_(new QVariantAnimation(this)) {
    detail::setAccess(*this, detail::Access::Disclosure);
    setCheckable(true);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    setProperty("shadcnRadius", 6.0);
    layout_->setContentsMargins(2, 2, 2, 2);
    layout_->setSpacing(4);
    layout_->addWidget(line_, 1);
    layout_->addWidget(chevron_, 0, Qt::AlignVCenter);
    line_->setAttribute(Qt::WA_TransparentForMouseEvents);
    new detail::FocusRing(*this);

    chevronAnim_->setEasingCurve(QEasingCurve::OutCubic);
    connect(chevronAnim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        chevron_->setRotationDegrees(value.toDouble());
    });
    setAccessibleName(title);
}

void TraceCollapsibleTrigger::setExpanded(bool expanded) {
    if (expanded_ == expanded && isChecked() == expanded) return;
    expanded_ = expanded;
    setChecked(expanded);
    const double target = expanded ? 90.0 : 0.0;
    chevronAnim_->stop();
    if (reducedMotion(*this) || !isVisible()) {
        chevron_->setRotationDegrees(target);
    } else {
        chevronAnim_->setDuration(150);
        chevronAnim_->setStartValue(chevron_->rotationDegrees());
        chevronAnim_->setEndValue(target);
        chevronAnim_->start();
    }
    update();
}

QSize TraceCollapsibleTrigger::sizeHint() const {
    const auto base = layout_->sizeHint();
    return {base.width(), std::max(24, base.height())};
}

QSize TraceCollapsibleTrigger::minimumSizeHint() const {
    return {60, 24};
}

void TraceCollapsibleTrigger::setExpandable(bool expandable) {
    chevron_->setVisible(expandable);
    detail::setAccess(*this, expandable ? detail::Access::Disclosure : detail::Access::Group);
    setFocusPolicy(expandable ? Qt::StrongFocus : Qt::NoFocus);
    setCursor(expandable ? Qt::PointingHandCursor : Qt::ArrowCursor);
    // The line inside keeps its own colours, so this only stops clicks and the hover colour.
    setAttribute(Qt::WA_TransparentForMouseEvents, !expandable);
}

void TraceCollapsibleTrigger::paintEvent(QPaintEvent*) {}

void TraceCollapsibleTrigger::enterEvent(QEnterEvent* event) {
    QAbstractButton::enterEvent(event);
    line_->setHovered(true);
    chevron_->setColorRole(Role::Foreground);
}

void TraceCollapsibleTrigger::leaveEvent(QEvent* event) {
    QAbstractButton::leaveEvent(event);
    line_->setHovered(false);
    chevron_->setColorRole(Role::MutedForeground);
}

void TraceCollapsibleTrigger::changeEvent(QEvent* event) {
    QAbstractButton::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) update();
}

TraceCollapsibleContent::TraceCollapsibleContent(QWidget* parent)
    : QWidget(parent),
      outerLayout_(new QVBoxLayout(this)),
      innerHost_(new QWidget(this)),
      innerLayout_(new QVBoxLayout(innerHost_)),
      animation_(new QVariantAnimation(this)) {
    outerLayout_->setContentsMargins(0, 0, 0, 0);
    outerLayout_->setSpacing(0);
    innerLayout_->setContentsMargins(23, 8, 4, 4);
    innerLayout_->setSpacing(8);
    outerLayout_->addWidget(innerHost_);
    setMaximumHeight(0);
    setVisible(false);

    animation_->setEasingCurve(QEasingCurve::OutCubic);
    connect(animation_, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
        setMaximumHeight(value.toInt());
    });
    connect(animation_, &QVariantAnimation::finished, this, [this] {
        if (!open_) {
            setVisible(false);
            setMaximumHeight(0);
        } else {
            setMaximumHeight(QWIDGETSIZE_MAX);
        }
    });
}

void TraceCollapsibleContent::addWidget(QWidget& widget) {
    innerLayout_->addWidget(&widget);
    if (open_) updateGeometry();
}

void TraceCollapsibleContent::setOpen(bool open, bool animate) {
    if (open_ == open && isVisible() == open) return;
    open_ = open;
    updateTargetHeight(animate);
}

void TraceCollapsibleContent::updateTargetHeight(bool animate) {
    animation_->stop();
    const int target = open_ ? std::max(1, innerHost_->sizeHint().height()) : 0;
    if (!animate || reducedMotion(*this) || !isVisible()) {
        setVisible(open_);
        setMaximumHeight(open_ ? QWIDGETSIZE_MAX : 0);
        updateGeometry();
        return;
    }
    if (open_) setVisible(true);
    animation_->setDuration(200);
    animation_->setStartValue(height());
    animation_->setEndValue(target);
    animation_->start();
}

QSize TraceCollapsibleContent::sizeHint() const {
    return open_ ? innerHost_->sizeHint() : QSize(0, 0);
}

void TraceCollapsibleContent::paintEvent(QPaintEvent*) {
    if (!isVisible()) return;
    QPainter painter(this);
    painter.setPen(QPen(colour(*this, Role::Border), 1.0));
    const double x = 7.5;
    painter.drawLine(QPointF(x, 6.0), QPointF(x, height() - 4.0));
}

void TraceCollapsibleContent::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) update();
}

TraceCollapsible::TraceCollapsible(const QString& title, QWidget* parent)
    : QWidget(parent),
      layout_(new QVBoxLayout(this)),
      trigger_(new TraceCollapsibleTrigger(title, this)),
      content_(new TraceCollapsibleContent(this)) {
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(0);
    layout_->addWidget(trigger_, 0, Qt::AlignLeft);
    layout_->addWidget(content_, 0);
    connect(trigger_, &QAbstractButton::clicked, this, &TraceCollapsible::toggle);
}

void TraceCollapsible::setOpen(bool open) {
    openChosen_ = true;
    applyOpen(open);
}

void TraceCollapsible::followOpen(bool open) {
    if (!openChosen_) applyOpen(open);
}

void TraceCollapsible::setExpandable(bool expandable) {
    trigger_->setExpandable(expandable);
}

void TraceCollapsible::applyOpen(bool open) {
    if (open_ == open) return;
    open_ = open;
    trigger_->setExpanded(open);
    content_->setOpen(open, isVisible());
    emit openChanged(open);
    updateGeometry();
}

void TraceCollapsible::toggle() { setOpen(!open_); }

void TraceCollapsible::setTitle(const QString& title) {
    trigger_->line().setTitle(title);
    trigger_->setAccessibleName(title);
}

QString TraceCollapsible::title() const { return trigger_->line().title(); }

void TraceCollapsible::setDescription(const QString& description) {
    trigger_->line().setDescription(description);
}

QString TraceCollapsible::description() const { return trigger_->line().description(); }

void TraceCollapsible::setStatus(TraceStatus status) { trigger_->line().setStatus(status); }
TraceStatus TraceCollapsible::status() const { return trigger_->line().status(); }

void TraceCollapsible::setGlyph(TraceGlyph glyph) { trigger_->line().setGlyph(glyph); }
TraceGlyph TraceCollapsible::glyph() const { return trigger_->line().glyph(); }

void TraceCollapsible::setSpread(bool spread) {
    trigger_->line().setSpread(spread);
    layout_->setAlignment(trigger_, spread ? Qt::Alignment{} : Qt::AlignLeft);
}

void TraceCollapsible::addContentWidget(QWidget& widget) { content_->addWidget(widget); }

namespace {
/// A push button sized by the line inside it. QPushButton only measures its own text.
class LineButton final : public QPushButton {
public:
    using QPushButton::QPushButton;
    QSize sizeHint() const override { return layout()->sizeHint().expandedTo({0, 24}); }
    QSize minimumSizeHint() const override { return {60, 24}; }
protected:
    void paintEvent(QPaintEvent*) override {} // its line is a widget of its own
};
} // namespace

Trace::Trace(QWidget* parent)
    : QFrame(parent), layout_(new QVBoxLayout(this)) {
    setFrameStyle(QFrame::NoFrame);
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(8);
}

TraceLine& Trace::addLine(const QString& title, TraceStatus status,
                          TraceGlyph glyph, const QString& description) {
    auto* line = new TraceLine(title, this);
    line->setGlyph(glyph);
    line->setDescription(description);
    line->setStatus(status);
    layout_->addWidget(line);
    return *line;
}

TraceCollapsible& Trace::addCollapsible(const QString& title, TraceStatus status,
                                        TraceGlyph glyph, const QString& description) {
    auto* item = new TraceCollapsible(title, this);
    item->setGlyph(glyph);
    item->setDescription(description);
    item->setStatus(status);
    layout_->addWidget(item);
    return *item;
}

QAbstractButton& Trace::addButton(TraceLine& line) {
    auto* button = new LineButton(this);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::StrongFocus);
    button->setAccessibleName(line.title());
    button->setProperty("shadcnRadius", 6.0);
    auto* row = new QHBoxLayout(button);
    row->setContentsMargins(2, 2, 2, 2);
    row->setSpacing(0);
    line.setAttribute(Qt::WA_TransparentForMouseEvents);
    row->addWidget(&line);
    new detail::FocusRing(*button);
    layout_->addWidget(button, 0, Qt::AlignLeft);
    return *button;
}

QAbstractButton& Trace::addLink(const QString& title, const QUrl& url, TraceGlyph glyph) {
    auto* line = new TraceLine(title);
    line->setGlyph(glyph);
    line->setTrailingGlyph(TraceGlyph::ArrowUpRight);
    auto& button = addButton(*line);
    connect(&button, &QAbstractButton::clicked, this, [this, url] { emit linkActivated(url); });
    return button;
}

void Trace::addWidget(QWidget& widget) { layout_->addWidget(&widget); }

} // namespace shadcn
