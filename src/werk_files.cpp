// SPDX-License-Identifier: MIT
#include <shadcn/werk_files.hpp>
#include <shadcn/werk_icons.hpp>

#include "accessibility.hpp"
#include "code_font.hpp"
#include "werk_editor_layout.hpp"
#include "werk_highlighter.hpp"
#include "focus_ring.hpp"
#include "glyphs.hpp"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDrag>
#include <QDragEnterEvent>
#include <QGraphicsPixmapItem>
#include <QGraphicsView>
#include <QHeaderView>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QSplitterHandle>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QSet>
#include <QShortcut>
#include <QStandardItemModel>
#include <QTextBlock>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <utility>

namespace shadcn {
namespace {

const QString tabMime = QStringLiteral("application/x-n8n-werk-tab");
const QString treeMime = QStringLiteral("application/x-n8n-werk-tree-path");

QColor colour(const QWidget& owner, Role role) {
    return detail::ringColor(detail::ringTheme(owner), role);
}

// QPushButton, QTabBar and QMenu treat ampersands as accelerators. Labels
// supplied by a project should neither introduce shortcuts nor lose text.
QString literal(QString text) {
    return text.replace('&', QStringLiteral("&&")).replace('\t', ' ');
}

QString tip(const QString& text) {
    return QStringLiteral("<qt>%1</qt>").arg(text.toHtmlEscaped().replace('\n', QStringLiteral("<br>")));
}

QLabel* plainLabel(QWidget* parent, const QString& text = {}) {
    auto* label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setText(text);
    return label;
}

Button* smallButton(QWidget* parent, const QString& text, const QString& description = {}) {
    auto* button = new Button(text, parent);
    button->setVariant(Variant::Ghost);
    button->setButtonSize(description.isEmpty() ? ButtonSize::Sm : ButtonSize::IconSm);
    if (!description.isEmpty()) {
        button->setAccessibleName(description);
        button->setToolTip(tip(description));
    }
    return button;
}

void popupBelow(QWidget& button, QMenu& menu) {
    const int x = button.isRightToLeft() ? button.width() - menu.sizeHint().width() : 0;
    menu.popup(button.mapToGlobal(QPoint(x, button.height() + 3)));
}

void clearMenu(QMenu& menu) {
    // clear() deletes owned actions, but not the QMenus behind submenu actions.
    for (auto* action : menu.actions()) {
        if (auto* sub = action->menu(); sub && sub->parent() == &menu) sub->deleteLater();
    }
    menu.clear();
}

void edgeMenu(QMenu& menu, const QString& label, const std::function<void(Qt::Edge)>& callback) {
    auto* sub = new DropdownMenu(&menu);
    sub->setTitle(label);
    sub->setIcon(werkIcon("split-horizontal"));
    menu.addMenu(sub);
    const auto add = [sub, callback](const QString& title, Qt::Edge edge) {
        const auto name = edge == Qt::RightEdge ? "panel-right" : edge == Qt::LeftEdge ? "panel-left" :
                          edge == Qt::TopEdge ? "panel-top" : "panel-bottom";
        sub->addAction(werkIcon(name), title, sub, [callback, edge] { callback(edge); });
    };
    add(QObject::tr("Right"), Qt::RightEdge);
    add(QObject::tr("Down"), Qt::BottomEdge);
    add(QObject::tr("Left"), Qt::LeftEdge);
    add(QObject::tr("Up"), Qt::TopEdge);
}

class DropIndicator final : public QWidget {
public:
    explicit DropIndicator(QWidget* parent) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const auto ink = colour(*this, Role::Primary);
        p.setBrush(detail::ringAlpha(ink, 0.12));
        p.setPen(detail::ringAlpha(ink, 0.55));
        p.drawRect(rect().adjusted(0, 0, -1, -1));
    }
};

PaneManager* managerOf(const QWidget* widget) {
    for (auto* parent = widget->parentWidget(); parent; parent = parent->parentWidget()) {
        if (auto* manager = qobject_cast<PaneManager*>(parent)) return manager;
    }
    return nullptr;
}

QString draggedTab(const QDropEvent* event) {
    return QString::fromUtf8(event->mimeData()->data(tabMime));
}

void acceptMove(QDropEvent* event) {
    event->setDropAction(Qt::MoveAction);
    event->accept();
}

Button* fileTool(QWidget* owner, const QString& glyph, const QString& name) {
    auto* button = smallButton(owner, {}, name);
    button->setButtonSize(ButtonSize::IconXs);
    button->setFixedSize(25, 24);
    button->setIconSize({14, 14});
    button->setIcon(werkIcon(glyph));
    return button;
}

// A compact document tab has a 14px file glyph, a 6px gap and a stable close
// slot. An unsaved marker replaces the cross, never shifting the label.
class TabClose final : public Button {
public:
    explicit TabClose(QWidget* owner) : Button({}, owner) {
        setButtonSize(ButtonSize::IconXs);
        setVariant(Variant::Ghost);
        setFixedSize(21, 21);
        setIconSize({12, 12});
        setFocusPolicy(Qt::NoFocus);
    }
    bool dirty = false;
protected:
    void paintEvent(QPaintEvent* event) override {
        if (!dirty || underMouse()) return Button::paintEvent(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(colour(*this, Role::MutedForeground));
        painter.drawEllipse(rect().center(), 3, 3);
    }
};

class DocumentBar final : public QTabBar {
public:
    explicit DocumentBar(QWidget* parent) : QTabBar(parent) {
        setDocumentMode(true);
        setDrawBase(false);
        setUsesScrollButtons(true);
        setExpanding(false);
        setElideMode(Qt::ElideMiddle);
        setSelectionBehaviorOnRemove(SelectPreviousTab);
        setMovable(true);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setIconSize({14, 14});
        setFixedHeight(26);
        auto f = font();
        f.setPixelSize(11);
        f.setWeight(QFont::Medium);
        f.setLetterSpacing(QFont::AbsoluteSpacing, .25);
        setFont(f);
        new detail::FocusRing(*this);
    }
    QSize tabSizeHint(int index) const override {
        const int label = fontMetrics().size(Qt::TextShowMnemonic, tabText(index)).width();
        return {std::min(222, label + 38 + (tabButton(index, RightSide) ? 21 : 0)), 26};
    }
    QSize minimumTabSizeHint(int index) const override { return tabSizeHint(index); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const int hovered = underMouse() ? tabAt(mapFromGlobal(QCursor::pos())) : -1;
        for (int i = 0; i < count(); ++i) {
            const QRect bounds = tabRect(i);
            if (!bounds.intersects(rect())) continue;
            const auto tab = bounds.adjusted(isRightToLeft() ? 2 : 0, 0, isRightToLeft() ? 0 : -2, 0);
            const bool selected = i == currentIndex();
            if (selected || hovered == i) {
                p.setPen(selected ? colour(*this, Role::Border) : QColor(Qt::transparent));
                p.setBrush(colour(*this, selected ? Role::Card : Role::Accent));
                const auto radius = std::max(0., detail::ringTheme(*this).radius() - 3.);
                p.drawRoundedRect(QRectF(tab).adjusted(.5, .5, -.5, -.5), radius, radius);
            }
            const auto visual = [this, &tab](int x, int y, int w, int h) {
                return QStyle::visualRect(layoutDirection(), tab, QRect(tab.x() + x, tab.y() + y, w, h));
            };
            auto* close = tabButton(i, RightSide);
            if (close) close->move(visual(tab.width() - 23, 2, 21, 21).topLeft());
            p.setPen(colour(*this, selected ? Role::Foreground : Role::MutedForeground));
            tabIcon(i).paint(&p, visual(8, 6, 14, 14));
            const auto text = visual(28, 0, tab.width() - (close ? 53 : 32), 26);
            p.drawText(text, Qt::AlignVCenter | Qt::AlignLeading | Qt::TextShowMnemonic,
                       fontMetrics().elidedText(tabText(i), Qt::ElideMiddle, text.width(), Qt::TextShowMnemonic));
        }
    }
};

class PaneHandle final : public ResizableHandle {
public:
    using ResizableHandle::ResizableHandle;
protected:
    void paintEvent(QPaintEvent* event) override {
        if (underMouse() || hasFocus()) return ResizableHandle::paintEvent(event);
        // Keep a visible boundary even when the workspace owns the frame
        // and neither adjacent pane draws its own outline.
        QPainter p(this);
        const int line = std::max(1, qRound(detail::ringTheme(*this).surfaces().dividerWidth));
        const auto ink = colour(*this, Role::Border);
        if (orientation() == Qt::Horizontal) p.fillRect((width()-line)/2, 0, line, height(), ink);
        else p.fillRect(0, (height()-line)/2, width(), line, ink);
    }
};

class PaneSplit final : public ResizablePanelGroup {
public:
    PaneSplit(Qt::Orientation axis, QWidget* parent) : ResizablePanelGroup(axis, parent), original(axis) {
        setHandleWidth(8);
    }
    void configure(bool framed, int threshold, int minimum) {
        // Qt expands the hit area of a one-pixel handle over its neighbours.
        // Unframed panes therefore meet at the rule without an empty band.
        const int extent = framed ? 8 : 1;
        if (handleWidth() != extent) setHandleWidth(extent);
        threshold_ = threshold;
        minimum_ = minimum;
        reflow();
    }
protected:
    QSplitterHandle* createHandle() override { return new PaneHandle(orientation(), this); }
    void resizeEvent(QResizeEvent* event) override {
        // Save the old sizes before QSplitter clamps both columns to the
        // new width. Otherwise the original divider position is lost.
        reflow();
        ResizablePanelGroup::resizeEvent(event);
    }
private:
    const Qt::Orientation original;
    int threshold_ = 0;
    int minimum_ = 120;
    QList<int> horizontal_, vertical_;

