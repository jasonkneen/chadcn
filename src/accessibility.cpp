// SPDX-License-Identifier: MIT
#include "accessibility.hpp"
#ifdef Q_OS_WASM
#include "accessibility_web.hpp"
#endif

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAccessibleWidget>
#include <QButtonGroup>
#include <QByteArrayView>
#include <QCoreApplication>
#include <QFrame>
#include <QGraphicsProxyWidget>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QTextDocumentFragment>
#include <QWindow>

#include <shadcn/widgets.hpp>

#include <algorithm>

namespace shadcn::detail {
namespace {
constexpr auto accessProperty = "shadcnAccess";
constexpr auto levelProperty = "shadcnHeadingLevel";

Access accessOf(const QWidget& widget) { return static_cast<Access>(widget.property(accessProperty).toInt()); }

/// The text of a button as it is read, without the mark of its mnemonic.
QString withoutMnemonic(const QString& text) {
    QString plain;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (text.at(i) == u'&' && ++i == text.size()) break;
        plain += text.at(i);
    }
    return plain;
}

/// Words alone. Labels can hold markup, and a tool tip has to where its text could be taken for some.
QString withoutMarkup(const QString& text) {
    return Qt::mightBeRichText(text) ? QTextDocumentFragment::fromHtml(text).toPlainText() : text;
}

/// Reads the role from the widget each time, so that it can change after Qt has made this.
class Interface final : public QAccessibleWidget, public QAccessibleAttributesInterface {
public:
    explicit Interface(QWidget* widget)
        : QAccessibleWidget(widget, qobject_cast<QFrame*>(widget) ? QAccessible::Border : QAccessible::Client) {}

    void* interface_cast(QAccessible::InterfaceType type) override {
        if (type == QAccessible::AttributesInterface) return static_cast<QAccessibleAttributesInterface*>(this);
        return QAccessibleWidget::interface_cast(type);
    }

    // Qt leaves a control inside a graphics scene without a place in the tree. It belongs to the view.
    QAccessibleInterface* parent() const override {
        const auto* proxy = widget()->graphicsProxyWidget();
        if (!proxy || !proxy->scene() || proxy->scene()->views().isEmpty()) return QAccessibleWidget::parent();
        return QAccessible::queryAccessibleInterface(proxy->scene()->views().constFirst());
    }
    int childCount() const override { return QAccessibleWidget::childCount() + static_cast<int>(embedded().size()); }
    QAccessibleInterface* child(int index) const override {
        const int own = QAccessibleWidget::childCount();
        return index < own ? QAccessibleWidget::child(index) : QAccessible::queryAccessibleInterface(embedded().value(index - own));
    }
    int indexOfChild(const QAccessibleInterface* child) const override {
        const auto found = child ? embedded().indexOf(qobject_cast<QWidget*>(child->object())) : -1;
        return found < 0 ? QAccessibleWidget::indexOfChild(child) : QAccessibleWidget::childCount() + static_cast<int>(found);
    }

    // Qt has the place of what is in a zoomed canvas right, but not its size.
    QRect rect() const override {
        auto box = QAccessibleWidget::rect();
        if (const double scale = drawnScale(*widget()); scale != 1.) box.setSize((QSizeF(box.size()) * scale).toSize());
        return box;
    }

    QAccessible::Role role() const override {
        switch (accessOf(*widget())) {
        case Access::Text: return QAccessible::StaticText;
        case Access::Group: return QAccessible::Grouping;
        // What is in a button is read as part of it. Other buttons could not be reached there.
        case Access::Button: return hasButtons() ? QAccessible::Grouping : QAccessible::Button;
        case Access::Disclosure:
        case Access::Fold:
        case Access::Current: return QAccessible::Button;
        case Access::Radio: return QAccessible::RadioButton;
        case Access::TabList: return QAccessible::PageTabList;
        case Access::Tab: return QAccessible::PageTab;
        // The browser bridge has no headings, and would leave the text out.
#ifdef Q_OS_WASM
        case Access::Heading: return QAccessible::StaticText;
#else
        case Access::Heading: return QAccessible::Heading;
#endif
        case Access::Hidden: return QAccessibleWidget::role();
        case Access::Standard: break;
        }
        if (const auto* text = label()) return text->pixmap().isNull() ? QAccessible::StaticText : QAccessible::Graphic;
#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
        if (qobject_cast<const Switch*>(widget())) return QAccessible::Switch;
#endif
        const auto* source = button();
        if (!source) return QAccessibleWidget::role();
        if (hasMenu()) return QAccessible::ButtonMenu;
        if (!source->isCheckable()) return QAccessible::Button;
        const bool exclusive = source->group() ? source->group()->exclusive() : source->autoExclusive();
        return exclusive ? QAccessible::RadioButton : QAccessible::CheckBox;
    }

