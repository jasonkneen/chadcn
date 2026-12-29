// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/werk_changes.hpp>
#include "focus_ring.hpp"

#include <QSet>
#include <QSyntaxHighlighter>
#include <QTextLayout>

#include <functional>
#include <utility>

namespace shadcn::detail {

inline CodeEditor::Language sourceLanguage(const QString& path) {
    using Language = CodeEditor::Language;
    const auto ext = path.section(u'.', -1).toLower();
    if (ext == u"py" || ext == u"pyw" || ext == u"pyi") return Language::Python;
    if (ext == u"json" || ext == u"jsonl") return Language::Json;
    if (ext == u"js" || ext == u"mjs" || ext == u"cjs" || ext == u"jsx" || ext == u"ts" || ext == u"tsx")
        return Language::JavaScript;
    if (ext == u"c" || ext == u"cc" || ext == u"cpp" || ext == u"cxx" || ext == u"h" || ext == u"hpp" ||
        ext == u"hh" || ext == u"hxx") return Language::Cpp;
    return Language::PlainText;
}

// A small linear lexer; never try to interpret the editor's input as markup.
class SourceHighlighter final : public QSyntaxHighlighter {
public:
    SourceHighlighter(QPlainTextEdit& owner, std::function<CodeEditor::Language()> language)
        : QSyntaxHighlighter(owner.document()), owner_(owner), language_(std::move(language)) {}
    static QList<QTextLayout::FormatRange> diffFormats(const QWidget& owner, const QString& text) {
        QList<QTextLayout::FormatRange> result;
        if (text.size() <= 256) {
            lex(owner, text, CodeEditor::Language::Cpp, false, [&](int start, int length, QColor color) {
                QTextCharFormat format;
                format.setForeground(color);
                result.append({start, length, format});
            });
        }
        return result;
    }
protected:
    void highlightBlock(const QString& text) override {
        const auto language = language_();
        if (language == CodeEditor::Language::PlainText || text.size() > 65536) {
            setCurrentBlockState(0);
            return;
        }
        const bool continued = lex(owner_, text, language, previousBlockState() == 1,
            [this](int start, int length, QColor color) { setFormat(start, length, color); });
        setCurrentBlockState(continued ? 1 : 0);
    }
private:
    static bool lex(const QWidget& owner, const QString& text, CodeEditor::Language language,
                    bool continued, const auto& apply) {
        using Language = CodeEditor::Language;
        static const QSet<QStringView> keywords{
            u"alignas", u"async", u"await", u"auto", u"bool", u"break", u"case", u"catch", u"char",
            u"class", u"const", u"constexpr", u"continue", u"def", u"default", u"delete", u"do", u"double",
            u"else", u"elif", u"enum", u"except", u"export", u"extends", u"false", u"False", u"finally",
            u"float", u"for", u"from", u"function", u"if", u"import", u"in", u"include", u"inline", u"int",
            u"interface", u"is", u"let", u"long", u"namespace", u"new", u"None", u"null", u"nullptr",
            u"override", u"pass", u"private", u"public", u"raise", u"return", u"static", u"struct", u"switch",
            u"template", u"this", u"throw", u"true", u"True", u"try", u"type", u"using", u"var", u"virtual",
            u"void", u"while", u"with", u"yield"};
        const bool python = language == Language::Python;
        const bool slashComments = language == Language::Cpp || language == Language::JavaScript;
        const auto& theme = ringTheme(owner);
        const auto muted = ringColor(theme, Role::MutedForeground);
        const auto fg = ringColor(theme, Role::Foreground);
        const auto ink = [fg](QColor color) {
            const auto mix = [](int a, int b) { return qRound(.72 * a + .28 * b); };
            return QColor(mix(color.red(), fg.red()), mix(color.green(), fg.green()), mix(color.blue(), fg.blue()));
        };
        const int n = static_cast<int>(text.size());
        bool comment = continued && slashComments;
        for (int i = 0; i < n;) {
            const auto ch = text.at(i);
            const auto next = i + 1 < n ? text.at(i + 1) : QChar{};
            const int begin = i;
            if (comment || (slashComments && ch == u'/' && next == u'*')) {
                const auto end = text.indexOf(u"*/", i + (comment ? 0 : 2));
                if (end < 0) {
                    apply(i, n - i, muted);
                    return true;
                }
                i = static_cast<int>(end) + 2;
                comment = false;
                apply(begin, i - begin, muted);
            } else if ((python && ch == u'#') || (slashComments && ch == u'/' && next == u'/')) {
                apply(i, n - i, muted);
                return false;
            } else if (ch == u'"' || ch == u'\'' || (language == Language::JavaScript && ch == u'`')) {
                ++i;
                while (i < n) {
                    const auto c = text.at(i++);
                    if (c == ch) break;
                    if (c == u'\\' && i < n) ++i;
                }
                apply(begin, i - begin, ink(QColor(26, 127, 90)));
            } else if (ch.isLetterOrNumber() || ch == u'_') {
                do { ++i; } while (i < n && (text.at(i).isLetterOrNumber() || text.at(i) == u'_'));
                if (ch.isDigit()) apply(begin, i - begin, ink(QColor(9, 105, 218)));
                else if (keywords.contains(QStringView(text).mid(begin, i - begin)))
                    apply(begin, i - begin, ink(QColor(215, 58, 73)));
                else if (i < n && text.at(i) == u'(') apply(begin, i - begin, ink(QColor(130, 80, 223)));
                else if (language == Language::Cpp && ch.isUpper()) apply(begin, i - begin, ink(QColor(179, 89, 0)));
            } else ++i;
        }
        return comment;
    }
    QPlainTextEdit& owner_;
    std::function<CodeEditor::Language()> language_;
};

} // namespace shadcn::detail