    void reflow() {
        if (count() != 2) return;
        const auto axis = threshold_ && width() < threshold_ ? Qt::Vertical : original;
        const bool changed = orientation() != axis;
        if (changed && isVisible()) {
            auto& prior = axis == Qt::Vertical ? horizontal_ : vertical_;
            const auto current = panelSizes();
            if (current.value(0) > 0 && current.value(1) > 0) prior = current;
        }
        // Each nested split responds to its own width, even when the outer
        // window is unchanged. Release the column constraint when stacked.
        const int limit = axis == Qt::Horizontal ? minimum_ : 120;
        for (int i = 0; i < count(); ++i)
            if (widget(i)->minimumWidth() != limit) widget(i)->setMinimumWidth(limit);
        if (!changed) return;
        setOrientation(axis);
        const auto& restore = axis == Qt::Horizontal ? horizontal_ : vertical_;
        setPanelSizes(restore.isEmpty() ? QList<int>{1000, 1000} : restore);
    }
};

// Both the document strip and standalone viewers use the same 38px toolbar.
class FileBar final : public QWidget {
public:
    explicit FileBar(QWidget* parent) : QWidget(parent) { setFixedHeight(38); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(detail::ringAlpha(colour(*this, Role::Muted), .6));
        const auto r = parentWidget()->property("shadcnFlushBar").toBool() ? 0. : detail::ringTheme(*this).radius();
        p.drawRoundedRect(rect().adjusted(0, 0, 0, qCeil(r)), r, r);
        p.fillRect(0, height() - 1, width(), 1, colour(*this, Role::Border));
    }
};

class FileFooter final : public QWidget {
public:
    explicit FileFooter(QWidget* owner) : QWidget(owner) { setFixedHeight(37); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(0, 0, width(), 1, colour(*this, Role::Border));
    }
};

} // namespace

NewTabMenu::NewTabMenu(QWidget* parent) : DropdownMenu(parent) {
    setAccessibleName(tr("New tab"));
    setChoices({{QStringLiteral("new"), tr("New document")}});
}

void NewTabMenu::setChoices(const QList<Choice>& choices) {
    choices_ = choices;
    rebuild();
}

void NewTabMenu::setSplitEnabled(bool enabled) {
    if (split_ == enabled) return;
    split_ = enabled;
    rebuild();
}

void NewTabMenu::rebuild() {
    clearMenu(*this);
    QString section;
    for (const auto& choice : std::as_const(choices_)) {
        if (choice.id.isEmpty()) continue;
        if (section != choice.section) {
            if (!isEmpty()) addSeparatorLine();
            section = choice.section;
            if (!section.isEmpty()) addLabel(literal(section));
        }
        auto& item = addItem(literal(choice.label), [this, id = choice.id] { emit actionRequested(id); });
        item.setData(choice.id);
        item.setEnabled(choice.enabled);
        item.setIcon(choice.icon);
    }
    if (split_) {
        if (!isEmpty()) addSeparatorLine();
        edgeMenu(*this, tr("Split pane"), [this](Qt::Edge edge) { emit splitRequested(edge); });
    }
}

DocumentTabStrip::DocumentTabStrip(QWidget* parent)
    : QWidget(parent), bar_(new DocumentBar(this)), menu_(new NewTabMenu(this)) {
    setAcceptDrops(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFocusProxy(bar_);
    bar_->setAccessibleName(tr("Open documents"));
    bar_->setAccessibleDescription(tr("Use the arrow keys to select, Ctrl+Shift+Arrow to move and Delete to close."));
    bar_->installEventFilter(this);
    setFixedHeight(38);
    auto* surface = new FileBar(this);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(surface);
    transfer_ = fileTool(surface, "transfer", tr("Move to other pane"));
    transfer_->hide();
    connect(transfer_, &Button::clicked, this, [this] { emit transferRequested(currentId()); });
    auto* add = fileTool(surface, "plus", tr("New tab"));
    auto* row = new QHBoxLayout(surface);
    row->setContentsMargins(6, 5, 6, 5);
    row->setSpacing(4);
    row->addWidget(bar_, 1);
    row->addWidget(transfer_);
    row->addWidget(add);
    connect(add, &Button::clicked, this, [this, add] { popupBelow(*add, *menu_); });
    connect(bar_, &QTabBar::currentChanged, this, [this] { syncCurrent(); });
    connect(bar_, &QTabBar::tabMoved, this, [this](int from, int to) {
        emit tabMoved(bar_->tabData(to).toString(), from, to);
    });
}

void DocumentTabStrip::setTransferVisible(bool visible) { transfer_->setVisible(visible); }

int DocumentTabStrip::count() const { return bar_->count(); }

QStringList DocumentTabStrip::tabIds() const {
    QStringList result;
    for (int i = 0; i < count(); ++i) result.append(bar_->tabData(i).toString());
    return result;
}

int DocumentTabStrip::indexOf(const QString& id) const {
    for (int i = 0; i < count(); ++i) {
        if (bar_->tabData(i).toString() == id) return i;
    }
    return -1;
}

DocumentTab DocumentTabStrip::tab(const QString& id) const { return tabs_.value(id); }
QString DocumentTabStrip::currentId() const { return bar_->tabData(bar_->currentIndex()).toString(); }

void DocumentTabStrip::syncCurrent() {
    const auto id = currentId();
    if (id == current_) return;
    current_ = id;
    transfer_->setEnabled(!id.isEmpty());
    const auto move = tr("Move %1 to other pane").arg(tab(id).title);
    transfer_->setAccessibleName(move);
    transfer_->setToolTip(tip(move));
    emit currentChanged(id);
}

bool DocumentTabStrip::addTab(const DocumentTab& item) {
    if (item.id.isEmpty() || tabs_.contains(item.id)) return false;
    tabs_.insert(item.id, item);
    {
        // QTabBar selects its first item before it has tabData.
        const QSignalBlocker block(bar_);
        const int i = bar_->addTab(literal(item.title));
        bar_->setTabData(i, item.id);
        if (item.closable) {
            auto* close = new TabClose(bar_);
            bar_->setTabButton(i, QTabBar::RightSide, close);
            connect(close, &Button::clicked, this, [this, id = item.id] {
                if (tab(id).pinned) setPinned(id, false);
                else requestClose(id);
            });
        }
        refresh();
        bar_->setCurrentIndex(i);
    }
    syncCurrent();
    return true;
}

bool DocumentTabStrip::removeTab(const QString& id) {
    const int i = indexOf(id);
    if (i < 0) return false;
    tabs_.remove(id);
    {
        const QSignalBlocker block(bar_);
        bar_->removeTab(i);
        refresh();
    }
    syncCurrent();
    return true;
}

bool DocumentTabStrip::moveTab(const QString& id, int index) {
    const int from = indexOf(id);
    if (from < 0 || index < 0 || index >= count()) return false;
    if (from != index) bar_->moveTab(from, index);
    return true;
}

void DocumentTabStrip::setCurrentId(const QString& id) {
    const int i = indexOf(id);
    if (i >= 0) bar_->setCurrentIndex(i);
}

void DocumentTabStrip::setDirty(const QString& id, bool dirty) {
    auto it = tabs_.find(id);
    if (it == tabs_.end() || it->dirty == dirty) return;
    it->dirty = dirty;
    refresh();
    emit dirtyChanged(id, dirty);
}

void DocumentTabStrip::setPinned(const QString& id, bool pinned) {
    auto it = tabs_.find(id);
    if (it == tabs_.end() || !it->closable || it->pinned == pinned) return;
    it->pinned = pinned;
    refresh();
    emit pinnedChanged(id, pinned);
}

void DocumentTabStrip::setTabTitle(const QString& id, const QString& title) {
    if (!tabs_.contains(id)) return;
    tabs_[id].title = title;
    refresh();
}

void DocumentTabStrip::requestClose(const QString& id) {
    if (tabs_.contains(id) && tab(id).closable) emit tabCloseRequested(id);
}

void DocumentTabStrip::refresh() {
    QHash<QString, int> occurrences;
    for (const auto& item : std::as_const(tabs_)) ++occurrences[item.title];
    for (int i = 0; i < count(); ++i) {
        const auto item = tab(bar_->tabData(i).toString());
        QString label = item.title;
        if (occurrences.value(item.title) > 1 && !item.hint.isEmpty()) label += QStringLiteral("  ") + item.hint;
        QString description = item.title;
        if (!item.hint.isEmpty()) description += '\n' + item.hint;
        if (item.dirty) {
            description += '\n' + tr("Unsaved changes");
        }
        if (item.pinned) description += '\n' + tr("Pinned");
        bar_->setTabText(i, literal(label));
        // Qt reads a tab's tool tip out as it stands, so leave the escaping to names that need it.
        bar_->setTabToolTip(i, Qt::mightBeRichText(description) ? tip(description) : description);
        bar_->setAccessibleTabName(i, description);
        bar_->setTabIcon(i, item.icon.isNull() ? FileThemeIcon::iconFor(*this, {}, item.title, false) : item.icon);
        if (auto* button = static_cast<TabClose*>(bar_->tabButton(i, QTabBar::RightSide))) {
            button->dirty = item.dirty && !item.pinned;
            button->setIcon(werkIcon(item.pinned ? "pin" : "x"));
            button->update();
            const auto name = (item.pinned ? tr("Unpin %1") : tr("Close %1")).arg(item.title);
            button->setAccessibleName(name);
            button->setToolTip(tip(name));
        }
    }
}

void DocumentTabStrip::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) {
        bar_->update();
        refresh();
    }
}

void DocumentTabStrip::showMenu(int index, const QPoint& globalPos) {
    if (index < 0) return;
    const auto item = tab(bar_->tabData(index).toString());
    auto* menu = new ContextMenu(this);
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    menu->addLabel(literal(item.title));
    emit populateTabMenu(item.id, menu);
    if (item.closable) {
        menu->addItem(item.pinned ? tr("Unpin tab") : tr("Pin tab"),
                      [this, item] { setPinned(item.id, !item.pinned); });
        menu->addItem(tr("Close"), [this, item] { requestClose(item.id); });
    }
    QStringList others, right;
    for (int i = 0; i < count(); ++i) {
        const auto other = tab(bar_->tabData(i).toString());
        if (i == index || !other.closable || other.pinned) continue;
        others.append(other.id);
        if (i > index) right.append(other.id);
    }
    const auto close = [this](const QStringList& ids) {
        for (const auto& id : ids) requestClose(id);
    };
    if (!others.isEmpty()) menu->addItem(tr("Close others"), [=] { close(others); });
    if (!right.isEmpty()) menu->addItem(tr("Close to the right"), [=] { close(right); });
    menu->popup(globalPos);
}