    QAccessible::State state() const override {
        auto state = QAccessibleWidget::state();
        if (accessOf(*widget()) == Access::Hidden) state.invisible = true;
        // An empty label or a picture without a name would be a stop where nothing is said.
        if (label() && text(QAccessible::Name).isEmpty()) state.invisible = true;
        const auto* source = button();
        if (!source) return state;
        state.pressed = source->isDown();
        state.hasPopup = hasMenu();
        if (const auto* push = qobject_cast<const QPushButton*>(source)) state.defaultButton = push->isDefault();
        const auto access = accessOf(*widget());
        if (access == Access::Current) return state;
        if (access == Access::Disclosure || access == Access::Fold) {
            state.expandable = true;
            state.expanded = source->isChecked() == (access == Access::Disclosure);
            state.collapsed = !state.expanded;
#if defined(Q_OS_MACOS) && QT_VERSION < QT_VERSION_CHECK(6, 12, 0)
            // Before 6.12 Qt does not tell macOS about the above, only whether something is checked.
            state.checkable = true;
            state.checked = state.expanded;
#endif
            return state;
        }
        state.checkable = source->isCheckable();
        state.checked = source->isChecked();
        if (access == Access::Tab) {
            state.selectable = true;
            state.selected = source->isChecked();
        }
        return state;
    }

    QString text(QAccessible::Text type) const override {
        if (type == QAccessible::Name && widget()->accessibleName().isEmpty()) {
            if (const auto* source = label()) {
                const auto words = source->textFormat() == Qt::PlainText ? source->text() : withoutMarkup(source->text());
                return source->buddy() ? withoutMnemonic(words) : words;
            }
            if (const auto* source = button(); source && !source->text().isEmpty()) return withoutMnemonic(source->text());
        }
        if (type == QAccessible::Accelerator && button())
            return QKeySequence::mnemonic(button()->text()).toString(QKeySequence::NativeText);
        auto own = QAccessibleWidget::text(type);
        if (type == QAccessible::Description && widget()->accessibleDescription().isEmpty()) own = withoutMarkup(own);
        // Qt describes a widget by its tool tip, which for an icon is usually its name again.
        if (type == QAccessible::Description && own == text(QAccessible::Name)) own.clear();
        if (type != QAccessible::Description) return own;
        QStringList all{spokenState(), own};
        if (role() == QAccessible::Button) addWords(*widget(), text(QAccessible::Name), all);
        all.removeAll(QString());
        return all.join(QStringLiteral(", "));
    }

    QList<std::pair<QAccessibleInterface*, QAccessible::Relation>> relations(QAccessible::Relation match) const override {
        auto found = QAccessibleWidget::relations(match);
        if (const auto* source = label(); source && source->buddy() && match & QAccessible::Labelled)
            found.emplaceBack(QAccessible::queryAccessibleInterface(source->buddy()), QAccessible::Labelled);
        return found;
    }

    QStringList actionNames() const override {
        auto names = QAccessibleWidget::actionNames();
        if (!widget()->isEnabled()) return names;
        if (button()) {
            const auto now = state();
            if (now.checkable) names.prepend(toggleAction());
            names.prepend(now.hasPopup ? showMenuAction() : pressAction());
        } else if (accessOf(*widget()) == Access::Button) {
            names.prepend(pressAction());
        }
        return names;
    }

