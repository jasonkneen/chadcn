// SPDX-License-Identifier: MIT
#include "typography.hpp"
#include "shell.hpp"
#include <QApplication>
#include <QFontDatabase>
#include <QPointer>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <algorithm>

namespace werkapp {
namespace {
constexpr int defaultUI = 14, defaultCode = 13;
const QString systemFont = QStringLiteral("System");

QString family(const QString& choice,bool mono) {
    if (choice != systemFont && QFontDatabase::hasFamily(choice)) return choice;
    const auto system = QFontDatabase::systemFont(mono ? QFontDatabase::FixedFont : QFontDatabase::GeneralFont);
    if (!system.family().isEmpty() && (QFontDatabase::hasFamily(system.family()) || system.family().startsWith('.')))
        return system.family();
    return mono ? QStringLiteral("JetBrains Mono") : QStringLiteral("Geist");
}

QList<SettingsSelect::Option> families(bool mono) {
    QList<SettingsSelect::Option> options{{systemFont,systemFont}};
    auto available=QFontDatabase::families();
    available.sort(Qt::CaseInsensitive);
    auto add=[&](const QString& name) {
        if (available.removeOne(name)) options.append({name,name});
    };
    if (mono) {
        for (const QString& name : {"JetBrains Mono","SF Mono","Menlo","Monaco","Cascadia Code","Consolas"}) add(name);
        const auto rest=available;
        for (const auto& name : rest) if (QFontDatabase::isFixedPitch(name)) add(name);
    } else {
        for (const QString& name : {"Geist","Inter","Segoe UI","Bricolage Grotesque"}) add(name);
    }
    for (const auto& name : available) if (!name.startsWith('.') && name!=systemFont) options.append({name,name});
    return options;
}

// Most controls inherit the app font. Explicitly styled labels retain their
// original design size (e.g. 12/14) and weight across repeated theme changes.
class TextScale final : public QObject {
public:
    explicit TextScale(Shell& shell) : QObject(&shell),shell_(shell) {
        setObjectName("werkTextScale");
        qApp->installEventFilter(this);
    }
    void refresh() {
        QScopedValueRollback guard(updating_,true);
        const auto& prefs=shell_.preferences;
        const int uiPixels=std::clamp(prefs.value("uiPixels",defaultUI).toInt(),12,20);
        const int codePixels=std::clamp(prefs.value("codePixels",defaultCode).toInt(),10,22);
        ui_=family(prefs.value("uiFont","Geist").toString(),false);
        mono_=family(prefs.value("monoFont",systemFont).toString(),true);
        const bool codeChanged = qApp->property("werkCodePixels").toInt()!=codePixels ||
                                 qApp->property("werkMonoFamily").toString()!=mono_;
        qApp->setProperty("werkUiPixels",uiPixels);
        qApp->setProperty("werkCodePixels",codePixels);
        qApp->setProperty("werkMonoFamily",mono_);
        auto f=qApp->font();
        f.setFamily(ui_); f.setPixelSize(uiPixels);
        const bool uiChanged = f!=qApp->font();
        if (uiChanged) qApp->setFont(f);
        for (auto* widget : shell_.findChildren<QWidget*>()) apply(widget,codeChanged);
    }
protected:
    bool eventFilter(QObject* object, QEvent* e) override {
        if (!updating_ && e->type()==QEvent::Polish) {
            auto* widget=qobject_cast<QWidget*>(object);
            if (widget && shell_.isAncestorOf(widget)) apply(widget);
        }
        return false;
    }
private:
    void apply(QWidget* w, bool codeChanged=false) const {
        // A styled scroll area can keep the previous inherited font after
        // QApplication::setFont(). Set the actual Markdown owners explicitly,
        // before they bake their font into HTML, including on hidden pages.
        auto* reply=qobject_cast<AssistantMessage*>(w);
        auto* thought=qobject_cast<Reasoning*>(w);
        const bool body=reply || thought || qobject_cast<TraceTitle*>(w) || qobject_cast<TraceDescription*>(w);
        const bool editor=qobject_cast<CodeEditor*>(w) || qobject_cast<FileEditor*>(w)
            || qobject_cast<CodeBlockContent*>(w) || w->property("werkCodeFont").toBool();
        if (!body && !editor && !w->testAttribute(Qt::WA_SetFont)) return;
        auto f=w->font();
        if (body) {
            f.setFamily(ui_);
            f.setPixelSize(qApp->property("werkUiPixels").toInt());
            if (f!=w->font()) w->setFont(f); // FontChange re-renders the document.
            else if (codeChanged && reply) reply->refreshTypography();
            else if (codeChanged && thought) thought->refreshTypography();
            return;
        }
        if (editor || f.styleHint()==QFont::Monospace || f.fixedPitch()) {
            f.setFamily(mono_); f.setPixelSize(qApp->property("werkCodePixels").toInt());
        } else {
            if (f.pixelSize()<=0) return;
            const int pixels=qApp->property("werkUiPixels").toInt();
            auto base=w->property("werkBasePixels");
            if (!base.isValid()) {
                base=f.pixelSize();
                w->setProperty("werkBasePixels",base);
            }
            f.setPixelSize(qRound(base.toInt()*double(pixels)/defaultUI));
            f.setFamily(ui_);
        }
        if (f!=w->font()) w->setFont(f);
    }
    Shell& shell_;
    QString ui_,mono_;
    bool updating_=false;
};
} // namespace

void installTypography(Shell& app) {
    static const bool loaded=[] {
        for (const QString& file : {"Inter.ttf","BricolageGrotesque.ttf","JetBrainsMono.ttf"})
            QFontDatabase::addApplicationFont(":/werk/fonts/"+file);
        return true;
    }();
    Q_UNUSED(loaded);
    (new TextScale(app))->refresh();
}
void applyTypography(Shell& app) {
    if (auto* scale=app.findChild<QObject*>("werkTextScale",Qt::FindDirectChildrenOnly))
        static_cast<TextScale*>(scale)->refresh();
}
void Shell::setTypography(const QString& ui,int pixels,const QString& mono,int codePixels) {
    preferences["uiFont"]=ui;
    preferences["uiPixels"]=std::clamp(pixels,12,20);
    preferences["monoFont"]=mono;
    preferences["codePixels"]=std::clamp(codePixels,10,22);
    applyTypography(*this);
    emit appearanceChanged();
    scheduleSave();
}
void addTypographySettings(Shell& app, SettingsCard& card) {
    auto picker=[&](bool mono) {
        auto* select=new SearchSelect;
        select->setObjectName(mono ? "monoFont" : "uiFont");
        select->setAccessibleName(mono ? "Code font" : "UI font");
        select->setSearchPlaceholder("Search fonts…");
        select->setProperty("shadcnFuzzySearch",true);
        select->setOptions(families(mono));
        select->setValue(app.preferences.value(select->objectName(),mono ? systemFont : QStringLiteral("Geist")).toString());
        select->setButtonSize(ButtonSize::Sm);
        select->setMaximumWidth(202);
        return select;
    };
    auto sizes=[&](bool mono) {
        auto* size=new SettingsSelect;
        size->setObjectName(mono ? "codePixels" : "uiPixels");
        size->setAccessibleName(mono ? "Code size" : "UI size");
        QList<SettingsSelect::Option> choices;
        for (int i=mono?10:12; i<=(mono?22:20); ++i) choices.append({QString::number(i),QString::number(i)+" px"});
        size->setOptions(choices);
        size->setValue(app.preferences.value(size->objectName(),mono?defaultCode:defaultUI).toString());
        size->setButtonSize(ButtonSize::Sm);
        return size;
    };
    auto* ui=picker(false); auto* mono=picker(true);
    auto* pixels=sizes(false); auto* code=sizes(true);
    auto& face=card.addRow("UI font","Headings and captions scale with the base size.");
    face.addControl(*ui); face.addControl(*pixels);
    auto& editor=card.addRow("Code font","Monospace families are listed first.");
    editor.addControl(*mono); editor.addControl(*code);
    const auto apply=[=,&app] {
        app.setTypography(ui->value(),pixels->value().toInt(),mono->value(),code->value().toInt());
    };
    for (auto* item : QList<SettingsSelect*>{ui,mono,pixels,code})
        QObject::connect(item,&SettingsSelect::valueChanged,&card,apply);
    auto* sample=text("int main() { return 0; }",defaultCode,true);
    sample->setProperty("werkCodeFont",true);
    auto& reset=card.addRow("Typography");
    reset.addControl(*sample);
    reset.addControl(*button("Reset",[=] {
        QSignalBlocker a(ui), b(mono), c(pixels), d(code);
        ui->setValue("Geist"); mono->setValue(systemFont);
        pixels->setValue(QString::number(defaultUI)); code->setValue(QString::number(defaultCode));
        apply();
    },Variant::Outline));
}
} // namespace werkapp