bool DocumentTabStrip::eventFilter(QObject* watched, QEvent* event) {
    if (watched != bar_) return QWidget::eventFilter(watched, event);
    const int current = bar_->currentIndex();
    if (event->type() == QEvent::ContextMenu) {
        auto* context = static_cast<QContextMenuEvent*>(event);
        const bool keyboard = context->reason() == QContextMenuEvent::Keyboard;
        showMenu(keyboard ? current : bar_->tabAt(context->pos()),
                 keyboard ? bar_->mapToGlobal(bar_->tabRect(current).bottomLeft()) : context->globalPos());
        return true;
    }
    if (event->type() == QEvent::KeyPress && current >= 0) {
        const auto* key = static_cast<QKeyEvent*>(event);
        const auto mods = key->modifiers();
        if (key->matches(QKeySequence::Close) || (key->key() == Qt::Key_Delete && !tab(currentId()).pinned)) {
            requestClose(currentId());
            return true;
        }
        if (key->key() == Qt::Key_F10 && mods == Qt::ShiftModifier) {
            showMenu(current, bar_->mapToGlobal(bar_->tabRect(current).bottomLeft()));
            return true;
        }
        if (key->key() == Qt::Key_Left || key->key() == Qt::Key_Right) {
            const int delta = ((key->key() == Qt::Key_Right) != isRightToLeft()) ? 1 : -1;
            const int next = (current + delta + count()) % count();
            if (mods == Qt::AltModifier || mods == (Qt::ControlModifier | Qt::ShiftModifier)) moveTab(currentId(), next);
            else bar_->setCurrentIndex(next);
            return true;
        }
        if (key->key() == Qt::Key_Home || key->key() == Qt::Key_End) {
            bar_->setCurrentIndex(key->key() == Qt::Key_Home ? 0 : count() - 1);
            return true;
        }
    }
    if (event->type() == QEvent::MouseButtonPress) {
        const auto* mouse = static_cast<QMouseEvent*>(event);
        pressPos_ = mouse->position().toPoint();
        const int i = bar_->tabAt(pressPos_);
        if (i < 0) return false;
        const auto id = bar_->tabData(i).toString();
        if (mouse->button() == Qt::MiddleButton) {
            if (!tab(id).pinned) requestClose(id);
            return true;
        }
        if (mouse->button() == Qt::LeftButton) {
            pressedId_ = id;
            bar_->setFocus(Qt::MouseFocusReason);
            bar_->setCurrentIndex(i);
            return true;
        }
    }
    if (event->type() == QEvent::MouseButtonRelease) pressedId_.clear();
    if (event->type() == QEvent::MouseMove && !pressedId_.isEmpty() && bar_->isMovable()) {
        const auto* mouse = static_cast<QMouseEvent*>(event);
        const auto pos = mouse->position().toPoint();
        if (!(mouse->buttons() & Qt::LeftButton)) pressedId_.clear();
        else if ((pos - pressPos_).manhattanLength() >= QApplication::startDragDistance()) {
            // Stay in the strip for immediate reordering. Only enter Qt's drag
            // loop once the pointer leaves it to dock elsewhere.
            if (bar_->rect().contains(pos)) {
                const int over = bar_->tabAt(pos);
                if (over >= 0 && over != indexOf(pressedId_)) {
                    moveTab(pressedId_, over);
                    pressPos_ = pos;
                }
            } else if (managerOf(this)) {
                const auto id = std::exchange(pressedId_, {});
                auto* drag = new QDrag(this);
                auto* mime = new QMimeData;
                mime->setData(tabMime, id.toUtf8());
                drag->setMimeData(mime);
                drag->setPixmap(bar_->grab(bar_->tabRect(indexOf(id))));
                managerOf(this)->execDockDrag(drag);
            }
        }
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

bool DocumentTabStrip::canDropTab(const QDropEvent* event) const {
    const auto* source = qobject_cast<DocumentTabStrip*>(event->source());
    const auto* manager = managerOf(this);
    return source && manager && managerOf(source) == manager && event->mimeData()->hasFormat(tabMime)
        && !source->tab(draggedTab(event)).id.isEmpty();
}

void DocumentTabStrip::dragEnterEvent(QDragEnterEvent* event) {
    if (canDropTab(event)) acceptMove(event);
    else event->ignore();
}

void DocumentTabStrip::dragMoveEvent(QDragMoveEvent* event) {
    if (canDropTab(event)) acceptMove(event);
    else event->ignore();
}

void DocumentTabStrip::dropEvent(QDropEvent* event) {
    event->ignore();
    if (!canDropTab(event)) return;
    auto* manager = managerOf(this);
    const int i = bar_->tabAt(bar_->mapFrom(this, event->position().toPoint()));
    for (const auto& pane : manager->paneIds()) {
        if (manager->strip(pane) == this && manager->moveTab(draggedTab(event), pane, i)) {
            acceptMove(event);
            return;
        }
    }
}

TabPath::TabPath(QWidget* parent)
    : QWidget(parent), ancestors_(new QHBoxLayout), step_(smallButton(this, {})), rename_(new Input(this)),
      actions_(fileTool(this, "pencil", tr("Rename thread"))), archive_(fileTool(this, "archive", tr("Archive thread"))),
      threadMenu_(new DropdownMenu(this)),
      archived_(new Badge(tr("Archived"), this)), conflicts_(smallButton(this, {})) {
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(4);
    ancestors_->setSpacing(4);
    step_->setButtonSize(ButtonSize::Xs);
    auto titleFont = font();
    titleFont.setPixelSize(14); // ButtonSize::Xs scales this to 12px.
    step_->setFont(titleFont);
    row->addLayout(ancestors_);
    row->addWidget(step_);
    row->addWidget(rename_);
    row->addWidget(archived_);
    row->addWidget(actions_);
    row->addWidget(archive_);
    row->addWidget(conflicts_);
    row->addStretch();
    setAccessibleName(tr("Thread path"));
    archived_->setTextFormat(Qt::PlainText);
    archived_->setVariant(Variant::Outline);
    step_->setMaximumWidth(220);
    step_->installEventFilter(this);
    rename_->setAccessibleName(tr("Tab name"));
    rename_->setMaxLength(100);
    rename_->setMaximumWidth(220);
    rename_->installEventFilter(this);
    rename_->hide();
    connect(step_, &Button::clicked, this, [this] { emit conversationRequested(id_); });
    connect(actions_, &Button::clicked, this, &TabPath::beginRename);
    connect(archive_, &Button::clicked, this, [this] {
        emit actionRequested(id_, archived_->isHidden() ? QStringLiteral("archive") : QStringLiteral("restore"));
    });
    step_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(step_, &QWidget::customContextMenuRequested, this, [this] { popupBelow(*step_, *threadMenu_); });
    connect(rename_, &Input::editingFinished, this, [this] { finishRename(true); });
    connect(conflicts_, &Button::clicked, this, [this] { emit resolveRequested(id_); });
    setConflictCount(-1);
    setThread({}, tr("New thread"));
}

void TabPath::setAncestors(const QStringList& labels) {
    while (auto* item = ancestors_->takeAt(0)) {
        item->widget()->hide();
        item->widget()->deleteLater();
        delete item;
    }
    int index = 0;
    for (const auto& label : labels) {
        auto* button = smallButton(this, literal(label));
        button->setAccessibleName(label);
        button->setButtonSize(ButtonSize::Xs);
        auto pathFont = font();
        pathFont.setPixelSize(13);
        button->setFont(pathFont);
        button->setMaximumWidth(180);
        button->setToolTip(tip(label));
        connect(button, &Button::clicked, this, [this, index] { emit ancestorActivated(index); });
        ancestors_->addWidget(button);
        auto* separator = fileTool(this, isRightToLeft() ? "chevron-left" : "chevron-right", {});
        detail::setAccess(*separator, detail::Access::Hidden);
        separator->setFixedSize(14, 14);
        separator->setEnabled(false);
        ancestors_->addWidget(separator);
        ++index;
    }
}

void TabPath::setThread(const QString& id, const QString& title, bool archived) {
    finishRename(false);
    id_ = id;
    title_ = title;
    step_->setText(literal(title));
    step_->setAccessibleName(title);
    step_->setToolTip(tip(id.isEmpty() ? title : tr("%1\nDouble-click or press F2 to rename").arg(title)));
    actions_->setVisible(!id.isEmpty());
    archive_->setVisible(!id.isEmpty());
    const auto actionName = archived ? tr("Restore thread") : tr("Archive thread");
    archive_->setAccessibleName(actionName);
    archive_->setToolTip(tip(actionName));
    archived_->setVisible(archived);
    threadMenu_->clear();
    if (id.isEmpty()) return;
    const auto add = [this, id](const QString& action, const QString& label) {
        threadMenu_->addItem(label, [this, id, action] { emit actionRequested(id, action); });
    };
    threadMenu_->addItem(tr("Rename"), [this] { beginRename(); });
    add(QStringLiteral("new"), tr("New thread"));
    add(QStringLiteral("fork"), tr("Fork to new thread"));
    add(QStringLiteral("copy"), tr("Copy thread ID"));
    threadMenu_->addSeparatorLine();
    if (archived) {
        add(QStringLiteral("restore"), tr("Restore thread"));
        add(QStringLiteral("delete"), tr("Delete thread…"));
    } else add(QStringLiteral("archive"), tr("Archive"));
}

void TabPath::setConflictCount(int count) {
    conflicts_->setText(count > 0 ? tr("Conflicts (%1)").arg(count) : tr("Finish merge"));
    conflicts_->setVisible(count >= 0);
}

void TabPath::beginRename() {
    if (id_.isEmpty() || !rename_->isHidden()) return;
    rename_->setText(title_);
    step_->hide();
    rename_->show();
    rename_->setFocus();
    rename_->selectAll();
}

void TabPath::finishRename(bool accept) {
    if (rename_->isHidden()) return;
    const auto name = rename_->text().trimmed();
    const bool focused = rename_->hasFocus();
    rename_->hide();
    step_->show();
    if (focused) step_->setFocus();
    if (accept && !name.isEmpty() && name != title_) emit renameRequested(id_, name);
}

bool TabPath::eventFilter(QObject* watched, QEvent* event) {
    if (watched == step_ && (event->type() == QEvent::MouseButtonDblClick ||
        (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_F2))) {
        beginRename();
        return true;
    }
    if (watched == rename_ && event->type() == QEvent::KeyPress &&
        static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        finishRename(false);
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

class PaneManager::Pane final : public ResizablePanel {
public:
    Pane(const QString& name, QWidget* parent)
        : ResizablePanel(parent), id(name), tabs(new DocumentTabStrip(this)), stack(new QStackedWidget(this)) {
        setMinimumSize(120, 90);
        auto* column = new QVBoxLayout(this);
        column->setContentsMargins(1, 1, 1, 1);
        column->setSpacing(0);
        column->addWidget(tabs);
        column->addWidget(stack, 1);
        setFocusProxy(tabs);
    }

    void setFramed(bool value) {
        framed = value;
        tabs->setProperty("shadcnFlushBar", !framed);
        const int inset = framed ? 1 : 0;
        layout()->setContentsMargins(inset, inset, inset, inset);
        update();
    }
    void paintEvent(QPaintEvent*) override {
        if (!framed) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(colour(*this, Role::Card));
        p.setPen(colour(*this, Role::Border));
        const auto r = detail::ringTheme(*this).radius();
        p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), r, r);
    }
    bool framed = true;
    QString id;
    DocumentTabStrip* tabs;
    QStackedWidget* stack;
    // Keyed by id so reordering tabs does not require removing any pages.
    QHash<QString, QPointer<QWidget>> pages;
};

PaneManager::PaneManager(QWidget* parent)
    : QWidget(parent), layout_(new QVBoxLayout(this)), indicator_(new DropIndicator(this)) {
    layout_->setContentsMargins(0, 0, 0, 0);
    setAccessibleName(tr("Document panes"));
    setAcceptDrops(true);
    auto* pane = createPane();
    layout_->addWidget(pane);
    active_ = pane->id;
    setFocusProxy(pane);
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* next) {
        if (!next || transferring_ || !isAncestorOf(next)) return;
        for (auto* candidate : std::as_const(panes_)) {
            if (candidate == next || candidate->isAncestorOf(next)) {
                setActivePane(candidate->id);
                break;
            }
        }
    });
    const auto shortcut = [this](const QKeySequence& keys, const auto& activate) {
        auto* command = new QShortcut(keys, this);
        command->setContext(Qt::WidgetWithChildrenShortcut);
        connect(command, &QShortcut::activated, this, activate);
    };
    shortcut(QKeySequence::Close, [this] {
        if (auto* tabs = strip(active_)) tabs->requestClose(currentId());
    });
    const auto cycle = [this](int delta) {
        auto* tabs = strip(active_);
        if (!tabs || tabs->count() < 2) return;
        const int index = (tabs->tabBar().currentIndex() + tabs->count() + delta) % tabs->count();
        tabs->setCurrentId(tabs->tabIds().at(index));
    };
    shortcut(QKeySequence(Qt::CTRL | Qt::Key_Tab), [cycle] { cycle(1); });
    shortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab), [cycle] { cycle(-1); });
}

PaneManager::~PaneManager() {
    // QWidget destroys children after the manager's member data is gone.
    disconnect(qApp, nullptr, this, nullptr);
    for (auto* pane : std::as_const(panes_)) {
        for (const auto& widget : std::as_const(pane->pages)) {
            if (widget) disconnect(widget, &QObject::destroyed, this, nullptr);
        }
    }
}

PaneManager::Pane* PaneManager::createPane() {
    const auto id = QStringLiteral("pane-%1").arg(++serial_);
    auto* pane = new Pane(id, this);
    pane->setFramed(paneFramesVisible_);
    panes_.append(pane);
    pane->setAccessibleName(tr("Pane %1").arg(serial_));
    auto* tabs = pane->tabs;
    tabs->newTabMenu().setSplitEnabled(true);
    connect(tabs, &DocumentTabStrip::currentChanged, this, [this, pane](const QString& current) {
        if (auto* widget = pane->pages.value(current).data()) pane->stack->setCurrentWidget(widget);
        if (!transferring_ && active_ == pane->id) syncCurrent();
    });
    connect(tabs, &DocumentTabStrip::tabCloseRequested, this, &PaneManager::tabCloseRequested);
    connect(tabs, &DocumentTabStrip::transferRequested, this, [this, pane](const QString& tabId) {
        if (panes_.size() < 2) return;
        const auto next = (panes_.indexOf(pane) + 1) % panes_.size();
        moveTab(tabId, panes_.at(next)->id);
    });
    connect(&tabs->newTabMenu(), &NewTabMenu::actionRequested, this, [this, id](const QString& action) {
        setActivePane(id);
        emit newTabRequested(id, action);
    });
    connect(&tabs->newTabMenu(), &NewTabMenu::splitRequested, this, [this, id](Qt::Edge edge) {
        const auto added = splitPane(id, edge);
        if (!added.isEmpty()) emit newTabRequested(added, QStringLiteral("new"));
    });
    connect(tabs, &DocumentTabStrip::populateTabMenu, this, [this, id, tabs](const QString& tabId, QMenu* menu) {
        if (tabs->count() > 1) {
            edgeMenu(*menu, tr("Move tab to split"), [this, id, tabId](Qt::Edge edge) {
                (void)splitTab(tabId, id, edge);
            });
        }
        if (panes_.size() > 1) {
            auto* move = menu->addMenu(tr("Move tab to pane"));
            for (auto* other : std::as_const(panes_)) {
                if (other->id == id) continue;
                auto label = other->accessibleName();
                const auto title = other->tabs->tab(other->tabs->currentId()).title;
                if (!title.isEmpty()) label += QStringLiteral(" — ") + title;
                move->addAction(literal(label), this, [this, tabId, dest = other->id] { moveTab(tabId, dest); });
            }
            menu->addAction(tr("Merge pane"), this, [this, id] { closePane(id); });
        }
    });
    return pane;
}

PaneManager::Pane* PaneManager::findPane(const QString& id) const {
    for (auto* pane : panes_) if (pane->id == id) return pane;
    return nullptr;
}

QStringList PaneManager::paneIds() const {
    QStringList ids;
    for (const auto* pane : panes_) ids.append(pane->id);
    return ids;
}

QString PaneManager::paneOf(const QString& tabId) const {
    for (const auto* pane : panes_) if (pane->pages.contains(tabId)) return pane->id;
    return {};
}

QString PaneManager::currentId() const {
    auto* tabs = strip(active_);
    return tabs ? tabs->currentId() : QString{};
}

