// SPDX-License-Identifier: MIT
// Every component in the gallery: what the keyboard can reach has a name and a role that the
// platform passes on. macOS and browsers leave the generic ones out, or as an unnamed box.
// What is read out is words, never markup, and there are no silent stops.
#include <QAccessible>
#include <QApplication>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QAbstractScrollArea>
#include <QSet>
#include <QTest>
#include <QVBoxLayout>

#include <shadcn/widgets.hpp>

#include "../examples/gallery/demos.hpp"

namespace {
bool isGeneric(QAccessible::Role role) {
    switch (role) {
    case QAccessible::NoRole:
    case QAccessible::Client:
    case QAccessible::Border:
    case QAccessible::Pane:
    case QAccessible::ToolBar:
    case QAccessible::LayeredPane: return true;
    default: return false;
    }
}

/// Nothing says what these are but their name. Most are for the pointer too, so Tab may not get there.
bool needsName(QAccessible::Role role) {
    switch (role) {
    case QAccessible::Button:
    case QAccessible::ButtonMenu:
    case QAccessible::CheckBox:
    case QAccessible::RadioButton:
    case QAccessible::PageTab:
    case QAccessible::ComboBox:
    case QAccessible::EditableText:
    case QAccessible::Slider:
    case QAccessible::SpinBox:
    case QAccessible::ProgressBar:
    case QAccessible::List:
    case QAccessible::Table:
    case QAccessible::Tree: return true;
    default: return false;
    }
}

/// A button is read as a whole, so what it shows has to be in its name or its description.
void checkButton(QAccessibleInterface& button, const QAccessibleInterface& part, QStringList& problems) {
    const auto said = button.text(QAccessible::Name) + u' ' + button.text(QAccessible::Description);
    for (int i = 0; i < part.childCount(); ++i) {
        auto* child = part.child(i);
        if (!child || !child->isValid() || child->state().invisible) continue;
        const auto text = child->text(QAccessible::Name);
        if (child->role() == QAccessible::StaticText && !said.contains(text, Qt::CaseInsensitive))
            problems << QStringLiteral("\"%1\" does not say \"%2\"").arg(button.text(QAccessible::Name), text);
        if (child->role() == QAccessible::Button || child->role() == QAccessible::CheckBox)
            problems << QStringLiteral("\"%1\" has the button \"%2\" in it").arg(button.text(QAccessible::Name), text);
        checkButton(button, *child, problems);
    }
}

void check(QAccessibleInterface& node, QStringList& problems) {
    const auto state = node.state();
    if (state.invisible) return;
    auto* widget = qobject_cast<QWidget*>(node.object());
    if (widget && !widget->focusProxy() && widget->isEnabled() && widget->focusPolicy() & Qt::TabFocus) {
        const auto text = node.text(QAccessible::Name);
        const bool generic = isGeneric(node.role());
        if (text.isEmpty() || generic)
            problems << QStringLiteral("%1 \"%2\" in %3: %4").arg(widget->metaObject()->className(), text,
                widget->parentWidget() ? widget->parentWidget()->metaObject()->className() : "nothing",
                text.isEmpty() ? QStringLiteral("no name") : QStringLiteral("no role"));
    }
    for (const auto kind : {QAccessible::Name, QAccessible::Description})
        if (const auto text = node.text(kind); Qt::mightBeRichText(text))
            problems << QStringLiteral("%1 \"%2\": markup").arg(widget ? widget->metaObject()->className() : "a part", text);
    if (widget && needsName(node.role()) && widget->isVisible() && node.text(QAccessible::Name).isEmpty())
        problems << QStringLiteral("%1 in %2: unnamed").arg(widget->metaObject()->className(),
            widget->parentWidget() ? widget->parentWidget()->metaObject()->className() : "nothing");
    if (node.role() == QAccessible::Button) checkButton(node, node, problems);
    const bool silent = node.role() == QAccessible::Graphic || node.role() == QAccessible::StaticText;
    if (widget && silent && widget->isVisible() && !widget->visibleRegion().isEmpty() && node.text(QAccessible::Name).isEmpty())
        problems << QStringLiteral("%1 in %2: silent %3").arg(widget->metaObject()->className(),
            widget->parentWidget() ? widget->parentWidget()->metaObject()->className() : "nothing",
            node.role() == QAccessible::Graphic ? QStringLiteral("image") : QStringLiteral("text"));
    for (int i = 0; i < node.childCount(); ++i)
        if (auto* child = node.child(i); child && child->isValid()) check(*child, problems);
}
} // namespace