    void doAction(const QString& action) override {
        if (!widget()->isEnabled()) return;
        if (action == showMenuAction() && hasMenu()) {
            qobject_cast<QPushButton*>(widget())->showMenu();
        } else if (action == pressAction() && button()) {
            button()->animateClick();
        } else if (action == pressAction()) {
            QKeyEvent down(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(widget(), &down);
        } else if (action == toggleAction() && button()) {
            button()->toggle();
        } else {
            QAccessibleWidget::doAction(action);
        }
    }

    QList<QAccessible::Attribute> attributeKeys() const override {
        if (accessOf(*widget()) == Access::Heading) return {QAccessible::Attribute::Level};
        return {};
    }
    QVariant attributeValue(QAccessible::Attribute key) const override {
        return attributeKeys().contains(key) ? widget()->property(levelProperty) : QVariant();
    }

private:
    /// The words that are shown in a button, which is read as a whole, and not in its name.
    static void addWords(const QWidget& part, const QString& name, QStringList& all) {
        for (auto* child : part.children()) {
            auto* shown = qobject_cast<QWidget*>(child);
            if (!shown || shown->isHidden()) continue;
            const auto* node = QAccessible::queryAccessibleInterface(shown);
            if (!node || accessOf(*shown) == Access::Hidden) continue;
            const auto words = node->role() == QAccessible::StaticText ? node->text(QAccessible::Name) : QString();
            if (!words.isEmpty() && !name.contains(words, Qt::CaseInsensitive)
                && !all.join(u' ').contains(words, Qt::CaseInsensitive)) all << words;
            addWords(*shown, name, all);
        }
    }
    /// What only a browser has a state for.
    QString spokenState() const {
#ifndef Q_OS_WASM
        if (const auto* source = button(); source && isCurrent(*source) && source->isChecked())
            return QCoreApplication::translate("shadcn", "Current");
#endif
        return {};
    }
    bool hasButtons() const {
        const auto buttons = widget()->findChildren<QAbstractButton*>();
        return std::ranges::any_of(buttons, [this](const auto* part) { return part->isVisibleTo(widget()); });
    }
    QWidgetList embedded() const {
        QWidgetList found;
        const auto* view = qobject_cast<const QGraphicsView*>(widget());
        if (!view || !view->scene()) return found;
        for (auto* item : view->scene()->items(Qt::AscendingOrder))
            if (auto* proxy = qgraphicsitem_cast<QGraphicsProxyWidget*>(item); proxy && proxy->widget()) found.append(proxy->widget());
        return found;
    }
    const QLabel* label() const { return qobject_cast<const QLabel*>(widget()); }
    QAbstractButton* button() const { return qobject_cast<QAbstractButton*>(widget()); }
    bool hasMenu() const {
        const auto* push = qobject_cast<const QPushButton*>(widget());
        return push && push->menu();
    }
};

/// Qt keeps the first interface it is given for a widget, and can ask from inside the
/// constructor, before there is a role. So every control that could be given one gets this.
bool canHaveAccess(const QWidget& widget) {
    const auto* type = widget.metaObject();
    while (type && !QByteArrayView(type->className()).startsWith("shadcn::")) type = type->superClass();
    while (type && QByteArrayView(type->className()).startsWith("shadcn::")) type = type->superClass();
    return type == &QWidget::staticMetaObject || type == &QFrame::staticMetaObject || type == &QPushButton::staticMetaObject
           || type == &QAbstractButton::staticMetaObject
           || qobject_cast<const Switch*>(&widget);
}

bool isInsideOurs(const QWidget* widget) {
    while (widget && !QByteArrayView(widget->metaObject()->className()).startsWith("shadcn::")) widget = widget->parentWidget();
    return widget;
}

/// Qt asks for a class, then for the one it derives from, until something answers. A control
/// with an interface of its own gives it for its own class, so only answer for ours from there.
bool answers(QLatin1StringView type, const QWidget& widget) {
    return type == QLatin1String("QWidget") || type == QLatin1String("QFrame")
           || (type.startsWith(QLatin1String("shadcn::")) && canHaveAccess(widget))
           || ((type == QLatin1String("QLabel") || type == QLatin1String("QGraphicsView")) && isInsideOurs(&widget))
           || widget.property(accessProperty).isValid();
}
QAccessibleInterface* create(const QString& type, QObject* object) {
    auto* widget = qobject_cast<QWidget*>(object);
#ifdef Q_OS_WASM
    if (auto* view = qobject_cast<QAbstractItemView*>(widget)) return createWebView(*view);
#endif
    return widget && answers(QLatin1StringView(type.toLatin1()), *widget) ? new Interface(widget) : nullptr;
}
} // namespace

void registerAccessibility() {
    static const bool registered = (QAccessible::installFactory(create), true);
    static_cast<void>(registered);
#ifdef Q_OS_WASM
    startWebAccessibility();
#endif
}

bool isCurrent(const QWidget& widget) { return accessOf(widget) == Access::Current; }

bool hasOwnFocus(const QWidget& widget) {
    if (!widget.hasFocus() || widget.focusProxy()) return false;
    // A control in a canvas has the focus together with the canvas.
    const auto* canvas = qobject_cast<const QGraphicsView*>(&widget);
    const auto* item = canvas && canvas->scene() ? canvas->scene()->focusItem() : nullptr;
    return !qgraphicsitem_cast<const QGraphicsProxyWidget*>(item);
}

double drawnScale(const QWidget& widget) {
    const auto* proxy = widget.window()->graphicsProxyWidget();
    return proxy && proxy->scene() && !proxy->scene()->views().isEmpty()
               ? proxy->scene()->views().constFirst()->transform().m11() : 1;
}

bool canBeNodeBody(const QWidget& widget) {
    for (const auto* type = widget.metaObject(); type; type = type->superClass()) {
        const QLatin1StringView name(type->className());
        if (answers(name, widget)) return true;
        if (name.startsWith(u'Q')) return false;
    }
    return false;
}

void setAccess(QWidget& widget, Access access) {
    registerAccessibility();
    const bool first = !widget.property(accessProperty).isValid();
    widget.setProperty(accessProperty, static_cast<int>(access));
    auto* button = qobject_cast<QAbstractButton*>(&widget);
    if (!first || !button) return;
    // Qt reports the change as one of a check mark, which a disclosure does not have.
    QObject::connect(button, &QAbstractButton::toggled, button, [button] {
        QAccessibleEvent described(button, QAccessible::DescriptionChanged);
        QAccessible::updateAccessibility(&described);
#ifdef Q_OS_WASM
        updateWebAccessibility(*button);
#endif
        if (const auto access = accessOf(*button); access != Access::Disclosure && access != Access::Fold) return;
        QAccessible::State changed;
        changed.expanded = true;
        QAccessibleStateChangeEvent event(button, changed);
        QAccessible::updateAccessibility(&event);
    });
}

void setHeading(QLabel& label, int level) {
    label.setProperty(levelProperty, level);
    setAccess(label, Access::Heading);
}

void announce(QWidget& widget, const QString& text, bool urgent) {
    if (widget.isVisible()) speak(widget, text, urgent);
}

void speak(QObject& from, const QString& text, bool urgent) {
    if (text.isEmpty()) return;
    QAccessibleAnnouncementEvent event(&from, text);
    event.setPoliteness(urgent ? QAccessible::AnnouncementPoliteness::Assertive
                               : QAccessible::AnnouncementPoliteness::Polite);
    QAccessible::updateAccessibility(&event);
#ifdef Q_OS_WASM
    announceOnWeb(text, urgent);
#endif
}

void announceCurrent(QAbstractItemView& list) {
    QObject::connect(list.selectionModel(), &QItemSelectionModel::currentChanged, &list, [&list](const QModelIndex& now) {
        if (!now.isValid() || hasOwnFocus(list)) return;
        const auto text = now.data(Qt::AccessibleTextRole).toString();
        announce(list, text.isEmpty() ? now.data(Qt::DisplayRole).toString() : text);
    });
}

void announceError(QWidget& field, const QString& message) {
    if (message.isEmpty() || field.accessibleDescription() == message) return;
    announce(field, field.accessibleName().isEmpty() ? message : field.accessibleName() + QStringLiteral(": ") + message);
}

bool appearsLate(const QWidget& widget) {
    const auto* window = widget.window()->windowHandle();
    return window && window->isVisible();
}

} // namespace shadcn::detail
