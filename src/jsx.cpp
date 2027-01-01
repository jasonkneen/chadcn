// SPDX-License-Identifier: MIT
// Behaviour source: vercel/ai-elements @ 3f8282d (jsx-preview.tsx) and react-jsx-parser.
#include "jsx.hpp"

#include <QLocale>
#include <QScopedValueRollback>
#include <QRegularExpression>
#include <QTextDocumentFragment>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <vector>

namespace shadcn::jsx {

namespace {

using Callback = std::function<QVariant(const QVariantList&)>;

/// What an expression becomes. It is evaluated later, because a callback runs once per item.
struct Scope {
    QVariantMap names;
};
using Eval = std::function<QVariant(const Scope&)>;

struct Param {
    QString name;                             // a plain name, or
    QList<std::pair<QString, QString>> keys;  // {key: name, ...}
};

constexpr int maxDepth = 200;
constexpr int maxSteps = 20000;
constexpr qsizetype maxText = 1 << 20;

/// Elements, list items, callbacks and stretches of text one document may still use. Short text
/// can ask for a list of lists of lists, which would otherwise never finish.
// Keep the budget on the parse stack. Callback and coercion helpers can
// re-enter parse; each invocation restores the enclosing budget on exit.
thread_local int* currentBudget = nullptr;
bool step(qsizetype characters = 0) {
    if (!currentBudget) return true;
    auto& stepsLeft = *currentBudget;
    stepsLeft = static_cast<int>(std::max<qsizetype>(0, stepsLeft - 1 - characters / 100));
    return stepsLeft > 0;
}

QVariant null() { return QVariant::fromValue(nullptr); }
bool isNullish(const QVariant& v) { return !v.isValid() || v.typeId() == QMetaType::Nullptr; }
bool isNumber(const QVariant& v) {
    switch (v.typeId()) {
    case QMetaType::Int: case QMetaType::UInt: case QMetaType::LongLong: case QMetaType::ULongLong:
    case QMetaType::Double: case QMetaType::Float: case QMetaType::Short: case QMetaType::UShort: return true;
    default: return false;
    }
}
bool isString(const QVariant& v) { return v.typeId() == QMetaType::QString; }
bool isList(const QVariant& v) { return v.typeId() == QMetaType::QVariantList || v.typeId() == QMetaType::QStringList; }
bool isMap(const QVariant& v) { return v.typeId() == QMetaType::QVariantMap || v.typeId() == QMetaType::QVariantHash; }

bool sameValue(const QVariant& a, const QVariant& b, bool strict) {
    if (isNullish(a) || isNullish(b)) return strict ? a.isValid() == b.isValid() && isNullish(a) == isNullish(b) : isNullish(a) == isNullish(b);
    if (isString(a) && isString(b)) return a.toString() == b.toString();
    if (isNumber(a) && isNumber(b)) return toNumber(a) == toNumber(b);
    if (strict) return a.typeId() == b.typeId() && a == b;
    return toNumber(a) == toNumber(b);
}

/// A property or element of a value. Nothing else about the value can be reached.
QVariant memberOf(const QVariant& object, const QVariant& key) {
    const auto name = toText(key);
    if (isMap(object)) return object.toMap().value(name);
    const auto index = isNumber(key) ? toNumber(key) : -1.0;
    if (isList(object)) {
        const auto list = object.toList();
        if (name == QLatin1String("length")) return static_cast<double>(list.size());
        if (index >= 0 && index < static_cast<double>(list.size()) && index == std::floor(index)) return list.at(static_cast<qsizetype>(index));
    } else if (isString(object)) {
        const auto text = object.toString();
        if (name == QLatin1String("length")) return static_cast<double>(text.size());
        if (index >= 0 && index < static_cast<double>(text.size()) && index == std::floor(index)) return QString(text.at(static_cast<qsizetype>(index)));
    }
    return {};
}

QVariant call(const QVariant& function, const QVariantList& arguments) {
    return step() && function.canConvert<Callback>() ? function.value<Callback>()(arguments) : QVariant{};
}

/// `size` is the length of what is sliced. Negative positions count from the end.
std::pair<qsizetype, qsizetype> sliceBounds(const QVariantList& arguments, qsizetype size) {
    const auto position = [&](qsizetype i, qsizetype fallback) {
        if (arguments.size() <= i || !arguments[i].isValid()) return fallback;
        const auto wanted = toNumber(arguments[i]);
        if (std::isnan(wanted)) return qsizetype{0};
        const auto whole = std::trunc(wanted) + (wanted < 0 ? static_cast<double>(size) : 0.0);
        return static_cast<qsizetype>(std::clamp(whole, 0.0, static_cast<double>(size)));
    };
    const auto from = position(0, 0);
    return {from, std::max(from, position(1, size))};
}

QVariant callMethod(const QVariant& object, const QString& name, const QVariantList& arguments) {
    if (isMap(object)) return call(object.toMap().value(name), arguments);
    const auto first = arguments.value(0);
    if (isList(object)) {
        const auto list = object.toList();
        if (name == QLatin1String("map") || name == QLatin1String("filter")) {
            QVariantList out;
            for (qsizetype i = 0; i < list.size(); ++i) {
                if (currentBudget && !*currentBudget) break;
                const auto result = call(first, {list[i], static_cast<double>(i), object});
                if (name == QLatin1String("map")) out.append(result);
                else if (isTruthy(result)) out.append(list[i]);
            }
            return out;
        }
        if (name == QLatin1String("slice")) {
            const auto [from, to] = sliceBounds(arguments, list.size());
            return list.mid(from, to - from);
        }
        if (name == QLatin1String("join")) {
            QStringList parts;
            for (const auto& item : list) {
                const auto part = isNullish(item) ? QString() : toText(item);
                if (!step(part.size())) break;
                parts.append(part);
            }
            return parts.join(first.isValid() ? toText(first) : QStringLiteral(",")).left(maxText);
        }
        if (name == QLatin1String("includes"))
            return std::any_of(list.cbegin(), list.cend(), [&](const QVariant& item) { return sameValue(item, first, true); });
    }
    if (isString(object)) {
        const auto text = object.toString();
        if (name == QLatin1String("toUpperCase")) return text.toUpper();
        if (name == QLatin1String("toLowerCase")) return text.toLower();
        if (name == QLatin1String("trim")) return text.trimmed();
        if (name == QLatin1String("includes")) return text.contains(toText(first));
        if (name == QLatin1String("startsWith")) return text.startsWith(toText(first));
        if (name == QLatin1String("endsWith")) return text.endsWith(toText(first));
        if (name == QLatin1String("slice")) {
            const auto [from, to] = sliceBounds(arguments, text.size());
            return text.mid(from, to - from);
        }
        if (name == QLatin1String("split")) {
            QVariantList out;
            for (const auto& part : text.split(toText(first))) out.append(part);
            if (toText(first).isEmpty() && out.size() >= 2) out = out.mid(1, out.size() - 2);
            return out;
        }
    }
    if (isNumber(object)) {
        if (name == QLatin1String("toFixed"))
            return QString::number(toNumber(object), 'f', static_cast<int>(std::clamp(first.isValid() ? toNumber(first) : 0.0, 0.0, 20.0)));
        if (name == QLatin1String("toLocaleString")) return QLocale().toString(toNumber(object), 'f', QLocale::FloatingPointShortest);
    }
    if (name == QLatin1String("toString")) return toText(object);
    return {};
}

QVariant calculate(const QString& op, const QVariant& a, const QVariant& b) {
    if (op == QLatin1String("==")) return sameValue(a, b, false);
    if (op == QLatin1String("!=")) return !sameValue(a, b, false);
    if (op == QLatin1String("===")) return sameValue(a, b, true);
    if (op == QLatin1String("!==")) return !sameValue(a, b, true);
    if (op == QLatin1String("+")) {
        const auto plain = [](const QVariant& v) { return isNumber(v) || isNullish(v) || v.typeId() == QMetaType::Bool; };
        if (plain(a) && plain(b)) return toNumber(a) + toNumber(b);
        return (toText(a) + toText(b)).left(maxText);
    }
    if (isString(a) && isString(b)) {
        const auto order = a.toString().compare(b.toString());
        if (op == QLatin1String("<")) return order < 0;
        if (op == QLatin1String(">")) return order > 0;
        if (op == QLatin1String("<=")) return order <= 0;
        if (op == QLatin1String(">=")) return order >= 0;
    }
    const auto x = toNumber(a), y = toNumber(b);
    if (op == QLatin1String("<")) return x < y;
    if (op == QLatin1String(">")) return x > y;
    if (op == QLatin1String("<=")) return x <= y;
    if (op == QLatin1String(">=")) return x >= y;
    if (op == QLatin1String("-")) return x - y;
    if (op == QLatin1String("*")) return x * y;
    if (op == QLatin1String("/")) return x / y;
    if (op == QLatin1String("%")) return std::fmod(x, y);
    return std::pow(x, y);
}

/// Adds a value the way React shows it: lists are flattened, and nothing and conditions show nothing.
void appendChild(QList<Node>& children, const QVariant& value) {
    if (!step() || isNullish(value) || value.typeId() == QMetaType::Bool || isMap(value) || value.canConvert<Callback>()) return;
    if (isList(value)) {
        for (const auto& item : value.toList()) appendChild(children, item);
        return;
    }
    if (value.typeId() == qMetaTypeId<Node>()) {
        const auto node = value.value<Node>();
        if (!node.isText && node.tag.isEmpty()) children.append(node.children);
        else children.append(node);
        return;
    }
    Node text;
    text.isText = true;
    text.text = toText(value);
    if (step(text.text.size())) children.append(text);
}

class Parser {
public:
    explicit Parser(const QString& source) : text_(source) {}