QWidget* PaneManager::page(const QString& tabId) const {
    for (const auto* pane : panes_) {
        if (auto* widget = pane->pages.value(tabId).data()) return widget;
    }
    return nullptr;
}

DocumentTabStrip* PaneManager::strip(const QString& paneId) const {
    const auto* pane = findPane(paneId);
    return pane ? pane->tabs : nullptr;
}

void PaneManager::syncCurrent() {
    const auto id = currentId();
    if (id == current_) return;
    current_ = id;
    emit currentChanged(id);
}

void PaneManager::setActivePane(const QString& paneId) {
    auto* pane = findPane(paneId);
    if (!pane) return;
    if (active_ != paneId) {
        active_ = paneId;
        setFocusProxy(pane);
        emit activePaneChanged(paneId);
    }
    syncCurrent();
}

void PaneManager::setCurrentId(const QString& tabId) {
    const auto id = paneOf(tabId);
    if (auto* tabs = strip(id)) {
        tabs->setCurrentId(tabId);
        setActivePane(id);
    }
}

bool PaneManager::addTab(const DocumentTab& item, QWidget* widget, const QString& paneId) {
    auto* pane = findPane(paneId.isEmpty() ? active_ : paneId);
    if (!pane || !widget || widget == this || widget->isAncestorOf(this) || item.id.isEmpty() ||
        !paneOf(item.id).isEmpty()) return false;
    for (const auto* other : std::as_const(panes_)) {
        if (other->stack->indexOf(widget) >= 0 || widget == other || widget->isAncestorOf(other->stack)) return false;
    }
    pane->pages.insert(item.id, widget);
    pane->stack->addWidget(widget);
    connect(widget, &QObject::destroyed, this, [this, id = item.id] {
        // The host may also destroy a page. A taken/replaced page no longer
        // owns this id, even if the host reuses the key before deleteLater.
        auto* owner = findPane(paneOf(id));
        if (!owner || !owner->pages.value(id).isNull()) return;
        owner->pages.remove(id);
        owner->tabs->removeTab(id);
        if (owner->pages.isEmpty()) removePane(owner);
    });
    pane->tabs->addTab(item);
    setActivePane(pane->id);
    return true;
}

QWidget* PaneManager::takeTab(const QString& tabId) {
    auto* pane = findPane(paneOf(tabId));
    if (!pane) return nullptr;
    auto* widget = pane->pages.take(tabId).data();
    if (!widget) return nullptr;
    {
        QScopedValueRollback guard(transferring_, true);
        disconnect(widget, &QObject::destroyed, this, nullptr);
        pane->tabs->removeTab(tabId);
        pane->stack->removeWidget(widget);
        widget->hide();
        widget->setParent(nullptr);
    }
    if (pane->pages.isEmpty()) removePane(pane);
    syncCurrent();
    return widget;
}

bool PaneManager::closeTab(const QString& tabId) {
    auto* widget = takeTab(tabId);
    if (!widget) return false;
    widget->deleteLater();
    return true;
}

void PaneManager::setPaneFramesVisible(bool visible) {
    if (paneFramesVisible_ == visible) return;
    paneFramesVisible_ = visible;
    for (auto* pane : std::as_const(panes_)) pane->setFramed(visible);
    updatePanes();
}

void PaneManager::setStackBelow(int width, int minimumColumnWidth) {
    // A top-level manager must be able to shrink through the breakpoint
    // before the current pair of column minima can be released.
    layout_->setSizeConstraint(width > 0 ? QLayout::SetNoConstraint : QLayout::SetDefaultConstraint);
    minimumColumnWidth_ = std::max(120, minimumColumnWidth);
    stackBelow_ = width > 0 ? std::max(width, 2 * minimumColumnWidth_ + 8) : 0;
    updatePanes();
}

void PaneManager::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updatePanes();
}

void PaneManager::updatePanes() {
    for (auto* pane : std::as_const(panes_)) pane->tabs->setTransferVisible(panes_.size() > 1);
    if (transferring_ || !layout_->count()) return;
    const auto configure = [this](auto&& visit, QWidget* widget) -> void {
        auto* group = dynamic_cast<PaneSplit*>(widget);
        if (!group) return;
        group->configure(paneFramesVisible_, stackBelow_, minimumColumnWidth_);
        for (int i = 0; i < group->count(); ++i) visit(visit, group->widget(i));
    };
    auto* root = layout_->itemAt(0)->widget();
    if (root && root->minimumWidth() > 120) root->setMinimumWidth(120);
    configure(configure, root);
}

QString PaneManager::splitPane(const QString& paneId, Qt::Edge edge) {
    auto* pane = findPane(paneId);
    if (!pane) return {};
    const bool horizontal = edge == Qt::LeftEdge || edge == Qt::RightEdge;
    if (!horizontal && edge != Qt::TopEdge && edge != Qt::BottomEdge) return {};
    const bool before = edge == Qt::LeftEdge || edge == Qt::TopEdge;
    auto* added = createPane();
    const auto id = added->id;
    {
        QScopedValueRollback guard(transferring_, true);
        auto* group = new PaneSplit(horizontal ? Qt::Horizontal : Qt::Vertical, this);
        // QSplitter mirrors horizontal groups in RTL; edge names are physical.
        const bool first = before != (horizontal && group->isRightToLeft());
        panes_.move(panes_.size() - 1, panes_.indexOf(pane) + (first ? 0 : 1));
        if (auto* outer = qobject_cast<ResizablePanelGroup*>(pane->parentWidget())) {
            outer->replaceWidget(outer->indexOf(pane), group);
        } else {
            delete layout_->replaceWidget(pane, group);
        }
        group->addPanel(first ? *added : *pane);
        group->addPanel(first ? *pane : *added);
        group->show();
        pane->show();
        added->show();
        group->setPanelSizes({1000, 1000});
    }
    updatePanes();
    setActivePane(id);
    emit paneAdded(id);
    return id;
}

void PaneManager::removePane(Pane* pane) {
    if (!pane->pages.isEmpty() || panes_.size() < 2) return;
    auto* group = qobject_cast<ResizablePanelGroup*>(pane->parentWidget());
    if (!group) return;
    const auto id = pane->id;
    const auto pos = panes_.indexOf(pane);
    {
        QScopedValueRollback guard(transferring_, true);
        panes_.removeAt(pos);
        // Promote the surviving subtree into the vacated splitter slot. Its
        // descendants and all of their splitter sizes stay intact.
        auto* sibling = group->widget(group->indexOf(pane) == 0 ? 1 : 0);
        sibling->setParent(this);
        if (auto* outer = qobject_cast<ResizablePanelGroup*>(group->parentWidget())) {
            outer->replaceWidget(outer->indexOf(group), sibling);
            group->setParent(this);
        } else {
            delete layout_->replaceWidget(group, sibling);
        }
        group->hide();
        group->deleteLater();
        sibling->show();
    }
    if (active_ == id) setActivePane(panes_.at(pos > 0 ? pos - 1 : 0)->id);
    updatePanes();
    emit paneClosed(id);
}

bool PaneManager::closePane(const QString& paneId) {
    auto* pane = findPane(paneId);
    if (!pane || panes_.size() == 1) return false;
    const auto pos = panes_.indexOf(pane);
    const auto dest = panes_.at(pos > 0 ? pos - 1 : 1)->id;
    const auto keep = currentId();
    const auto ids = pane->tabs->tabIds();
    if (ids.isEmpty()) removePane(pane);
    for (const auto& tabId : ids) moveTab(tabId, dest);
    if (!keep.isEmpty()) setCurrentId(keep);
    return true;
}

bool PaneManager::moveTab(const QString& tabId, const QString& paneId, int index) {
    auto* from = findPane(paneOf(tabId));
    auto* to = findPane(paneId);
    if (!from || !to || index < -1 || index > to->tabs->count()) return false;
    if (from == to) {
        return from->tabs->moveTab(tabId, index < 0 ? from->tabs->count() - 1 : index);
    }
    const auto oldId = from->id;
    const auto item = from->tabs->tab(tabId);
    auto* widget = from->pages.value(tabId).data();
    if (!widget) return false;
    const QPointer<QWidget> focused = widget->focusWidget();
    {
        QScopedValueRollback guard(transferring_, true);
        from->pages.remove(tabId);
        from->tabs->removeTab(tabId);
        from->stack->removeWidget(widget);
        to->pages.insert(tabId, widget);
        to->stack->addWidget(widget);
        to->tabs->addTab(item);
        if (index >= 0) to->tabs->moveTab(tabId, index);
    }
    setActivePane(to->id);
    if (from->pages.isEmpty()) removePane(from);
    if (focused && focused->isVisible()) focused->setFocus();
    emit tabMoved(tabId, oldId, paneId);
    return true;
}

QString PaneManager::splitTab(const QString& tabId, const QString& paneId, Qt::Edge edge) {
    const auto source = paneOf(tabId);
    if (source.isEmpty() || (source == paneId && strip(source)->count() <= 1)) return {};
    const auto dest = splitPane(paneId, edge);
    if (dest.isEmpty() || !moveTab(tabId, dest)) return {};
    return dest;
}

// A WKWebView or another embedded native window owns its drag events. During
// docking only, keep a transparent input window above the stack. Its geometry
// matches the manager so the regular drop path and indicator work unchanged.
class DockSurface final : public QWidget {
public:
    explicit DockSurface(PaneManager* owner)
        : QWidget(owner, Qt::Tool | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint |
                         Qt::WindowDoesNotAcceptFocus), manager(owner) {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAcceptDrops(true);
        setGeometry(QRect(owner->mapToGlobal(QPoint()), owner->size()));
    }
    std::function<void(QDropEvent*, bool)> route;
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(0, 0, 0, 1));
    }
    void dragEnterEvent(QDragEnterEvent* e) override { acceptMove(e); }
    void dragMoveEvent(QDragMoveEvent* e) override { route(e, false); }
    void dropEvent(QDropEvent* e) override { route(e, true); }
    void dragLeaveEvent(QDragLeaveEvent*) override { if (manager) clear(); }
public:
    std::function<void()> clear;
private:
    QPointer<PaneManager> manager;
};

void PaneManager::execDockDrag(QDrag* drag, DockHandler open) {
    if (!drag || dragSource_) return;
    QPointer<PaneManager> self(this);
    dragSource_ = drag->source();
    openDragged_ = std::move(open);
    bool cover = bool(openDragged_);
    for (auto* child : findChildren<QWidget*>())
        if (child->isVisible() && child->testAttribute(Qt::WA_NativeWindow)) { cover = true; break; }
    QPointer<DockSurface> surface;
    if (cover) {
        surface = new DockSurface(this);
        surface->route = [this](QDropEvent* e, bool drop) { handleDrag(e, drop); };
        surface->clear = [this]{ indicator_->hide(); };
        indicator_->setParent(surface);
        surface->show();
        surface->raise();
    }
    drag->exec(Qt::MoveAction);
    if (!self) return;
    indicator_->hide();
    if (surface) {
        indicator_->setParent(this);
        surface->hide();
        surface->deleteLater();
    }
    dragSource_.clear();
    openDragged_ = {};
}

void PaneManager::dragEnterEvent(QDragEnterEvent* event) {
    const auto* source = qobject_cast<DocumentTabStrip*>(event->source());
    if (source && managerOf(source) == this && event->mimeData()->hasFormat(tabMime)) acceptMove(event);
    else event->ignore();
}

void PaneManager::handleDrag(QDropEvent* event, bool drop) {
    event->ignore();
    indicator_->hide();
    const auto tabId = draggedTab(event);
    const auto source = paneOf(tabId);
    const bool external = openDragged_ && dragSource_ && event->source() == dragSource_;
    if (!external && (source.isEmpty() || strip(source) != event->source())) return;
    if (routeDock(tabId, event->position().toPoint(), drop, external)) acceptMove(event);
}

bool PaneManager::dockTabAt(const QString& tabId, const QPoint& point) {
    return !paneOf(tabId).isEmpty() && routeDock(tabId, point, true, false);
}