class GalleryAccessibilityTest : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        shadcn::install(*qApp, shadcn::Theme::neutral(), shadcn::MotionPolicy::Reduced);
        QAccessible::setActive(true);
    }
    void everyControlHasANameAndARole_data() {
        QTest::addColumn<QString>("component");
        for (const auto& component : gallery::components()) QTest::newRow(qPrintable(component)) << component;
    }
    void everyControlHasANameAndARole() {
        QFETCH(QString, component);
        const std::unique_ptr<QWidget> demo(gallery::demo(component));
        demo->resize(1000, 800);
        demo->show();
        QCoreApplication::processEvents();
        QStringList problems;
        check(*QAccessible::queryAccessibleInterface(demo.get()), problems);
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(u'\n')));
    }
    void theKeyboardIsNeverTrapped_data() { everyControlHasANameAndARole_data(); }
    void theKeyboardIsNeverTrapped() {
        QFETCH(QString, component);
        QWidget window;
        auto* column = new QVBoxLayout(&window);
        auto* demo = gallery::demo(component);
        auto* before = new QLineEdit(&window);
        auto* after = new QLineEdit(&window);
        column->addWidget(before);
        column->addWidget(demo, 1);
        column->addWidget(after);
        window.resize(1000, 860);
        window.show();
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        // All the way through, whatever there is on the way. An editor lets go with Shift+Tab only.
        before->setFocus(Qt::TabFocusReason);
        QPointer<QWidget> at = before;
        bool kept = false;
        for (int i = 0; i < 400 && at && at != after && !kept; ++i) {
            QTest::keyClick(at, Qt::Key_Tab);
            kept = QApplication::focusWidget() == at && qobject_cast<QPlainTextEdit*>(at);
            at = QApplication::focusWidget();
        }
        QVERIFY2(at == after || kept, qPrintable(QStringLiteral("stays at %1 \"%2\"")
                     .arg(at ? at->metaObject()->className() : "nothing", at ? at->accessibleName() : QString())));
        QStringList problems;
        for (const auto& widget : demo->findChildren<QWidget*>()) {
            const QPointer<QWidget> control = widget;
            if (!control || !control->isVisible() || !control->isEnabled() || !(control->focusPolicy() & Qt::TabFocus)) continue;
            control->setFocus(Qt::TabFocusReason);
            const QPointer<QWidget> start = QApplication::focusWidget();
            if (!start || start->window() != &window) continue;
            // A range or a time has a few parts of its own to go through first. An editor can keep
            // Tab for itself, so long as Shift+Tab leaves it.
            for (int i = 0; i < 8 && QApplication::focusWidget() == start; ++i) QTest::keyClick(start, Qt::Key_Tab);
            for (int i = 0; i < 8 && QApplication::focusWidget() == start; ++i)
                QTest::keyClick(start, Qt::Key_Backtab, Qt::ShiftModifier);
            if (QApplication::focusWidget() == start)
                problems << QStringLiteral("%1 \"%2\"").arg(start->metaObject()->className(), start->accessibleName())
                                + QStringLiteral(" from %1").arg(control ? control->metaObject()->className() : "nothing");
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(u'\n')));
    }
};

QTEST_MAIN(GalleryAccessibilityTest)
#include "gallery_accessibility_test.moc"