    std::vector<Eval> document() {
        return contents({}, 0);
    }
    [[nodiscard]] QString error() const { return error_; }

private:
    // The first problem ends the reading: everything after it sees the end of the text.
    void fail(const QString& message, qsizetype at) {
        if (!error_.isEmpty()) return;
        const auto before = QStringView(text_).left(at);
        const auto line = before.count(QLatin1Char('\n')) + 1;
        error_ = QStringLiteral("%1 (%2:%3)").arg(message).arg(line).arg(at - (before.lastIndexOf(QLatin1Char('\n')) + 1) + 1);
        at_ = text_.size();
    }
    void failHere() { fail(atEnd() ? QStringLiteral("Unexpected end") : QStringLiteral("Unexpected token"), at_); }
    [[nodiscard]] bool atEnd() const { return at_ >= text_.size(); }
    [[nodiscard]] QChar peek(qsizetype ahead = 0) const { return at_ + ahead < text_.size() ? text_.at(at_ + ahead) : QChar(); }
    [[nodiscard]] bool sees(QLatin1StringView token) const { return QStringView(text_).mid(at_).startsWith(token); }
    bool take(QLatin1StringView token) {
        if (!sees(token)) return false;
        at_ += token.size();
        return true;
    }
    bool takeAfterSpace(QLatin1StringView token) {
        skipSpace();
        return take(token);
    }
    void expect(QLatin1StringView token) {
        if (!takeAfterSpace(token)) failHere();
    }
    void skipSpace() {
        while (!atEnd()) {
            if (peek().isSpace()) ++at_;
            else if (sees(QLatin1StringView("/*"))) {
                const auto end = text_.indexOf(QLatin1String("*/"), at_ + 2);
                if (end < 0) return fail(QStringLiteral("Unterminated comment"), at_);
                at_ = end + 2;
            } else if (sees(QLatin1StringView("//"))) {
                const auto end = text_.indexOf(QLatin1Char('\n'), at_);
                at_ = end < 0 ? text_.size() : end;
            } else return;
        }
    }
    static bool startsName(QChar c) { return c.isLetter() || c == QLatin1Char('_') || c == QLatin1Char('$'); }
    QString name(QLatin1StringView extra = {}) {
        const auto start = at_;
        if (!startsName(peek())) return {};
        while (!atEnd() && (startsName(peek()) || peek().isDigit() || extra.contains(peek()))) ++at_;
        return text_.mid(start, at_ - start);
    }