bool PaneManager::routeDock(const QString& tabId, const QPoint& point, bool drop, bool external) {
    const auto source = external ? QString{} : paneOf(tabId);
    for (auto* pane : std::as_const(panes_)) {
        auto* tabs = pane->tabs;
        if (tabs->isVisible() && tabs->rect().contains(tabs->mapFrom(this, point))) {
            if (drop) {
                if (external) openDragged_(pane->id, {});
                else {
                    auto& bar = tabs->tabBar();
                    return moveTab(tabId, pane->id, bar.tabAt(bar.mapFrom(this, point)));
                }
            }
            return true;
        }
        auto* body = pane->stack;
        const QRect area(body->mapTo(this, QPoint()), body->size());
        if (!area.contains(point)) continue;
        const double x = double(point.x() - area.left()) / area.width();
        const double y = double(point.y() - area.top()) / area.height();
        const auto distance = std::min({x, 1 - x, y, 1 - y});
        const bool split = distance < 0.25;
        if (source == pane->id && (!split || pane->tabs->count() < 2)) return false;
        const auto edge = distance == x ? Qt::LeftEdge : distance == y ? Qt::TopEdge :
                          distance == 1 - x ? Qt::RightEdge : Qt::BottomEdge;
        if (drop) {
            if (external) {
                openDragged_(pane->id, split ? Qt::Edges(edge) : Qt::Edges{});
                return true;
            }
            const bool moved = split ? !splitTab(tabId, pane->id, edge).isEmpty() : moveTab(tabId, pane->id);
            return moved;
        }
        QRect zone = area;
        if (split) {
            switch (edge) {
            case Qt::LeftEdge: zone.setRight(area.center().x()); break;
            case Qt::RightEdge: zone.setLeft(area.center().x()); break;
            case Qt::TopEdge: zone.setBottom(area.center().y()); break;
            case Qt::BottomEdge: zone.setTop(area.center().y()); break;
            }
        }
        indicator_->setGeometry(zone);
        indicator_->raise();
        indicator_->show();
        return true;
    }
    return false;
}

void PaneManager::dragMoveEvent(QDragMoveEvent* event) { handleDrag(event, false); }
void PaneManager::dragLeaveEvent(QDragLeaveEvent*) { indicator_->hide(); }
void PaneManager::dropEvent(QDropEvent* event) { handleDrag(event, true); }

namespace {

QString decodedAddress(const QString& text) {
    static const QRegularExpression malformed(QStringLiteral("%(?![a-fA-F0-9]{2})"));
    if (text.contains(malformed)) return text;
    const auto bytes = QByteArray::fromPercentEncoding(text.toUtf8());
    return bytes.isValidUtf8() ? QString::fromUtf8(bytes) : text;
}

} // namespace

FileThemeIcon::FileThemeIcon(QWidget* parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void FileThemeIcon::setFile(const QString& name, bool directory, bool expanded) {
    name_ = name;
    directory_ = directory;
    expanded_ = expanded;
    setAccessibleName(directory ? tr("Folder %1").arg(name) : tr("File %1").arg(name));
    update();
}

void FileThemeIcon::setExpanded(bool expanded) {
    expanded_ = expanded;
    update();
}

void FileThemeIcon::setIconTheme(const FileIconTheme& theme) {
    theme_ = theme;
    update();
}

void FileThemeIcon::setIconSize(int pixels) {
    pixels_ = std::max(1, pixels);
    updateGeometry();
    update();
}

QSize FileThemeIcon::sizeHint() const { return {pixels_, pixels_}; }

QIcon FileThemeIcon::iconFor(const QWidget& widget, const FileIconTheme& theme, const QString& name,
                             bool directory, bool expanded) {
    const auto base = name.section('/', -1).section('\\', -1).toLower();
    const auto resolve = [&base, directory](const QHash<QString, QIcon>& icons) {
        auto result = icons.value(base);
        if (!directory && result.isNull()) {
            const auto dot = base.lastIndexOf('.');
            if (dot > 0) result = icons.value('*' + base.mid(dot));
        }
        return result.isNull() ? icons.value(QStringLiteral("*")) : result;
    };
    QIcon result;
    if (directory && expanded) result = resolve(theme.expandedFolders);
    if (result.isNull()) result = resolve(directory ? theme.folders : theme.files);
    if (!result.isNull()) return result;
    if (directory) return werkIcon(expanded ? "folder-open" : "folder", colour(widget, Role::MutedForeground));
    // Match the web gallery's 75% accent / 25% foreground file tints.
    const bool image = base.endsWith(".png") || base.endsWith(".jpg") || base.endsWith(".jpeg");
    const bool code = base.endsWith(".cpp") || base.endsWith(".hpp");
    const bool text = base.endsWith(".txt");
    const QColor accent = image || text ? QColor(24, 151, 121) : code ? QColor(151, 112, 223) : QColor(54, 133, 237);
    const auto fg = colour(widget, Role::Foreground);
    const QColor ink((accent.red() * 3 + fg.red()) / 4, (accent.green() * 3 + fg.green()) / 4,
                     (accent.blue() * 3 + fg.blue()) / 4);
    return werkIcon(image ? "eye" : text ? "list-todo" : code ? "code" : "file", ink);
}

QIcon FileThemeIcon::icon() const { return iconFor(*this, theme_, name_, directory_, expanded_); }

void FileThemeIcon::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    icon().paint(&painter, QRect((width() - pixels_) / 2, (height() - pixels_) / 2, pixels_, pixels_),
                 Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
}

FileLink::FileLink(QWidget* parent) : Button({}, parent), menu_(new ContextMenu(this)) {
    setVariant(Variant::Link);
    setButtonSize(ButtonSize::Sm);
    setEnabled(false);
    menu_->attach(*this);
    connect(this, &Button::clicked, this, [this] { popupBelow(*this, *menu_); });
}

QString FileLink::stripLocation(const QString& path) {
    static const QRegularExpression location(QStringLiteral(R"((?::\d+){1,2}$|#L\d+(?:-L?\d+)?$)"));
    return path.trimmed().remove(location);
}

void FileLink::setPath(const QString& path, bool directory, const QString& label) {
    path_ = stripLocation(path);
    const auto text = label.isEmpty() ? path.trimmed() : label;
    setText(literal(text));
    setAccessibleName(text);
    setToolTip(tip(path_));
    clearMenu(*menu_);
    setEnabled(!path_.isEmpty());
    if (path_.isEmpty()) return;
    menu_->addLabel(literal(path_));
    menu_->addItem(directory ? tr("Show in files") : tr("Open in tab"), [this] { emit openRequested(path_); });
    const auto add = [this](const QString& action, const QString& title) {
        menu_->addItem(title, [this, action] { emit actionRequested(action, path_); });
    };
    if (!directory) {
        edgeMenu(*menu_, tr("Open in split"), [this](Qt::Edge edge) { emit splitRequested(path_, edge); });
        add(QStringLiteral("browser"), tr("Open in browser"));
    }
    add(QStringLiteral("reveal"), tr("Show in folder"));
    add(QStringLiteral("default"), tr("Open in default app"));
    menu_->addSeparatorLine();
    add(QStringLiteral("copy"), tr("Copy path"));
}

LinkMenu::LinkMenu(QWidget* parent) : ContextMenu(parent) { setAccessibleName(tr("Link actions")); }

void LinkMenu::setHref(const QString& href) {
    clearMenu(*this);
    href_ = href.trimmed();
    copy_.clear();
    if (href_.isEmpty() || href_.startsWith('#')) return;
    copy_ = href_;
    bool email = false;
    if (href_.startsWith(QStringLiteral("mailto:"), Qt::CaseInsensitive)) {
        const auto address = href_.mid(7).section('?', 0, 0);
        if (!address.isEmpty()) {
            copy_ = decodedAddress(address);
            email = true;
        }
    }
    addLabel(literal(copy_));
    const QUrl url(href_, QUrl::StrictMode);
    if (url.isValid() && !url.host().isEmpty() && (url.scheme() == QStringLiteral("https") ||
                                                   url.scheme() == QStringLiteral("http"))) {
        addItem(tr("Open in browser"), [this] { emit openRequested(href_); });
        edgeMenu(*this, tr("Open in split"), [this](Qt::Edge edge) { emit splitRequested(href_, edge); });
        addItem(tr("Open in default browser"), [this] { emit externalOpenRequested(href_); });
        addSeparatorLine();
    } else {
        static const QRegularExpression thread(QStringLiteral("^(?:werk|loop)://thread/(.+)$"));
        const auto match = thread.match(href_);
        if (match.hasMatch()) {
            const auto id = decodedAddress(match.captured(1));
            addItem(tr("Open thread"), [this, id] { emit threadRequested(id); });
            addSeparatorLine();
        }
    }
    addItem(email ? tr("Copy email address") : tr("Copy link"), [this] { emit copyRequested(copy_); });
}

bool LinkMenu::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::ContextMenu && isEmpty()) return false;
    return ContextMenu::eventFilter(watched, event);
}

ImageMenu::ImageMenu(QWidget* parent) : ContextMenu(parent) {
    setAccessibleName(tr("Image actions"));
    const auto label = [](const QString& text, QKeySequence::StandardKey key) {
        return text + '\t' + QKeySequence(key).toString(QKeySequence::NativeText);
    };
    addItem(label(tr("Copy image"), QKeySequence::Copy), [this] { requestCopy(); });
    addItem(label(tr("Save image as…"), QKeySequence::Save), [this] { requestSave(); });
    setImage({}, {});
}

void ImageMenu::setImage(const QString& name, const QImage& image) {
    name_ = name;
    image_ = image;
    for (auto* action : actions()) action->setEnabled(!image.isNull());
}

void ImageMenu::requestCopy() {
    if (!image_.isNull()) emit copyRequested(image_);
}

void ImageMenu::requestSave() {
    if (!image_.isNull()) emit saveRequested(name_, image_);
}

bool ImageMenu::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::KeyPress && !image_.isNull()) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->matches(QKeySequence::Copy)) {
            requestCopy();
            return true;
        }
        if (key->matches(QKeySequence::Save)) {
            requestSave();
            return true;
        }
    }
    return ContextMenu::eventFilter(watched, event);
}

ImageViewer::ImageViewer(QWidget* parent)
    : QWidget(parent), view_(new QGraphicsView(this)), menu_(new ImageMenu(this)),
      caption_(plainLabel(this)), fit_(smallButton(this, tr("Fit"))) {
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    auto* header = new FileBar(this);
    column->addWidget(header);
    column->addWidget(view_, 1);
    detail::setAccess(*view_, detail::Access::Group);
    view_->setBackgroundBrush(colour(*this, Role::Muted));
    view_->setScene(new QGraphicsScene(view_));
    view_->setFrameShape(QFrame::NoFrame);
    view_->setDragMode(QGraphicsView::ScrollHandDrag);
    view_->setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    view_->setResizeAnchor(QGraphicsView::AnchorViewCenter);
    view_->setRenderHint(QPainter::SmoothPixmapTransform);
    view_->setAccessibleDescription(tr("Drag to pan. Use + and − to zoom, 0 to fit or 1 for actual size."));
    view_->setFocusPolicy(Qt::StrongFocus);
    view_->viewport()->installEventFilter(this);
    view_->installEventFilter(this);
    menu_->attach(*view_->viewport());
    new detail::FocusRing(*view_);
    setFocusProxy(view_);
    auto* tools = new QHBoxLayout(header);
    tools->setContentsMargins(11, 5, 6, 6);
    tools->setSpacing(4);
    auto* glyph = new FileThemeIcon(header);
    glyph->setIconSize(14);
    glyph->setFile(QStringLiteral("image.png"));
    tools->addWidget(glyph);
    tools->addSpacing(3);
    caption_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto captionFont = font();
    captionFont.setPixelSize(12);
    captionFont.setWeight(QFont::DemiBold);
    caption_->setFont(captionFont);
    tools->addWidget(caption_, 1);
    auto* out = fileTool(header, "minus", tr("Zoom out"));
    auto* in = fileTool(header, "plus", tr("Zoom in"));
    auto* more = fileTool(header, "ellipsis", tr("Image menu"));
    fit_->setButtonSize(ButtonSize::Xs);
    fit_->setVariant(Variant::Outline);
    fit_->setFixedWidth(49);
    tools->addWidget(out);
    tools->addWidget(fit_);
    tools->addWidget(in);
    tools->addWidget(more);
    auto* first = menu_->actions().first();
    auto* fit = new QAction(tr("Fit to pane"), menu_);
    auto* actual = new QAction(tr("Actual size"), menu_);
    menu_->insertAction(first, fit);
    menu_->insertAction(first, actual);
    connect(fit, &QAction::triggered, this, &ImageViewer::fitToView);
    connect(actual, &QAction::triggered, this, [this] { setZoom(1); });
    connect(more, &Button::clicked, this, [this, more] { popupBelow(*more, *menu_); });
    connect(in, &Button::clicked, this, [this] { setZoom(zoom_ * 1.25); });
    connect(out, &Button::clicked, this, [this] { setZoom(zoom_ / 1.25); });
    connect(fit_, &Button::clicked, this, [this] {
        if (fitting_) setZoom(1);
        else fitToView();
    });
    connect(menu_, &ImageMenu::copyRequested, this, &ImageViewer::copyRequested);
    connect(menu_, &ImageMenu::saveRequested, this, &ImageViewer::saveRequested);
    setImage({}, {});
}

