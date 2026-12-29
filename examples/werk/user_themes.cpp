// SPDX-License-Identifier: MIT
// Native counterpart of Werk's theme-handlers.ts and renderer/lib/theme.ts.
#include "user_themes.hpp"
#include "appearance.hpp"
#include <QColor>
#include <QDir>
#include <QFile>
#include <QMap>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WASM
#include <QJsonDocument>
#include <QJsonObject>
#include <emscripten/val.h>
#else
#include <QFileSystemWatcher>
#include <QSaveFile>
#include <QTimer>
#endif

namespace werkapp {
namespace {
using namespace shadcn;
constexpr int maxThemes = 50;
constexpr int maxBytes = 256 * 1024;

bool allowedId(const QString& id) {
    return !id.isEmpty() && id == id.trimmed() && !id.startsWith('.') && !id.endsWith('.') &&
           !id.contains('/') && !id.contains('\\') && !id.contains(':') && !id.contains(QChar::Null) &&
           !validMode(id) && std::none_of(themes.begin(), themes.end(), [&](const auto& builtIn) {
               return id.compare(QLatin1StringView(builtIn.id), Qt::CaseInsensitive) == 0;
           });
}

#ifdef Q_OS_WASM
QJsonObject storedThemes() {
    const auto raw = emscripten::val::module_property("loadWerkThemes")().as<std::string>();
    return QJsonDocument::fromJson(QByteArray::fromStdString(raw)).object();
}
#else
QString cssPath(const QString& id) {
    return QDir(UserThemes::directory()).filePath(id + "/theme.css");
}
#endif

// CSS is data here: extract Werk's colour tokens, never run stylesheets or
// resolve arbitrary URLs. Preserve unrecognised rules in the source on disk.
using Variables = QMap<QString, QString>;
struct Rules { Variables common, light, dark; QString scheme; };
Rules parse(QString source) {
    static const QRegularExpression comments(R"(/\*[\s\S]*?\*/)");
    static const QRegularExpression block(R"(([^{}]+)\{([^{}]*)\})");
    static const QRegularExpression mode(R"re(data-color-mode\s*=\s*['"]?(dark|light)['"]?)re");
    static const QRegularExpression declaration(R"((?:^|;)\s*(--[\w-]+|color-scheme)\s*:\s*([^;]+))");
    source.remove(comments);
    Rules result;
    auto blocks = block.globalMatch(source);
    while (blocks.hasNext()) {
        const auto match = blocks.next();
        const auto selector = match.captured(1).trimmed();
        const auto scheme = mode.match(selector).captured(1);
        if (selector != ":root" && selector != "html" && scheme.isEmpty()) continue;
        auto& values = scheme == "dark" ? result.dark : scheme == "light" ? result.light : result.common;
        const auto body = match.captured(2);
        auto properties = declaration.globalMatch(body);
        while (properties.hasNext()) {
            const auto property = properties.next();
            const auto name = property.captured(1);
            const auto value = property.captured(2).section('!', 0, 0).trimmed();
            if (name == "color-scheme") {
                if (scheme.isEmpty() && (value == "dark" || value == "light")) result.scheme = value;
            } else values.insert(name, value);
        }
    }
    return result;
}

QString resolveValue(QString value, const Variables& vars) {
    for (int depth = 0; depth < 8 && value.startsWith("var(") && value.endsWith(')'); ++depth) {
        const auto ref = value.mid(4, value.size() - 5);
        value = vars.value(ref.section(',', 0, 0).trimmed(), ref.section(',', 1).trimmed());
    }
    return value;
}

QColor color(QString value, const Variables& vars) {
    value = resolveValue(value, vars);
    if (value.startsWith('#')) {
        // QColor's 8-digit notation is ARGB; Werk's, like CSS, is RGBA.
        if (value.size() == 5) {
            const auto digits = value.mid(1);
            value = "#";
            for (QChar c : digits) { value += c; value += c; }
        }
        if (value.size() == 9) value = '#' + value.right(2) + value.mid(1, 6);
        return QColor::fromString(value);
    }
    static const QRegularExpression function(R"(^(rgb|rgba|oklch|hsl|hsla)\(([^()]+)\)$)");
    const auto match = function.match(value.toLower());
    if (!match.hasMatch()) return QColor::fromString(value);
    static const QRegularExpression separator(R"([\s,/]+)");
    const auto parts = match.captured(2).split(separator, Qt::SkipEmptyParts);
    if (parts.size() != 3 && parts.size() != 4) return {};
    const auto kind = match.captured(1);
    double channels[] = {0, 0, 0, 1};
    for (int i = 0; i < parts.size(); ++i) {
        auto part = parts.at(i);
        const bool percent = part.endsWith('%');
        if (percent) part.chop(1);
        if (part.endsWith("deg")) part.chop(3);
        bool ok = false;
        auto v = part.toDouble(&ok);
        if (!ok || !std::isfinite(v)) return {};
        if (percent) v /= 100.;
        else if (i < 3 && kind.startsWith("rgb")) v /= 255.;
        channels[i] = v;
    }
    const auto unit = [](double v) { return float(std::clamp(v, 0., 1.)); };
    const auto [a,b,c,alpha] = channels;
    if (kind == "oklch") {
        const auto rgb = to_srgb({a, b, c, alpha});
        if (!rgb) return {};
        return QColor::fromRgbF(unit(rgb->r), unit(rgb->g), unit(rgb->b), unit(rgb->a));
    }
    if (kind.startsWith("hsl"))
        return QColor::fromHslF(float(std::fmod(std::fmod(a,360.) + 360.,360.) / 360.), unit(b), unit(c), unit(alpha));
    return QColor::fromRgbF(unit(a),unit(b),unit(c),unit(alpha));
}

struct Token { const char* name; Role role; };
// Later, more specific tokens override the broader surface/text defaults.
constexpr Token tokens[]{
    {"--color-canvas",Role::Background}, {"--color-canvas",Role::Sidebar},
    {"--color-surface",Role::Background}, {"--color-surface",Role::Card}, {"--color-surface",Role::Popover},
    {"--color-surface-card",Role::Card}, {"--color-surface-card",Role::Popover},
    {"--color-surface-soft",Role::Muted}, {"--color-surface-soft",Role::Secondary},
    {"--color-surface-strong",Role::Accent}, {"--color-floor",Role::Sidebar},
    {"--color-floor-hover",Role::Accent}, {"--color-selected",Role::SidebarAccent},
    {"--color-ink",Role::Foreground}, {"--color-ink",Role::CardForeground},
    {"--color-ink",Role::PopoverForeground}, {"--color-ink",Role::SidebarForeground},
    {"--color-ink",Role::AccentForeground}, {"--color-ink",Role::SidebarAccentForeground},
    {"--color-ink",Role::SecondaryForeground}, {"--color-body",Role::CardForeground},
    {"--color-on-selected",Role::SidebarAccentForeground}, {"--color-muted",Role::MutedForeground},
    {"--color-primary",Role::Primary}, {"--color-primary",Role::SidebarPrimary}, {"--color-primary",Role::Chart1},
    {"--color-on-primary",Role::PrimaryForeground}, {"--color-on-primary",Role::SidebarPrimaryForeground},
    {"--color-danger",Role::Destructive}, {"--color-hairline",Role::Border}, {"--color-hairline",Role::SidebarBorder},
    {"--color-input-border",Role::Input}, {"--color-focus-ring",Role::Ring}, {"--color-focus-ring",Role::SidebarRing},
};

struct Metric { const char* name; double SurfaceStyle::*field; double limit; };
constexpr Metric metrics[]{
    {"--border-width", &SurfaceStyle::borderWidth, 8},
    {"--border-width-thick", &SurfaceStyle::frameWidth, 12},
    {"--divider-width", &SurfaceStyle::dividerWidth, 6},
    {"--radius-sm", &SurfaceStyle::smallRadius, 64},
    {"--radius-lg", &SurfaceStyle::largeRadius, 64},
};
struct ShadowToken { const char* name; HardShadow SurfaceStyle::*field; };
constexpr ShadowToken shadows[]{
    {"--shadow-hard-xs", &SurfaceStyle::xs}, {"--shadow-hard-sm", &SurfaceStyle::sm},
    {"--shadow-hard", &SurfaceStyle::normal}, {"--shadow-hard-lg", &SurfaceStyle::lg},
    {"--shadow-hard-xl", &SurfaceStyle::xl}, {"--shadow-hard-inset", &SurfaceStyle::inset},
    {"--shadow-hard-pressed", &SurfaceStyle::pressed}, {"--shadow-hard-focus", &SurfaceStyle::focus},
    {"--shadow-hard-input", &SurfaceStyle::input},
};

bool pixels(const QString& raw, double& out, double max) {
    auto s = raw.trimmed();
    if (s.endsWith("px", Qt::CaseInsensitive)) s.chop(2);
    bool ok = false;
    const auto value = s.toDouble(&ok);
    if (!ok || !std::isfinite(value) || value < 0 || value > max) return false;
    out = value;
    return true;
}

Rgba rgba(const QColor& c) { return {c.redF(), c.greenF(), c.blueF(), c.alphaF()}; }

// Only zero-blur shadows are native. Keep commas in rgb() and var() intact.
bool shadow(QString value, const Variables& vars, HardShadow& out, SurfaceStyle& style) {
    value = resolveValue(value, vars).simplified();
    if (value == "none") { out = {0, 0, {}, true}; return true; }
    if (value.startsWith("inset ")) {
        if (&out != &style.inset) return false;
        value.remove(0, 6);
    }
    int depth = 0;
    for (qsizetype i = 0; i < value.size(); ++i) {
        if (value.at(i) == '(') ++depth;
        else if (value.at(i) == ')') --depth;
        else if (!depth && value.at(i) == ',') {
            if (&out != &style.focus) return false;
            const auto halo = value.left(i);
            double spread = 0;
            for (int j = 0; j < 3; ++j) if (!pixels(halo.section(' ', j, j), spread, 0)) return false;
            if (!pixels(halo.section(' ', 3, 3), spread, 8)) return false;
            const auto ink = color(halo.section(' ', 4), vars);
            if (!ink.isValid()) return false;
            style.focusWidth = spread;
            style.focusColor = rgba(ink);
            value = value.mid(i + 1).trimmed();
            break;
        }
    }
    double dx = 0, dy = 0, blur = 0;
    if (!pixels(value.section(' ', 0, 0), dx, 24) || !pixels(value.section(' ', 1, 1), dy, 24) ||
        !pixels(value.section(' ', 2, 2), blur, 0)) return false;
    const auto ink = color(value.section(' ', 3), vars);
    if (!ink.isValid()) return false;
    out = {dx, dy, rgba(ink), true};
    return true;
}

QString geometry(Theme& theme, const Variables& vars) {
    SurfaceStyle style;
    if (vars.contains("--radius")) {
        double radius = 0;
        if (!pixels(resolveValue(vars.value("--radius"), vars), radius, 64))
            return QStringLiteral("Use a radius from 0 to 64px for --radius.");
        (void)theme.setRadius(radius);
    }
    for (const auto& metric : metrics) {
        if (!vars.contains(metric.name)) continue;
        if (!pixels(resolveValue(vars.value(metric.name), vars), style.*metric.field, metric.limit))
            return QStringLiteral("Use 0 to %1px for %2.").arg(metric.limit).arg(metric.name);
    }
    style.outlined = vars.contains("--border-width");
    if (!vars.contains("--border-width-thick")) style.frameWidth = style.borderWidth;
    for (const auto& token : shadows) {
        if (!vars.contains(token.name)) continue;
        // An explicit input shadow can opt into a recessed field. Keep
        // --shadow-hard-inset available for themes without a raised scale.
        auto field = token.field;
        if (field == &SurfaceStyle::input && resolveValue(vars.value(token.name), vars).simplified().startsWith("inset "))
            field = &SurfaceStyle::inset;
        if (!shadow(vars.value(token.name), vars, style.*field, style))
            return QStringLiteral("Use a zero-blur offset like 3px 3px 0 #000, or none, for %1.").arg(token.name);
    }
    // Use the same lower-right offset as compact buttons and selects.
    // Adding the inset on top would double the upper and leading edges.
    if (!vars.contains("--shadow-hard-input")) style.input = style.xs;
    if (!style.sm.specified) style.sm = style.xs;
    if (!style.normal.specified) style.normal = style.sm;
    if (!style.lg.specified) style.lg = style.normal;
    if (!style.xl.specified) style.xl = style.lg;
    theme.setSurfaces(style);
    return {};
}
} // namespace

QString UserThemes::scheme(const QString& css) { return parse(css).scheme; }

QList<UserThemes::ColorPreview> UserThemes::colorPreviews(const QString& css, bool dark) {
    // Keep UTF-16 offsets aligned with QTextCursor, including across comments.
    // Only match declaration values, never a selector, comment, string or URL.
    static const QRegularExpression lex(R"css(/\*[\s\S]*?(?:\*/|$)|url\([^)]*\)|"[^"]*"|'[^']*'|[{};]|--[\w-]+\s*:|#[\da-fA-F]+\b|\b(?:rgba?|hsla?|oklch|var)\([^()]*\)|\b[a-zA-Z]+\b)css");
    static const QRegularExpression mode(R"css(data-color-mode\s*=\s*['"]?(dark|light))css");
    const auto rules = parse(css);
    auto lightValues = rules.common, darkValues = rules.common;
    lightValues.insert(rules.light);
    darkValues.insert(rules.dark);
    const bool defaultDark = rules.scheme.isEmpty() ? dark : rules.scheme == "dark";
    bool inValue = false, useDark = defaultDark;
    qsizetype selectorStart = 0;
    QList<ColorPreview> result;
    auto matches = lex.globalMatch(css);
    while (matches.hasNext()) {
        const auto match = matches.next();
        const auto token = match.capturedView();
        if (token == u"{") {
            const auto scheme = mode.matchView(QStringView(css).sliced(selectorStart, match.capturedStart() - selectorStart)).captured(1);
            useDark = scheme.isEmpty() ? defaultDark : scheme == "dark";
            inValue = false;
        } else if (token == u"}" || token == u";") {
            inValue = false;
            selectorStart = match.capturedEnd();
        } else if (token.endsWith(u':')) {
            inValue = true;
        } else if (inValue && !token.startsWith(u"/*") && !token.startsWith(u"url(")) {
            const auto ink = color(token.toString(), useDark ? darkValues : lightValues);
            if (ink.isValid()) result.append({int(match.capturedStart()), int(match.capturedLength()), ink});
        }
    }
    return result;
}
QString UserThemes::unsupported(const QString& css) {
    const auto rules = parse(css);
    QStringList unknown;
    for (const auto& vars : {rules.common, rules.light, rules.dark}) {
        for (auto i = vars.cbegin(); i != vars.cend(); ++i) {
            const auto& key = i.key();
            const auto named = [&](const auto& entry) { return key == entry.name; };
            if (key == "--radius" || std::any_of(std::begin(tokens), std::end(tokens), named) ||
                std::any_of(std::begin(metrics), std::end(metrics), named) ||
                std::any_of(std::begin(shadows), std::end(shadows), named) ||
                css.contains("var(" + key + ')') || unknown.contains(key)) continue;
            unknown.append(key);
        }
    }
    if (unknown.isEmpty()) return {};
    auto summary = unknown.mid(0, 3).join(", ");
    if (unknown.size() > 3) summary += tr(" and %1 more").arg(unknown.size() - 3);
    return tr("Saved but not rendered by Qt: %1").arg(summary);
}
QString UserThemes::validate(const QString& css) {
    if (css.toUtf8().size() > maxBytes) return tr("Theme files must be 256 KB or smaller.");
    const auto rules = parse(css);
    for (const auto& specific : {rules.light, rules.dark}) {
        auto values = rules.common;
        values.insert(specific);
        auto trial = Theme::neutral();
        if (const auto error = geometry(trial, values); !error.isEmpty()) return error;
        for (const auto& token : tokens) {
            if (values.contains(token.name) && !color(values.value(token.name), values).isValid())
                return tr("Check the colour for %1.").arg(token.name);
        }
    }
    if (rules.common.isEmpty() && rules.dark.isEmpty() && rules.light.isEmpty())
        return tr("Add colour variables inside a :root { … } block.");
    return {};
}
void UserThemes::apply(Theme& theme, const QString& css) {
    auto rules = parse(css);
    auto& values = rules.common;
    values.insert(theme.mode() == ColorMode::Dark ? rules.dark : rules.light);
    (void)geometry(theme, values);
    for (const auto& token : tokens) {
        const auto it = values.constFind(token.name);
        if (it == values.cend()) continue;
        const auto c = color(*it, values);
        if (c.isValid()) (void)theme.set(token.role, {c.redF(), c.greenF(), c.blueF(), c.alphaF()});
    }
    // Legacy themes often reuse a bright primary colour for selected rows.
    // HSL lightness alone misses white text on yellow. Respect explicit ink.
    if (!values.contains("--color-on-selected")) {
        const auto fill = theme.color(Role::SidebarAccent);
        if (contrastRatio(fill, theme.color(Role::SidebarAccentForeground)) < 4.5) {
            auto ink = theme.color(Role::PrimaryForeground);
            if (contrastRatio(fill, ink) < 4.5) {
                constexpr Rgba black{0,0,0}, white{1,1,1};
                ink = contrastRatio(fill, black) > contrastRatio(fill, white) ? black : white;
            }
            (void)theme.set(Role::SidebarAccentForeground, ink);
        }
    }
}
QString UserThemes::templateFor(const Appearance& appearance) {
    if (const auto source = appearance.sourceCss(); !source.isEmpty()) return source;
    const auto base = themeFor(appearance);
    auto hex = [&](Role role) {
        const auto c = base.color(role);
        return QColor::fromRgbF(float(c.r),float(c.g),float(c.b)).name();
    };
    QString result = ":root {\n  color-scheme: " + QString(appearance.dark() ? "dark" : "light") + ";\n";
    for (const Token& token : {Token{"--color-canvas",Role::Sidebar}, Token{"--color-surface",Role::Background},
             Token{"--color-surface-card",Role::Card}, Token{"--color-surface-soft",Role::Muted},
             Token{"--color-floor",Role::Sidebar}, Token{"--color-selected",Role::SidebarAccent},
             Token{"--color-ink",Role::Foreground}, Token{"--color-muted",Role::MutedForeground},
             Token{"--color-primary",Role::SidebarPrimary}, Token{"--color-on-primary",Role::PrimaryForeground},
             Token{"--color-hairline",Role::Border}, Token{"--color-input-border",Role::Input},
             Token{"--color-focus-ring",Role::Ring}})
        result += QStringLiteral("  %1: %2;\n").arg(token.name, hex(token.role));
    return result + "}\n";
}

QString UserThemes::directory() {
    for (auto key : {"N8N_WERK_HOME", "N8N_LOOP_HOME", "ROKURA_HOME"}) {
        const auto home = qEnvironmentVariable(key);
        if (!home.isEmpty()) return QDir(home).absoluteFilePath("themes");
    }
    auto home = QDir::home();
    if (!home.exists(".n8n-werk") && home.exists(".n8n-loop")) return home.filePath(".n8n-loop/themes");
    return home.filePath(".n8n-werk/themes");
}
QString UserThemes::displayName(QString id) {
    static const QRegularExpression separators("[-_]+");
    id.replace(separators, " ");
    id = id.trimmed();
    if (!id.isEmpty()) id[0] = id.front().toUpper();
    return id;
}
QString UserThemes::read(const QString& id) {
    if (!allowedId(id)) return {};
#ifdef Q_OS_WASM
    const auto css = storedThemes().value(id).toString();
    return css.toUtf8().size() <= maxBytes ? css : QString{};
#else
    const QFileInfo info(cssPath(id));
    if (!info.isFile() || info.isSymLink() || QFileInfo(info.absolutePath()).isSymLink() || info.size() > maxBytes) return {};
    QFile file(info.filePath());
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto bytes = file.read(maxBytes + 1);
    return bytes.size() <= maxBytes ? QString::fromUtf8(bytes) : QString{};
#endif
}
#ifndef Q_OS_WASM
class UserThemes::Watch : public QFileSystemWatcher {
public:
    explicit Watch(UserThemes* owner) : QFileSystemWatcher(owner) {
        timer.setSingleShot(true);
        auto schedule = [this] { timer.start(120); };
        connect(this, &QFileSystemWatcher::fileChanged, this, schedule);
        connect(this, &QFileSystemWatcher::directoryChanged, this, schedule);
        connect(&timer, &QTimer::timeout, owner, &UserThemes::refresh);
    }
    QTimer timer;
};
#endif
UserThemes::UserThemes(QObject* parent) : QObject(parent) {
#ifndef Q_OS_WASM
    watch_ = new Watch(this);
#endif
    refresh();
}
void UserThemes::refresh() {
    QList<UserTheme> found;
#ifdef Q_OS_WASM
    const auto store = storedThemes();
    const auto ids = store.keys();
#else
    const QDir root(directory());
    const auto ids = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
    QStringList paths;
    if (root.exists()) paths.append(root.absolutePath());
    else if (QFileInfo(root.absolutePath()).dir().exists()) paths.append(QFileInfo(root.absolutePath()).absolutePath());
#endif
    for (const auto& id : ids) {
        if (found.size() >= maxThemes) break;
        if (!allowedId(id)) continue;
#ifdef Q_OS_WASM
        const auto css = store.value(id).toString();
        if (css.toUtf8().size() > maxBytes) continue;
#else
        if (paths.size() < 2 * maxThemes + 1) paths.append(root.absoluteFilePath(id));
        const auto css = read(id);
        if (!css.isNull()) paths.append(cssPath(id));
#endif
        if (!css.isNull()) found.append({id, displayName(id), css, scheme(css)});
    }
#ifndef Q_OS_WASM
    // Editors commonly save by replacing the file; re-arm those watches, too.
    const auto previous = watch_->files() + watch_->directories();
    if (!previous.isEmpty()) watch_->removePaths(previous);
    if (!paths.isEmpty()) watch_->addPaths(paths);
#endif
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
        return a.name.localeAwareCompare(b.name) < 0;
    });
    if (found == items_) return;
    items_ = std::move(found);
    emit changed();
}
const UserTheme* UserThemes::find(const QString& id) const {
    for (const auto& item : items_) if (item.id == id) return &item;
    return nullptr;
}
Appearance UserThemes::resolve(const QString& id, const QString& mode) const {
    if (const auto* user = find(id)) return {user->id, mode, user->css, user->scheme};
    return {validTheme(id) ? id : QStringLiteral("n8n"), mode};
}
QString UserThemes::save(const QString& id, const QString& css, const QString* original) {
    if (!allowedId(id) || displayName(id).isEmpty()) return tr("Choose a unique theme name without path separators.");
    if (const auto error = validate(css); !error.isEmpty()) return error;
    if (original && read(id) != *original) return tr("The theme changed outside this editor. Reopen it before saving.");
    if (!original && items_.size() >= maxThemes) return tr("The theme library is full (50 themes).");
#ifdef Q_OS_WASM
    auto data = storedThemes();
    if (!original && data.contains(id)) return tr("A theme with this name already exists.");
    data.insert(id,css);
    const auto json = QJsonDocument(data).toJson(QJsonDocument::Compact);
    if (!emscripten::val::module_property("saveWerkThemes")(json.toStdString()).as<bool>())
        return tr("Could not save the theme in browser storage.");
#else
    QDir root(directory());
    if (!original) {
        if (QFileInfo::exists(root.filePath(id))) return tr("That theme folder already exists.");
        if (!root.mkpath(".") || !root.mkdir(id)) return tr("Could not create the theme folder.");
    }
    const auto path = cssPath(id);
    if (QFileInfo(root.filePath(id)).isSymLink() || QFileInfo(path).isSymLink()) return tr("Cannot edit a linked theme.");
    QSaveFile file(path);
    const auto bytes = css.toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        if (!original) root.rmdir(id);
        return file.errorString();
    }
#endif
    refresh();
    return {};
}
QString UserThemes::installStarters() {
#ifndef Q_OS_WASM
    if (QDir(directory()).exists()) { refresh(); return {}; }
#endif
    for (const QString& id : {"example", "catppuccin"}) {
        if (find(id)) continue;
        QFile resource(":/werk/themes/" + id + ".css");
        if (!resource.open(QIODevice::ReadOnly)) return resource.errorString();
        if (const auto error = save(id, QString::fromUtf8(resource.readAll())); !error.isEmpty()) return error;
    }
    return {};
}
} // namespace werkapp