    // ---- elements ----

    /// Reads up to the closing tag of `tag`, or to the end of the text at the top level.
    std::vector<Eval> contents(const std::optional<QString>& tag, qsizetype opened) {
        std::vector<Eval> children;
        while (true) {
            if (atEnd()) {
                if (tag) fail(tag->isEmpty() ? QStringLiteral("Expected corresponding closing tag for JSX fragment")
                                             : QStringLiteral("Expected corresponding JSX closing tag for <%1>").arg(*tag), opened);
                return children;
            }
            if (sees(QLatin1StringView("</"))) {
                const auto at = at_;
                at_ += 2;
                skipSpace();
                const auto closes = name(QLatin1StringView(".-:"));
                expect(QLatin1StringView(">"));
                if (!tag) fail(QStringLiteral("Unexpected closing tag </%1>").arg(closes), at);
                else if (closes != *tag)
                    fail(tag->isEmpty() ? QStringLiteral("Expected corresponding closing tag for JSX fragment")
                                        : QStringLiteral("Expected corresponding JSX closing tag for <%1>").arg(*tag), at);
                return children;
            }
            if (peek() == QLatin1Char('<')) {
                children.push_back(element());
            } else if (peek() == QLatin1Char('{')) {
                ++at_;
                skipSpace();
                if (take(QLatin1StringView("}"))) continue;  // only a comment
                children.push_back(expression());
                expect(QLatin1StringView("}"));
            } else {
                const auto start = at_;
                while (!atEnd() && peek() != QLatin1Char('<') && peek() != QLatin1Char('{')) {
                    if (peek() == QLatin1Char('>') || peek() == QLatin1Char('}')) {
                        failHere();
                        return children;
                    }
                    ++at_;
                }
                children.push_back([value = QVariant(decoded(text_.mid(start, at_ - start)))](const Scope&) { return value; });
            }
        }
    }