void ImageViewer::setImage(const QString& name, const QImage& image) {
    menu_->setImage(name, image);
    view_->scene()->clear();
    if (!image.isNull()) {
        auto pixmap = QPixmap::fromImage(image);
        pixmap.setDevicePixelRatio(1.0);
        auto* item = view_->scene()->addPixmap(pixmap);
        item->setTransformationMode(Qt::SmoothTransformation);
    }
    view_->setSceneRect(QRectF(QPointF(), image.size()));
    view_->setAccessibleName(name.isEmpty() ? tr("Image") : name);
    caption_->setText(image.isNull() ? tr("No image") : name);
    caption_->setToolTip(tip(tr("%1\n%2 × %3").arg(name).arg(image.width()).arg(image.height())));
    fitToView();
}

void ImageViewer::applyZoom(double scale) {
    fit_->setText(fitting_ ? tr("Fit") : tr("%1%").arg(qRound(scale * 100)));
    if (qFuzzyCompare(scale, zoom_)) return;
    zoom_ = scale;
    view_->setTransform(QTransform::fromScale(scale, scale));
    fit_->setToolTip(tr("Fit to view (%1%)").arg(qRound(scale * 100)));
    emit zoomChanged(scale);
}

void ImageViewer::setZoom(double scale) {
    if (image().isNull() || !std::isfinite(scale) || scale <= 0) return;
    fitting_ = false;
    view_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    view_->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    applyZoom(std::clamp(scale, 0.001, 32.0));
}

void ImageViewer::fitToView() {
    fitting_ = true;
    // Fractional scaling can round a fitted edge just beyond the viewport.
    // Keep both axes stable while fitting; manual zoom restores scrolling.
    view_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    const auto source = image().size();
    const auto available = view_->maximumViewportSize();
    if (source.isEmpty() || available.isEmpty()) {
        applyZoom(1);
        return;
    }
    applyZoom(std::min({1.0, double(available.width()) / source.width(),
                       double(available.height()) / source.height()}));
    view_->centerOn(view_->sceneRect().center());
}

bool ImageViewer::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::Resize && watched == view_->viewport() && fitting_) fitToView();
    if (watched == view_ && event->type() == QEvent::PaletteChange)
        view_->setBackgroundBrush(colour(*this, Role::Muted));
    if (event->type() == QEvent::MouseButtonDblClick && watched == view_->viewport() &&
        static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
        if (fitting_) setZoom(1); else fitToView();
        return true;
    }
    if (event->type() == QEvent::Wheel) {
        auto* wheel = static_cast<QWheelEvent*>(event);
        if (wheel->modifiers().testFlag(Qt::ControlModifier) && wheel->angleDelta().y()) {
            setZoom(zoom_ * std::pow(1.25, wheel->angleDelta().y() / 120.0));
            return true;
        }
    }
    if (event->type() == QEvent::KeyPress && watched == view_) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->matches(QKeySequence::Copy)) menu_->requestCopy();
        else if (key->matches(QKeySequence::Save)) menu_->requestSave();
        else if (key->key() == Qt::Key_Plus || key->key() == Qt::Key_Equal) setZoom(zoom_ * 1.25);
        else if (key->key() == Qt::Key_Minus) setZoom(zoom_ / 1.25);
        else if (key->key() == Qt::Key_0) fitToView();
        else if (key->key() == Qt::Key_1) setZoom(1);
        else if (key->key() == Qt::Key_Menu || (key->key() == Qt::Key_F10 && key->modifiers() == Qt::ShiftModifier))
            menu_->popup(view_->mapToGlobal(view_->rect().center()));
        else return false;
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

// Both rails share the viewport's vertical origin. Use the actual block boxes
// for painting and hit testing, including after a font change or a scroll.
class FileEditor::Gutter final : public QWidget {
public:
    explicit Gutter(FileEditor& editor) : QWidget(&editor), editor_(editor) {
        setObjectName("fileGutter");
        setAccessibleName(tr("Line numbers"));
        setToolTip(tr("Click a line number to add a comment"));
        setCursor(Qt::PointingHandCursor);
        setMouseTracking(true);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setFont(editor_.font());
        const auto muted = colour(*this, Role::MutedForeground);
        const auto active = colour(*this, Role::Foreground);
        const auto primary = colour(*this, Role::Primary);
        const int current = editor_.textCursor().blockNumber();
        auto block = editor_.firstVisibleBlock();
        auto top = editor_.blockBoundingGeometry(block).translated(editor_.contentOffset()).top();
        for (; block.isValid() && top < height(); block = block.next()) {
            if (!block.isVisible()) continue;
            const auto bottom = top + editor_.blockBoundingRect(block).height();
            const QRect row(0, qRound(top), width() - 1, qRound(bottom) - qRound(top));
            const bool hover = row.contains(pointer_);
            if (hover) {
                p.fillRect(row, detail::ringAlpha(primary, .08));
                const QPoint center(10, row.center().y());
                p.setPen(primary);
                p.drawLine(center - QPoint(4, 0), center + QPoint(4, 0));
                p.drawLine(center - QPoint(0, 4), center + QPoint(0, 4));
            }
            p.setPen(hover || block.blockNumber() == current ? active : muted);
            p.drawText(row.adjusted(0, 0, -9, 0), Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(block.blockNumber() + 1));
            top = bottom;
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        pointer_ = event->position().toPoint();
        update();
    }
    void leaveEvent(QEvent*) override {
        pointer_ = {-1, -1};
        update();
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        const int y = event->position().toPoint().y();
        const auto block = editor_.cursorForPosition({0, y}).block();
        const auto box = editor_.blockBoundingGeometry(block).translated(editor_.contentOffset());
        // cursorForPosition clamps clicks in the space below EOF to the last line.
        if (y < box.top() || y >= box.bottom()) return;
        editor_.setFocus(Qt::MouseFocusReason);
        emit editor_.lineCommentRequested(block.blockNumber() + 1, block.text());
    }
private:
    FileEditor& editor_;
    QPoint pointer_{-1, -1};
};

class FileEditor::Minimap final : public QWidget {
public:
    explicit Minimap(FileEditor& editor) : QWidget(&editor), editor_(editor) {
        setObjectName("fileMinimap");
        setAccessibleName(tr("File minimap"));
        setToolTip(tr("Click to jump to a line"));
        setCursor(Qt::PointingHandCursor);
    }
    void invalidate() {
        preview_ = {};
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        if (preview_.size() != size()) renderPreview();
        QPainter p(this);
        p.fillRect(rect(), detail::ringAlpha(colour(*this, Role::Muted), .45));
        p.setOpacity(.75);
        p.drawImage(0, 0, preview_);
        p.setOpacity(1);
        const int first = editor_.firstVisibleBlock().blockNumber();
        const int last = editor_.cursorForPosition({0, height() - 1}).blockNumber();
        const int span = std::clamp(qCeil((last - first + 1) * pitch()), 5, std::max(5, height()));
        const int top = std::min(qFloor(first * pitch()), height() - span);
        const auto ink = colour(*this, Role::Primary);
        p.fillRect(0, top, width(), span, detail::ringAlpha(ink, .12));
        p.fillRect(0, top, 2, span, detail::ringAlpha(ink, .55));
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        const int index = std::clamp(qFloor(event->position().y() / pitch()), 0, editor_.blockCount() - 1);
        editor_.setFocus(Qt::MouseFocusReason);
        if (editor_.textCursor().hasSelection()) {
            auto* bar = editor_.verticalScrollBar();
            bar->setValue(index - bar->pageStep() / 2);
        } else {
            editor_.goToLine(index + 1);
        }
    }
private:
    double pitch() const { return std::min(3.0, double(height()) / editor_.blockCount()); }

    // Sample at most one block per pixel row. Scrolling only moves the overlay;
    // the miniature reuses the document's syntax colours without re-lexing.
    void renderPreview() {
        preview_ = QImage(size(), QImage::Format_ARGB32);
        preview_.fill(Qt::transparent);
        const auto plain = colour(*this, Role::MutedForeground);
        const double step = pitch();
        const int rows = std::min(height(), editor_.blockCount());
        for (int row = 0; row < rows; ++row) {
            const int index = step < 1 ? qFloor((row + .5) / step) : row;
            const auto block = editor_.document()->findBlockByNumber(index);
            const int y = step < 1 ? row : qFloor(row * step);
            const auto text = block.text();
            const auto formats = block.layout()->formats();
            int range = 0;
            for (int i = 0, x = 5; i < text.size() && x < width() - 4; ++i, ++x) {
                if (text.at(i) == u'\t') x += 3;
                if (text.at(i).isSpace()) continue;
                while (range < formats.size() && formats[range].start + formats[range].length <= i) ++range;
                const bool styled = range < formats.size() && formats[range].start <= i;
                preview_.setPixelColor(x, y, styled ? formats[range].format.foreground().color() : plain);
            }
        }
    }
    FileEditor& editor_;
    QImage preview_;
};

FileEditor::FileEditor(QWidget* parent)
    : Textarea(parent), gutter_(new Gutter(*this)), minimap_(new Minimap(*this)) {
    auto* doc = new QTextDocument(this);
    doc->setDocumentLayout(new detail::EditorLayout(doc));
    setDocument(doc);
    highlighter_ = new detail::SourceHighlighter(*this, [this] { return detail::sourceLanguage(path_); });
    setAccessibleName(tr("File editor"));
    setLineWrapMode(QPlainTextEdit::NoWrap);
    document()->setDocumentMargin(0);
    refreshCodeFont();
    connect(this, &QPlainTextEdit::blockCountChanged, this, &FileEditor::updateGutter);
    connect(this, &QPlainTextEdit::updateRequest, this, [this] {
        gutter_->update();
        minimap_->update();
    });
    connect(this, &QPlainTextEdit::textChanged, minimap_, &Minimap::invalidate);
    updateGutter();
    setAcceptDrops(false); // Never let a dragged URL become an edit.
    connect(this, &QPlainTextEdit::textChanged, this, &FileEditor::updateDirty);
}

void FileEditor::refreshCodeFont() {
    auto code = font();
    code.setFamily(detail::inlineCodeFontFamily());
    code.setStyleHint(QFont::Monospace);
    const int pixels = qApp->property("werkCodePixels").toInt();
    code.setPixelSize(pixels > 0 ? pixels : 12);
    setFont(code);
}

void FileEditor::updateGutter() {
    const int numbers = 30 + fontMetrics().horizontalAdvance(QString::number(blockCount()));
    const int map = width() >= 500 ? std::clamp(width() / 10, 54, 88) : 0;
    const QMargins margins(numbers + 10, 12, map + 10, 12);
    if (viewportMargins() != margins) setViewportMargins(margins);
    const auto box = viewport()->geometry();
    gutter_->setGeometry(box.left() - numbers - 10, box.top(), numbers, box.height());
    minimap_->setGeometry(box.right() + 9, box.top(), map, box.height());
    minimap_->setVisible(map > 0);
    update();
}

void FileEditor::resizeEvent(QResizeEvent* event) {
    Textarea::resizeEvent(event);
    updateGutter();
}

void FileEditor::changeEvent(QEvent* event) {
    Textarea::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        setTabStopDistance(QFontMetricsF(font()).horizontalAdvance(' ') * 4);
        updateGutter();
    }
    if (highlighter_ && (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)) {
        const QSignalBlocker block(this); // Recolouring is not a draft edit.
        highlighter_->rehighlight();
        minimap_->invalidate();
        gutter_->update();
    }
}