    static QString decoded(const QString& raw) {
        if (!raw.contains(QLatin1Char('&'))) return raw;
        static const QRegularExpression entity(QStringLiteral("&(?:#\\d+|#[xX][\\da-fA-F]+|[a-zA-Z][a-zA-Z0-9]*);"));
        QString out;
        qsizetype from = 0;
        for (auto it = entity.globalMatch(raw); it.hasNext();) {
            const auto match = it.next();
            out += QStringView(raw).mid(from, match.capturedStart() - from);
            out += QTextDocumentFragment::fromHtml(QStringLiteral("<pre>%1</pre>").arg(match.captured())).toPlainText();
            from = match.capturedEnd();
        }
        out += QStringView(raw).mid(from);
        return out;
    }

    static bool isHandler(const QString& attribute) { return attribute.size() > 2 && attribute.startsWith(QLatin1String("on"), Qt::CaseInsensitive); }

    /// Passes over the code of an event handler, which is never run and may hold statements.
    void skipCode() {
        const auto start = at_;
        int open = 0;
        do {
            const auto c = peek();
            if (c == QLatin1Char('"') || c == QLatin1Char('\'') || c == QLatin1Char('`')) {
                do at_ += peek() == QLatin1Char('\\') ? 2 : 1; while (!atEnd() && peek() != c);
            } else if (c == QLatin1Char('{')) ++open;
            else if (c == QLatin1Char('}')) --open;
            ++at_;
        } while (open > 0 && !atEnd());
        if (open > 0) fail(QStringLiteral("Unexpected end"), start);
    }

    Eval element() {
        const auto opened = at_;
        if (++depth_ > maxDepth) fail(QStringLiteral("Nested too deeply"), opened);
        ++at_;
        skipSpace();
        const auto tag = name(QLatin1StringView(".-:"));
        struct Attribute { QString name; Eval value; };  // no name spreads an object
        std::vector<Attribute> attributes;
        bool closed = false;
        while (true) {
            skipSpace();
            if (take(QLatin1StringView("/>"))) { closed = true; break; }
            if (take(QLatin1StringView(">"))) break;
            if (take(QLatin1StringView("{"))) {
                expect(QLatin1StringView("..."));
                attributes.push_back({{}, expression()});
                expect(QLatin1StringView("}"));
                continue;
            }
            const auto attribute = tag.isEmpty() ? QString() : name(QLatin1StringView("-:"));
            if (attribute.isEmpty()) {
                failHere();
                break;
            }
            if (!takeAfterSpace(QLatin1StringView("="))) {
                attributes.push_back({attribute, [](const Scope&) { return QVariant(true); }});
                continue;
            }
            skipSpace();
            if (peek() == QLatin1Char('"') || peek() == QLatin1Char('\'')) {
                const auto end = text_.indexOf(peek(), at_ + 1);
                if (end < 0) {
                    fail(QStringLiteral("Unterminated string constant"), at_);
                    break;
                }
                attributes.push_back({attribute, [value = QVariant(decoded(text_.mid(at_ + 1, end - at_ - 1)))](const Scope&) { return value; }});
                at_ = end + 1;
            } else if (peek() == QLatin1Char('{') && isHandler(attribute)) {
                skipCode();
            } else if (take(QLatin1StringView("{"))) {
                attributes.push_back({attribute, expression()});
                expect(QLatin1StringView("}"));
            } else if (peek() == QLatin1Char('<')) {
                attributes.push_back({attribute, element()});
            } else {
                fail(QStringLiteral("JSX value should be either an expression or a quoted JSX text"), at_);
                break;
            }
        }
        std::vector<Eval> children;
        if (!closed) children = contents(tag, opened);
        --depth_;
        if (tag.compare(QLatin1String("script"), Qt::CaseInsensitive) == 0) return [](const Scope&) { return QVariant{}; };
        return [tag, attributes, children](const Scope& scope) -> QVariant {
            Node node;
            node.tag = tag == QLatin1String("Fragment") || tag == QLatin1String("React.Fragment") ? QString() : tag;
            for (const auto& [name, value] : attributes) {
                if (!name.isEmpty()) {
                    node.props.insert(name, value(scope));
                    continue;
                }
                const auto spread = value(scope).toMap();
                for (auto it = spread.cbegin(); it != spread.cend(); ++it) node.props.insert(it.key(), it.value());
            }
            for (const auto& child : children) appendChild(node.children, child(scope));
            if (node.children.isEmpty()) appendChild(node.children, node.props.value(QStringLiteral("children")));
            return QVariant::fromValue(node);
        };
    }

    // ---- expressions ----

    Eval expression() {
        if (++depth_ > maxDepth) fail(QStringLiteral("Nested too deeply"), at_);
        auto result = conditional();
        --depth_;
        return result;
    }

    Eval conditional() {
        auto condition = binary(0);
        skipSpace();
        if (peek() != QLatin1Char('?') || peek(1) == QLatin1Char('?')) return condition;
        ++at_;
        auto yes = expression();
        expect(QLatin1StringView(":"));
        auto no = expression();
        return [condition, yes, no](const Scope& scope) { return isTruthy(condition(scope)) ? yes(scope) : no(scope); };
    }

    Eval binary(int level) {
        static const std::vector<std::vector<QLatin1StringView>> levels = {
            {QLatin1StringView("??"), QLatin1StringView("||")}, {QLatin1StringView("&&")},
            {QLatin1StringView("==="), QLatin1StringView("!=="), QLatin1StringView("=="), QLatin1StringView("!=")},
            {QLatin1StringView("<="), QLatin1StringView(">="), QLatin1StringView("<"), QLatin1StringView(">")},
            {QLatin1StringView("+"), QLatin1StringView("-")},
            {QLatin1StringView("*"), QLatin1StringView("/"), QLatin1StringView("%")}};
        if (level == static_cast<int>(levels.size())) return power();
        auto left = binary(level + 1);
        for (int length = 0;; ++length) {
            if (length > maxDepth) fail(QStringLiteral("Expression too long"), at_);
            skipSpace();
            const auto& operators = levels[static_cast<std::size_t>(level)];
            const auto found = std::find_if(operators.cbegin(), operators.cend(), [this](QLatin1StringView op) { return sees(op); });
            if (found == operators.cend()) return left;
            const QString op(*found);
            at_ += op.size();
            auto right = binary(level + 1);
            if (op == QLatin1String("&&"))
                left = [left, right](const Scope& scope) { const auto a = left(scope); return isTruthy(a) ? right(scope) : a; };
            else if (op == QLatin1String("||"))
                left = [left, right](const Scope& scope) { const auto a = left(scope); return isTruthy(a) ? a : right(scope); };
            else if (op == QLatin1String("??"))
                left = [left, right](const Scope& scope) { const auto a = left(scope); return isNullish(a) ? right(scope) : a; };
            else
                left = [op, left, right](const Scope& scope) { return calculate(op, left(scope), right(scope)); };
        }
    }

    Eval power() {
        auto base = unary();
        if (!takeAfterSpace(QLatin1StringView("**"))) return base;
        if (++depth_ > maxDepth) fail(QStringLiteral("Nested too deeply"), at_);
        auto exponent = power();
        --depth_;
        return [base, exponent](const Scope& scope) { return calculate(QStringLiteral("**"), base(scope), exponent(scope)); };
    }

    Eval unary() {
        skipSpace();
        const auto op = peek();
        if (op != QLatin1Char('!') && op != QLatin1Char('-') && op != QLatin1Char('+')) return postfix();
        if (++depth_ > maxDepth) fail(QStringLiteral("Nested too deeply"), at_);
        ++at_;
        auto value = unary();
        --depth_;
        return [op, value](const Scope& scope) -> QVariant {
            const auto v = value(scope);
            if (op == QLatin1Char('!')) return !isTruthy(v);
            return op == QLatin1Char('-') ? -toNumber(v) : toNumber(v);
        };
    }