bool FileEditor::event(QEvent* event) {
    if (event->type() != QEvent::Paint) return Textarea::event(event);
    // Paint only the margins. The editor's viewport owns selection, cursor, and text.
    QPainter p(this);
    const int edge = gutter_->geometry().right();
    p.fillRect(edge, 0, 1, height(), colour(*this, Role::Border));
    if (hasFocus() && !detail::quietFocus()) {
        p.setPen(QPen(detail::ringAlpha(colour(*this, Role::Ring), .6), 2));
        p.drawRect(rect().adjusted(edge + 2, 1, -1, -1));
    }
    return true;
}

void FileEditor::setFile(const QString& path, const QString& text) {
    path_ = path;
    setAccessibleName(path.isEmpty() ? tr("File editor") : tr("File editor: %1").arg(path));
    {
        const QSignalBlocker block(this);
        setPlainText(text);
        saved_ = toPlainText();
    }
    updateGutter();
    updateDirty();
    emit textChanged();
}

void FileEditor::updateDirty() {
    const bool changed = toPlainText() != saved_;
    if (!changed) document()->setModified(false);
    if (changed == dirty_) return;
    dirty_ = changed;
    emit dirtyChanged(dirty_);
}

void FileEditor::requestSave() {
    if (!isReadOnly()) emit saveRequested(path_, toPlainText());
}

void FileEditor::markSaved(const QString& savedText) {
    saved_ = savedText;
    updateDirty();
}

void FileEditor::revert() {
    if (!dirty_) return;
    auto cursor = textCursor();
    const int old = cursor.position();
    cursor.beginEditBlock();
    cursor.select(QTextCursor::Document);
    cursor.insertText(saved_);
    cursor.endEditBlock();
    cursor.setPosition(std::min(old, document()->characterCount() - 1));
    setTextCursor(cursor);
}

bool FileEditor::goToLine(int line, int column) {
    if (line < 1 || column < 1) return false;
    const auto block = document()->findBlockByNumber(line - 1);
    if (!block.isValid()) return false;
    auto cursor = textCursor();
    cursor.setPosition(block.position() + std::min(column - 1, block.length() - 1));
    setTextCursor(cursor);
    centerCursor();
    return true;
}

void FileEditor::keyPressEvent(QKeyEvent* event) {
    if (event->matches(QKeySequence::Save)) {
        if (!event->isAutoRepeat()) requestSave();
        event->accept();
        return;
    }
    Textarea::keyPressEvent(event);
}

FileViewer::FileViewer(QWidget* parent)
    : QWidget(parent), link_(new FileLink(this)), header_(new FileBar(this)), footer_(new FileFooter(this)),
      info_(plainLabel(footer_)), toggle_(smallButton(this, tr("Preview"))),
      save_(smallButton(this, tr("Save"))), revert_(smallButton(this, tr("Revert"))),
      stack_(new QStackedWidget(this)), editor_(new FileEditor(stack_)), image_(new ImageViewer(stack_)),
      notice_(plainLabel(stack_)) {
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    auto* header = new QHBoxLayout(header_);
    column->addWidget(header_);
    header->setContentsMargins(6, 5, 6, 6);
    header->setSpacing(4);
    link_->setVariant(Variant::Ghost);
    link_->setButtonSize(ButtonSize::Xs);
    link_->setIconSize({14, 14});
    link_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    link_->setMinimumWidth(0);
    header->addWidget(link_);
    header->addStretch();
    header->addWidget(toggle_);
    auto* reload = fileTool(header_, "retry", tr("Reload file"));
    header->addWidget(reload);
    column->addWidget(stack_, 1);
    column->addWidget(footer_);
    auto* footer = new QHBoxLayout(footer_);
    footer->setContentsMargins(12, 7, 9, 6);
    footer->setSpacing(4);
    footer->addWidget(info_, 1);
    info_->setForegroundRole(QPalette::PlaceholderText);
    save_->setVariant(Variant::Default);
    for (auto* button : {revert_, save_}) {
        auto footerFont = button->font();
        footerFont.setPixelSize(13);
        button->setFont(footerFont);
        button->setMinimumWidth(button == save_ ? 44 : 53);
        button->setButtonSize(ButtonSize::Xs);
        footer->addWidget(button);
    }
    connect(editor_, &FileEditor::textChanged, this, &FileViewer::updateActions);
    stack_->addWidget(editor_);
    stack_->addWidget(image_);
    stack_->addWidget(notice_);
    notice_->setAlignment(Qt::AlignCenter);
    notice_->setWordWrap(true);
    notice_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    connect(reload, &Button::clicked, this, [this] { emit reloadRequested(path_); });
    connect(toggle_, &Button::clicked, this, [this] { setSourceVisible(stack_->currentWidget() != editor_); });
    connect(save_, &Button::clicked, editor_, &FileEditor::requestSave);
    connect(revert_, &Button::clicked, editor_, &FileEditor::revert);
    connect(editor_, &FileEditor::saveRequested, this, &FileViewer::saveRequested);
    connect(editor_, &FileEditor::dirtyChanged, this, [this](bool dirty) {
        updateActions();
        emit dirtyChanged(dirty);
    });
    setNotice({}, tr("Select a file"));
}

void FileViewer::setHeaderVisible(bool visible) { header_->setVisible(visible); }

void FileViewer::reset(const QString& path) {
    if (preview_) {
        stack_->removeWidget(preview_);
        preview_->deleteLater();
        preview_.clear();
    }
    path_ = path;
    setAccessibleName(path.isEmpty() ? tr("File viewer") : path);
    link_->setPath(path);
    link_->setIcon(FileThemeIcon::iconFor(*this, {}, path, false));
    editor_->setReadOnly(true);
    if (!editor_->path().isEmpty() || !editor_->document()->isEmpty()) editor_->setFile({}, {});
    if (!image_->image().isNull()) image_->setImage({}, {});
}

void FileViewer::setText(const QString& path, const QString& text, bool editable) {
    reset(path);
    editor_->setFile(path, text);
    editor_->setReadOnly(!editable);
    stack_->setCurrentWidget(editor_);
    updateActions();
}

void FileViewer::setImage(const QString& path, const QImage& image) {
    reset(path);
    image_->setImage(path.section('/', -1), image);
    stack_->setCurrentWidget(image_);
    updateActions();
}

void FileViewer::setNotice(const QString& path, const QString& message) {
    reset(path);
    notice_->setText(message);
    stack_->setCurrentWidget(notice_);
    updateActions();
}

void FileViewer::setPreview(QWidget* preview) {
    if (!preview || preview == this || preview->isAncestorOf(this) || isAncestorOf(preview)) return;
    if (preview_) {
        stack_->removeWidget(preview_);
        preview_->deleteLater();
    }
    preview_ = preview;
    stack_->addWidget(preview);
    setSourceVisible(false);
}

void FileViewer::setSourceVisible(bool visible) {
    if (!preview_) return;
    stack_->setCurrentWidget(visible ? static_cast<QWidget*>(editor_) : preview_.data());
    updateActions();
}

void FileViewer::updateActions() {
    const bool source = stack_->currentWidget() == editor_;
    const bool writable = !editor_->isReadOnly() && (source || preview_);
    toggle_->setVisible(preview_);
    toggle_->setText(source ? tr("Preview") : tr("Source"));
    footer_->setVisible(writable);
    const int count = editor_->blockCount();
    info_->setText(editor_->isDirty() ? tr("Unsaved") : count == 1 ? tr("1 line") : tr("%1 lines").arg(count));
    save_->setEnabled(writable && editor_->isDirty());
    revert_->setEnabled(writable && editor_->isDirty());
    setFocusProxy(stack_->currentWidget());
}

namespace {

bool projectPath(const QString& path) {
    if (path.isEmpty() || path.contains('\\') || path.contains(QChar::Null) ||
        (path.size() >= 2 && path[1] == ':')) return false;
    const auto parts = path.split('/');
    return std::none_of(parts.cbegin(), parts.cend(), [](const QString& part) {
        return part.isEmpty() || part == QStringLiteral(".") || part == QStringLiteral("..");
    });
}

QStringList localFiles(const QMimeData& mime) {
    QStringList paths;
    const auto urls = mime.urls();
    for (const auto& url : urls) {
        if (!url.isValid() || !url.isLocalFile() || !url.host().isEmpty()) return {};
        const auto path = url.toLocalFile();
        if (path.isEmpty() || path.contains(QChar::Null)) return {};
        if (!paths.contains(path)) paths.append(path);
    }
    return paths;
}

void acceptCopy(QDropEvent* event) {
    event->setDropAction(Qt::CopyAction);
    event->accept();
}

struct StatusMark {
    QString mark;
    QString name;
    Role colour;
};

StatusMark statusMark(ProjectTree::Status status) {
    using enum ProjectTree::Status;
    switch (status) {
    case Added: return {QStringLiteral("A"), ProjectTree::tr("Added"), Role::Chart2};
    case Modified: return {QStringLiteral("M"), ProjectTree::tr("Modified"), Role::Chart1};
    case Deleted: return {QStringLiteral("D"), ProjectTree::tr("Deleted"), Role::Destructive};
    case Untracked: return {QStringLiteral("?"), ProjectTree::tr("Untracked"), Role::Chart2};
    case Ignored: return {QStringLiteral("·"), ProjectTree::tr("Ignored"), Role::MutedForeground};
    case Conflict: return {QStringLiteral("!"), ProjectTree::tr("Conflict"), Role::Destructive};
    case Unchanged: break;
    }
    return {{}, {}, Role::Foreground};
}

} // namespace

ProjectTree::ProjectTree(QWidget* parent)
    : QTreeView(parent), entries_(new QStandardItemModel(this)), indicator_(new DropIndicator(viewport())) {
    setAccessibleName(tr("Project files"));
    entries_->setSortRole(StatusRole + 1);
    setModel(entries_);
    setHeaderHidden(true);
    setUniformRowHeights(true);
    setEditTriggers(NoEditTriggers);
    setSelectionMode(SingleSelection);
    setSelectionBehavior(SelectRows);
    setFrameShape(QFrame::NoFrame);
    setIndentation(14);
    setIconSize({14, 14});
    setExpandsOnDoubleClick(false);
    setDragDropMode(DragDrop);
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(false);
    setTextElideMode(Qt::ElideMiddle);
    new detail::FocusRing(*this);
    connect(this, &QTreeView::expanded, this, &ProjectTree::updateRow);
    connect(this, &QTreeView::collapsed, this, &ProjectTree::updateRow);
    connect(this, &QTreeView::clicked, this, [this](const QModelIndex& index) {
        activate(index.siblingAtColumn(0), QApplication::keyboardModifiers().testFlag(Qt::ControlModifier));
    });
    setEntries({});
}

void ProjectTree::setEntries(const QList<Entry>& entries) {
    const auto selected = selectedPath();
    QStringList expanded;
    for (auto it = byPath_.cbegin(); it != byPath_.cend(); ++it) {
        if (isExpanded(it.value())) expanded.append(it.key());
    }
    byPath_.clear();
    entries_->clear();
    entries_->setHorizontalHeaderLabels({tr("Name"), tr("Status")});
    header()->setStretchLastSection(false);
    header()->setSectionResizeMode(0, QHeaderView::Stretch);
    header()->setSectionResizeMode(1, QHeaderView::Fixed);
    setColumnWidth(1, 30);
    for (const auto& entry : entries) {
        if (!projectPath(entry.path)) continue;
        auto* parentItem = entries_->invisibleRootItem();
        QString path;
        const auto parts = entry.path.split('/');
        for (const auto& name : parts) {
            if (!path.isEmpty()) path += '/';
            path += name;
            const bool leaf = path == entry.path;
            auto* item = entries_->itemFromIndex(indexForPath(path));
            if (!item) {
                item = new QStandardItem(name);
                item->setSizeHint({0, 27});
                item->setData(path, PathRole);
                item->setData(QVariant::fromValue(Status::Unchanged), StatusRole);
                item->setToolTip(tip(path));
                parentItem->appendRow({item, new QStandardItem});
                byPath_.insert(path, item->index());
            }
            const bool folder = !leaf || entry.directory || item->data(DirectoryRole).toBool();
            item->setData(folder, DirectoryRole);
            item->setData((folder ? '0' : '1') + name.toCaseFolded(), entries_->sortRole());
            item->setDropEnabled(folder);
            if (leaf) item->setData(QVariant::fromValue(entry.status), StatusRole);
            parentItem = item;
        }
    }
    entries_->sort(0);
    refreshIcons();
    for (const auto& path : expanded) {
        const auto index = indexForPath(path);
        if (index.isValid()) expand(index);
    }
    if (!selected.isEmpty()) setCurrentIndex(indexForPath(selected));
}