    std::vector<Eval> list(QLatin1StringView end) {
        std::vector<Eval> items;
        while (!takeAfterSpace(end)) {
            if (atEnd()) {
                failHere();
                break;
            }
            items.push_back(expression());
            if (takeAfterSpace(QLatin1StringView(","))) continue;
            expect(end);
            break;
        }
        return items;
    }

    Eval postfix() {
        auto value = primary();
        for (int length = 0;; ++length) {
            if (length > maxDepth) fail(QStringLiteral("Expression too long"), at_);
            skipSpace();
            const bool optional = sees(QLatin1StringView("?.")) && !peek(2).isDigit();
            if (optional) at_ += 2;
            if (take(QLatin1StringView("["))) {
                auto key = expression();
                expect(QLatin1StringView("]"));
                value = [value, key](const Scope& scope) { return memberOf(value(scope), key(scope)); };
                continue;
            }
            if (sees(QLatin1StringView("("))) {
                fail(QStringLiteral("Only methods of a value can be called here"), at_);
                return value;
            }
            if (!optional && !take(QLatin1StringView("."))) return value;
            skipSpace();
            const auto member = name();
            if (member.isEmpty()) {
                failHere();
                return value;
            }
            if (takeAfterSpace(QLatin1StringView("(")))
                value = [value, member, arguments = list(QLatin1StringView(")"))](const Scope& scope) {
                    return callMethod(value(scope), member, evaluated(arguments, scope));
                };
            else
                value = [value, member](const Scope& scope) { return memberOf(value(scope), member); };
        }
    }

    static QVariantList evaluated(const std::vector<Eval>& items, const Scope& scope) {
        QVariantList out;
        for (const auto& item : items) out.append(item(scope));
        return out;
    }