void ProjectTree::setIconTheme(const FileIconTheme& theme) {
    theme_ = theme;
    refreshIcons();
}

void ProjectTree::refreshIcons() {
    for (const auto& index : std::as_const(byPath_)) updateRow(index);
}

void ProjectTree::updateRow(const QModelIndex& index) {
    if (!index.isValid()) return;
    auto* name = entries_->itemFromIndex(index);
    auto* badge = entries_->itemFromIndex(index.siblingAtColumn(1));
    const auto mark = statusMark(index.data(StatusRole).value<Status>());
    const bool folder = index.data(DirectoryRole).toBool();
    name->setIcon(FileThemeIcon::iconFor(*this, theme_, name->text(), folder, isExpanded(index)));
    name->setAccessibleText(mark.name.isEmpty() ? name->text() : tr("%1, %2").arg(name->text(), mark.name));
    name->setForeground(colour(*this, index.data(StatusRole).value<Status>() == Status::Ignored ?
                                     Role::MutedForeground : Role::Foreground));
    badge->setText(mark.mark);
    badge->setAccessibleText(mark.name);
    badge->setToolTip(mark.name);
    badge->setForeground(colour(*this, mark.colour));
    badge->setTextAlignment(Qt::AlignCenter);
}

void ProjectTree::changeEvent(QEvent* event) {
    QTreeView::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) refreshIcons();
}

QModelIndex ProjectTree::indexForPath(const QString& path) const { return byPath_.value(path); }

QString ProjectTree::selectedPath() const { return currentIndex().siblingAtColumn(0).data(PathRole).toString(); }

bool ProjectTree::reveal(const QString& path, bool expandFolder) {
    const auto index = indexForPath(path);
    if (!index.isValid()) return false;
    for (auto ancestor = index.parent(); ancestor.isValid(); ancestor = ancestor.parent()) expand(ancestor);
    if (expandFolder && index.data(DirectoryRole).toBool()) expand(index);
    setCurrentIndex(index);
    scrollTo(index);
    return true;
}

void ProjectTree::activate(const QModelIndex& index, bool newTab) {
    if (!index.isValid()) return;
    if (index.data(DirectoryRole).toBool()) setExpanded(index, !isExpanded(index));
    else emit fileActivated(index.data(PathRole).toString(), newTab);
}

void ProjectTree::keyPressEvent(QKeyEvent* event) {
    const auto index = currentIndex().siblingAtColumn(0);
    const auto path = selectedPath();
    if (event->key() == Qt::Key_F5) emit actionRequested(QStringLiteral("refresh"), {});
    else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space)
        activate(index, event->modifiers().testFlag(Qt::ControlModifier));
    else if (index.isValid() && event->key() == Qt::Key_F2) emit actionRequested(QStringLiteral("rename"), path);
    else if (index.isValid() && event->key() == Qt::Key_Delete) emit actionRequested(QStringLiteral("delete"), path);
    else if (index.isValid() && event->matches(QKeySequence::Copy)) emit actionRequested(QStringLiteral("copy"), path);
    else QTreeView::keyPressEvent(event);
}

void ProjectTree::contextMenuEvent(QContextMenuEvent* event) {
    const bool keyboard = event->reason() == QContextMenuEvent::Keyboard;
    const auto index = (keyboard ? currentIndex() : indexAt(event->pos())).siblingAtColumn(0);
    if (index.isValid()) setCurrentIndex(index);
    const auto path = index.data(PathRole).toString();
    const bool folder = index.data(DirectoryRole).toBool();
    auto* menu = new ContextMenu(this);
    connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
    const auto add = [this, menu](const QString& title, const QString& action, const QString& target) {
        menu->addItem(title, [this, action, target] { emit actionRequested(action, target); });
    };
    if (index.isValid() && !folder) {
        menu->addItem(tr("Open"), [this, path] { emit fileActivated(path, false); });
        menu->addItem(tr("Open in new tab"), [this, path] { emit fileActivated(path, true); });
        edgeMenu(*menu, tr("Open in split"), [this, path](Qt::Edge edge) { emit splitRequested(path, edge); });
        menu->addSeparatorLine();
    }
    const auto directory = folder ? path : index.parent().data(PathRole).toString();
    add(tr("New file…"), QStringLiteral("new-file"), directory);
    add(tr("New folder…"), QStringLiteral("new-folder"), directory);
    if (index.isValid()) {
        add(tr("Rename…"), QStringLiteral("rename"), path);
        add(tr("Copy path"), QStringLiteral("copy"), path);
        add(tr("Show in folder"), QStringLiteral("reveal"), path);
        add(tr("Delete…"), QStringLiteral("delete"), path);
    }
    menu->addSeparatorLine();
    add(tr("Refresh"), QStringLiteral("refresh"), {});
    menu->addItem(tr("Collapse all"), [this] { collapseAll(); });
    menu->popup(keyboard ? viewport()->mapToGlobal(visualRect(index).bottomLeft()) : event->globalPos());
    event->accept();
}

bool ProjectTree::canMove(const QString& source, const QString& directory) const {
    const auto index = indexForPath(source);
    if (!index.isValid() || source == directory || directory.startsWith(source + '/') ||
        index.parent().data(PathRole).toString() == directory) return false;
    if (!directory.isEmpty() && !indexForPath(directory).data(DirectoryRole).toBool()) return false;
    const auto prefix = directory.isEmpty() ? QString{} : directory + '/';
    return !byPath_.contains(prefix + source.section('/', -1));
}

void ProjectTree::startDrag(Qt::DropActions supported) {
    const auto index = currentIndex().siblingAtColumn(0);
    if (!index.isValid()) return;
    auto* drag = new QDrag(this);
    auto* mime = new QMimeData;
    mime->setData(treeMime, index.data(PathRole).toString().toUtf8());
    drag->setMimeData(mime);
    drag->setPixmap(viewport()->grab(visualRect(index)));
    drag->exec(supported | Qt::CopyAction | Qt::MoveAction, Qt::MoveAction);
}

void ProjectTree::dragEnterEvent(QDragEnterEvent* event) {
    if (event->source() == this && event->mimeData()->hasFormat(treeMime)) acceptMove(event);
    else if (event->possibleActions().testFlag(Qt::CopyAction) && !localFiles(*event->mimeData()).isEmpty()) acceptCopy(event);
    else event->ignore();
}

void ProjectTree::handleDrag(QDropEvent* event, bool drop) {
    event->ignore();
    indicator_->hide();
    const auto index = indexAt(event->position().toPoint()).siblingAtColumn(0);
    if (index.isValid() && !index.data(DirectoryRole).toBool()) return;
    const auto path = index.data(PathRole).toString();
    if (event->source() == this && event->mimeData()->hasFormat(treeMime)) {
        const auto source = QString::fromUtf8(event->mimeData()->data(treeMime));
        if (!canMove(source, path)) return;
        acceptMove(event);
        if (drop) emit moveRequested(source, path);
    } else {
        const auto files = localFiles(*event->mimeData());
        if (files.isEmpty() || !event->possibleActions().testFlag(Qt::CopyAction)) return;
        acceptCopy(event);
        if (drop) emit filesDropped(files, path);
    }
    if (!drop) {
        indicator_->setGeometry(index.isValid() ? visualRect(index) : viewport()->rect());
        indicator_->raise();
        indicator_->show();
    }
}

void ProjectTree::dragMoveEvent(QDragMoveEvent* event) { handleDrag(event, false); }
void ProjectTree::dragLeaveEvent(QDragLeaveEvent*) { indicator_->hide(); }
void ProjectTree::dropEvent(QDropEvent* event) { handleDrag(event, true); }

FileDropZone::FileDropZone(QWidget* parent) : QWidget(parent) {
    setAcceptDrops(true);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setCursor(Qt::PointingHandCursor);
    detail::setAccess(*this, detail::Access::Button);
    setPrompt(tr("Drop files or choose files…"));
    setAccessibleDescription(tr("Drop local files here or press Enter to choose files."));
    new detail::FocusRing(*this);
}

void FileDropZone::setPrompt(const QString& text) {
    prompt_ = text;
    setAccessibleName(text);
    updateGeometry();
    update();
}

void FileDropZone::setAllowedSuffixes(const QStringList& suffixes) {
    suffixes_.clear();
    for (auto suffix : suffixes) {
        suffix = suffix.trimmed();
        if (suffix.startsWith('*')) suffix.remove(0, 1);
        if (suffix.startsWith('.')) suffix.remove(0, 1);
        if (!suffix.isEmpty()) suffixes_.append('.' + suffix);
    }
    setActive(false);
}

void FileDropZone::setMultiple(bool multiple) {
    multiple_ = multiple;
    setActive(false);
}

QStringList FileDropZone::acceptedPaths(const QMimeData& mime) const {
    QStringList files;
    if (mime.hasFormat(treeMime)) {
        const auto file = QString::fromUtf8(mime.data(treeMime));
        if (projectPath(file)) files.append(file);
    } else files = localFiles(mime);
    if (!multiple_ && files.size() > 1) return {};
    if (!suffixes_.isEmpty()) {
        for (const auto& path : std::as_const(files)) {
            if (std::none_of(suffixes_.cbegin(), suffixes_.cend(), [&path](const QString& suffix) {
                return path.endsWith(suffix, Qt::CaseInsensitive);
            })) return {};
        }
    }
    return files;
}

QSize FileDropZone::sizeHint() const {
    return {fontMetrics().horizontalAdvance(prompt_) + 36, std::max(54, fontMetrics().height() + 20)};
}

void FileDropZone::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled()) p.setOpacity(0.5);
    p.setBrush(active_ ? colour(*this, Role::Accent) : QColor(Qt::transparent));
    p.setPen(QPen(colour(*this, active_ ? Role::Primary : Role::Border), 1,
                  active_ ? Qt::SolidLine : Qt::DashLine));
    const auto radius = detail::ringTheme(*this).radius();
    p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), radius, radius);
    p.setPen(colour(*this, active_ ? Role::AccentForeground : Role::MutedForeground));
    if (!prompt_.isEmpty())
        p.drawText(rect().adjusted(8, 3, -8, -3), Qt::AlignCenter | Qt::TextWordWrap,
                   active_ ? tr("Release to drop") : prompt_);
}

void FileDropZone::mousePressEvent(QMouseEvent* event) {
    pressed_ = event->button() == Qt::LeftButton;
    if (!pressed_) QWidget::mousePressEvent(event);
}

void FileDropZone::mouseReleaseEvent(QMouseEvent* event) {
    if (std::exchange(pressed_, false) && event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
        emit browseRequested();
    else QWidget::mouseReleaseEvent(event);
}

void FileDropZone::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space) {
        if (!event->isAutoRepeat()) emit browseRequested();
    } else QWidget::keyPressEvent(event);
}

void FileDropZone::setActive(bool active) {
    if (active_ == active) return;
    active_ = active;
    update();
    emit dragActiveChanged(active);
}

void FileDropZone::handleDrag(QDropEvent* event, bool drop) {
    const auto paths = acceptedPaths(*event->mimeData());
    const bool project = event->mimeData()->hasFormat(treeMime);
    const auto* tree = qobject_cast<ProjectTree*>(event->source());
    const bool valid = !paths.isEmpty() && event->possibleActions().testFlag(Qt::CopyAction) &&
        (!project || (tree && tree->indexForPath(paths.first()).isValid() &&
                      !tree->indexForPath(paths.first()).data(ProjectTree::DirectoryRole).toBool()));
    setActive(valid && !drop);
    if (!valid) {
        event->ignore();
        return;
    }
    acceptCopy(event);
    if (drop) {
        if (project) emit projectFileDropped(paths.first());
        else emit filesDropped(paths);
    }
}

void FileDropZone::dragEnterEvent(QDragEnterEvent* event) { handleDrag(event, false); }
void FileDropZone::dragMoveEvent(QDragMoveEvent* event) { handleDrag(event, false); }
void FileDropZone::dragLeaveEvent(QDragLeaveEvent*) { setActive(false); }
void FileDropZone::dropEvent(QDropEvent* event) { handleDrag(event, true); }

} // namespace shadcn