    Eval primary() {
        skipSpace();
        const auto start = at_;
        const auto constant = [](QVariant value) -> Eval { return [value = std::move(value)](const Scope&) { return value; }; };
        const auto c = peek();
        if (c == QLatin1Char('"') || c == QLatin1Char('\'')) return constant(quoted());
        if (c == QLatin1Char('`')) return templateText();
        if (c == QLatin1Char('<')) return element();
        if (c.isDigit() || (c == QLatin1Char('.') && peek(1).isDigit())) {
            static const QRegularExpression number(QStringLiteral("0[xX][\\da-fA-F]+|(?:\\d[\\d_]*)?\\.?\\d*(?:[eE][+-]?\\d+)?"));
            const auto match = number.match(text_, at_, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
            at_ = match.capturedEnd();
            auto digits = match.captured();
            digits.remove(QLatin1Char('_'));
            return constant(digits.startsWith(QLatin1String("0x"), Qt::CaseInsensitive) ? static_cast<double>(digits.toLongLong(nullptr, 16)) : digits.toDouble());
        }
        if (c == QLatin1Char('[')) {
            ++at_;
            return [items = list(QLatin1StringView("]"))](const Scope& scope) { return QVariant(evaluated(items, scope)); };
        }
        if (c == QLatin1Char('{')) return object();
        if (c == QLatin1Char('(') || startsName(c)) {
            if (auto function = arrow()) return function;
        }
        if (take(QLatin1StringView("("))) {
            auto inner = expression();
            expect(QLatin1StringView(")"));
            return inner;
        }
        const auto word = name();
        if (word.isEmpty()) {
            failHere();
            return constant({});
        }
        if (word == QLatin1String("true")) return constant(true);
        if (word == QLatin1String("false")) return constant(false);
        if (word == QLatin1String("null")) return constant(null());
        if (word == QLatin1String("undefined")) return constant({});
        for (const char* statement : {"function", "new", "class", "return", "await", "typeof", "delete", "void"})
            if (word == QLatin1String(statement)) fail(QStringLiteral("'%1' is not supported here").arg(word), start);
        return [word](const Scope& scope) { return scope.names.value(word); };
    }

    QString quoted() {
        const auto quote = peek();
        const auto start = at_++;
        QString out;
        while (peek() != quote) {
            if (atEnd() || peek() == QLatin1Char('\n')) {
                fail(QStringLiteral("Unterminated string constant"), start);
                return out;
            }
            out += character();
        }
        ++at_;
        return out;
    }

    QString character() {
        const auto c = peek();
        ++at_;
        if (c != QLatin1Char('\\') || atEnd()) return c;
        const auto escaped = peek();
        ++at_;
        switch (escaped.unicode()) {
        case 'n': return QStringLiteral("\n");
        case 't': return QStringLiteral("\t");
        case 'r': return QStringLiteral("\r");
        case '\n': return {};
        case 'u': case 'x': {
            const bool braces = escaped == QLatin1Char('u') && take(QLatin1StringView("{"));
            const auto end = braces ? text_.indexOf(QLatin1Char('}'), at_) : at_ + (escaped == QLatin1Char('u') ? 4 : 2);
            bool good = false;
            const auto code = end < 0 ? 0u : text_.mid(at_, end - at_).toUInt(&good, 16);
            if (!good || code > 0x10ffff) {
                fail(QStringLiteral("Bad character escape sequence"), at_);
                return {};
            }
            at_ = end + (braces ? 1 : 0);
            return QString::fromUcs4(reinterpret_cast<const char32_t*>(&code), 1);
        }
        default: return escaped;
        }
    }

    Eval templateText() {
        const auto start = at_++;
        std::vector<Eval> parts;
        QString literal;
        const auto flush = [&] {
            if (!literal.isEmpty()) parts.push_back([value = QVariant(literal)](const Scope&) { return value; });
            literal.clear();
        };
        while (peek() != QLatin1Char('`')) {
            if (atEnd()) {
                fail(QStringLiteral("Unterminated template"), start);
                break;
            }
            if (take(QLatin1StringView("${"))) {
                flush();
                parts.push_back(expression());
                expect(QLatin1StringView("}"));
            } else {
                literal += character();
            }
        }
        if (!atEnd()) ++at_;
        flush();
        return [parts](const Scope& scope) -> QVariant {
            QString out;
            for (const auto& part : parts) out += toText(part(scope));
            return out.left(maxText);
        };
    }

    Eval object() {
        ++at_;
        struct Entry { Eval key; Eval value; };  // no key spreads another object
        std::vector<Entry> entries;
        while (!takeAfterSpace(QLatin1StringView("}"))) {
            if (take(QLatin1StringView("..."))) {
                entries.push_back({{}, expression()});
            } else {
                Eval key;
                QString word;
                if (peek() == QLatin1Char('"') || peek() == QLatin1Char('\'')) word = quoted();
                else if (peek().isDigit()) { while (peek().isDigit()) { word += peek(); ++at_; } }
                else if (take(QLatin1StringView("["))) {
                    key = expression();
                    expect(QLatin1StringView("]"));
                } else word = name();
                if (!key && word.isEmpty()) {
                    failHere();
                    break;
                }
                if (!key) key = [value = QVariant(word)](const Scope&) { return value; };
                if (takeAfterSpace(QLatin1StringView(":"))) entries.push_back({key, expression()});
                else entries.push_back({key, [word](const Scope& scope) { return scope.names.value(word); }});
            }
            if (takeAfterSpace(QLatin1StringView(","))) continue;
            expect(QLatin1StringView("}"));
            break;
        }
        return [entries](const Scope& scope) -> QVariant {
            QVariantMap out;
            for (const auto& [key, value] : entries) {
                if (key) out.insert(toText(key(scope)), value(scope));
                else out.insert(value(scope).toMap());
            }
            return out;
        };
    }

    /// `x => …`, `(x, i) => …` or `({name, value}) => …`. Leaves the position alone when it is not one.
    Eval arrow() {
        const auto start = at_;
        std::vector<Param> params;
        bool good = true;
        if (startsName(peek())) {
            params.push_back({name(), {}});
        } else {
            ++at_;
            while (good && !takeAfterSpace(QLatin1StringView(")"))) {
                Param param;
                if (take(QLatin1StringView("{"))) {
                    while (good && !takeAfterSpace(QLatin1StringView("}"))) {
                        const auto key = name();
                        skipSpace();
                        QString alias = key;
                        if (take(QLatin1StringView(":"))) {
                            skipSpace();
                            alias = name();
                        }
                        good = !key.isEmpty() && !alias.isEmpty();
                        param.keys.append({key, alias});
                        if (!takeAfterSpace(QLatin1StringView(",")) && !sees(QLatin1StringView("}"))) good = false;
                    }
                } else {
                    param.name = name();
                    good = !param.name.isEmpty();
                }
                params.push_back(param);
                if (!takeAfterSpace(QLatin1StringView(",")) && !sees(QLatin1StringView(")"))) good = false;
            }
        }
        if (!good || !error_.isEmpty() || !takeAfterSpace(QLatin1StringView("=>"))) {
            if (error_.isEmpty()) at_ = start;
            return {};
        }
        const bool block = takeAfterSpace(QLatin1StringView("{"));
        if (block) {
            skipSpace();
            if (name() != QLatin1String("return")) failHere();
        }
        auto body = expression();
        if (block) {
            (void)takeAfterSpace(QLatin1StringView(";"));
            expect(QLatin1StringView("}"));
        }
        return [params, body](const Scope& scope) {
            return QVariant::fromValue(Callback([params, body, scope](const QVariantList& arguments) {
                auto inner = scope;
                for (std::size_t i = 0; i < params.size(); ++i) {
                    const auto argument = arguments.value(static_cast<qsizetype>(i));
                    if (!params[i].name.isEmpty()) inner.names.insert(params[i].name, argument);
                    for (const auto& [key, alias] : params[i].keys) inner.names.insert(alias, memberOf(argument, key));
                }
                return body(inner);
            }));
        };
    }

    QString text_;
    qsizetype at_ = 0;
    int depth_ = 0;
    QString error_;
};

} // namespace

QString Node::plainText() const {
    if (isText) return text;
    QString out;
    for (const auto& child : children) out += child.plainText();
    return out;
}

QString toText(const QVariant& value) {
    if (!value.isValid()) return QStringLiteral("undefined");
    if (value.typeId() == QMetaType::Nullptr) return QStringLiteral("null");
    if (value.typeId() == QMetaType::Bool) return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    if (isNumber(value)) {
        const auto number = value.toDouble();
        if (std::isnan(number)) return QStringLiteral("NaN");
        if (std::isinf(number)) return number > 0 ? QStringLiteral("Infinity") : QStringLiteral("-Infinity");
        if (number == std::floor(number) && std::abs(number) < 1e15) return QString::number(static_cast<qlonglong>(number));
        return QString::number(number, 'g', QLocale::FloatingPointShortest);
    }
    if (isList(value)) return callMethod(value, QStringLiteral("join"), {}).toString();
    if (isMap(value)) return QStringLiteral("[object Object]");
    return value.toString();
}

double toNumber(const QVariant& value) {
    if (value.typeId() == QMetaType::Nullptr) return 0;
    if (isNumber(value) || value.typeId() == QMetaType::Bool) return value.toDouble();
    if (isString(value)) {
        const auto text = value.toString().trimmed();
        bool good = true;
        const auto number = text.isEmpty() ? 0.0 : text.toDouble(&good);
        if (good) return number;
    }
    return std::numeric_limits<double>::quiet_NaN();
}

bool isTruthy(const QVariant& value) {
    if (isNullish(value)) return false;
    if (value.typeId() == QMetaType::Bool) return value.toBool();
    if (isNumber(value)) return toNumber(value) != 0 && !std::isnan(toNumber(value));
    if (isString(value)) return !value.toString().isEmpty();
    return true;
}

Result parse(const QString& source, const QVariantMap& bindings) {
    Parser parser(source);
    const auto children = parser.document();
    if (!parser.error().isEmpty()) return {{}, parser.error()};
    int stepsLeft = maxSteps;
    QScopedValueRollback<int*> budget(currentBudget, &stepsLeft);
    Result result;
    for (const auto& child : children) appendChild(result.root.children, child(Scope{bindings}));
    if (stepsLeft <= 0) return {{}, QStringLiteral("Too much content to show")};
    return result;
}

QString completeOpenTags(const QString& source) {
    static const QRegularExpression tag(QStringLiteral("</?([a-zA-Z][a-zA-Z0-9]*)\\s*([^>]*?)(/)?>"));
    QStringList open;
    qsizetype end = 0;
    for (auto it = tag.globalMatch(source); it.hasNext();) {
        const auto match = it.next();
        end = match.capturedEnd();
        if (!match.captured(3).isEmpty()) continue;
        if (!match.captured().startsWith(QLatin1String("</"))) open.append(match.captured(1));
        else if (!open.isEmpty()) open.removeLast();
    }
    auto result = source;
    const auto last = source.lastIndexOf(QLatin1Char('<'));
    if (last >= end && source.indexOf(QLatin1Char('>'), last) < 0) result.truncate(last);
    while (!open.isEmpty()) result += QStringLiteral("</%1>").arg(open.takeLast());
    return result;
}

} // namespace shadcn::jsx
