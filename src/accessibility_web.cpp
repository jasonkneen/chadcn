// SPDX-License-Identifier: MIT
#include "accessibility_web.hpp"
#include "accessibility.hpp"

#include <shadcn/overlays.hpp>

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAction>
#include <QActionGroup>
#include <QCoreApplication>
#include <QAccessibleWidget>
#include <QCalendarWidget>
#include <QComboBox>
#include <QCompleter>
#include <QDialog>
#include <QEvent>
#include <QGraphicsProxyWidget>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QTableView>
#include <QTextEdit>
#include <QTimer>
#include <QTreeView>
#include <emscripten/emscripten.h>

// The browser side. C++ decides what an element says; this only puts it there. Qt sets a property
// with the address of its interface on each element, which is how the two find each other.
EM_JS(void, shadcn_access_start, (), {
  if (Module['shadcnAccess']) return;
  const key = 'data-qta11yinterface';
  const interfaceOf = element => element[key];
  const access = Module['shadcnAccess'] = { elements: new Map(), views: new Map() };
  const put = (element, name, value) => {
    if (value === null) { if (element.hasAttribute(name)) element.removeAttribute(name); }
    else if (element.getAttribute(name) !== value) element.setAttribute(name, value);
  };
  const describe = (element, root, text) => {
    const id = 'dbid_0x' + interfaceOf(element).toString(16);
    let words = root.getElementById(id);
    if (!text) { if (words) words.remove(); put(element, 'aria-describedby', null); return; }
    if (!words) {
      const box = element.closest('.qt-window-a11y-elements-container')?.nextElementSibling;
      if (!box) return;
      words = document.createElement('p');
      words.id = id;
      words.inert = true;
      box.appendChild(words);
    }
    if (words.textContent !== text) words.textContent = text;
    put(element, 'aria-describedby', id);
  };
  const valueOf = Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value');

  const apply = element => {
    const address = interfaceOf(element);
    if (address === undefined || !element.isConnected) return;
    const input = element.tagName === 'INPUT';
    const json = Module['_shadcn_access_describe'](address, input);
    const told = json ? JSON.parse(UTF8ToString(json)) : undefined;
    // The parts of a button are not read on their own. Its description has what they say. A menu is
    // in the button that opens it too, and that is read. Nothing is told of what is gone, such as a
    // tab that was closed, of which Qt keeps the element.
    const holder = element.parentNode;
    const inButton = holder.tagName === 'BUTTON' && !holder.shadcnParts && told?.attributes.role !== 'menu';
    put(element, 'hidden', !told || told.header || inButton ? "" : null);
    if (!told) return;
    const root = element.getRootNode();
    access.elements.set(address, element);
    // Qt has no element for a window, so what it is goes on the one that holds everything in it.
    if (holder.classList.contains('qt-window-a11y-elements-container')) {
      const window = JSON.parse(UTF8ToString(Module['_shadcn_access_window'](address)));
      for (const name in window.attributes) put(holder, name, window.attributes[name]);
      if (window.view) { // a list that is a window of its own, with no other element to be in
        access.elements.set(window.view, holder);
        Module['_shadcn_access_view'](window.view);
      }
    }
    for (const name in told.attributes) put(element, name, told.attributes[name]);
    if (element.tagName === 'DIALOG') put(element, 'open', "");
    if ('description' in told) describe(element, root, told.description);
    if ('checked' in told && element.checked !== told.checked) element.checked = told.checked;
    if ('group' in told && element.name !== told.group) element.name = told.group;
    element.shadcnScaled = Boolean(told.size);
    if (told.size) { element.style.width = told.size[0] + 'px'; element.style.height = told.size[1] + 'px'; }
    if (told.value !== undefined && element.value !== told.value) element.value = told.value;
    if (told.lines && !Object.hasOwn(element, 'value')) {
      // An input drops line breaks, and then every position after one is wrong.
      Object.defineProperty(element, 'value', { configurable: true,
        get() { return valueOf.get.call(this); },
        set(text) { valueOf.set.call(this, String(text).replaceAll('\n', ' ')); } });
      element.value = told.text;
    }
    if (told.selection && root.activeElement === element
        && (element.selectionStart !== told.selection[0] || element.selectionEnd !== told.selection[1]))
      element.setSelectionRange(told.selection[0], told.selection[1]);
    if (told.content !== undefined) {
      let words = element.querySelector(':scope > .shadcn-value');
      if (!words) {
        words = document.createElement('span');
        words.className = 'shadcn-value';
        element.prepend(words);
      }
      if (words.textContent !== told.content) words.textContent = told.content;
    }
    // The words of a group are its name, and would be read a second time as its first line.
    const first = element.firstElementChild;
    if (first && first.tagName === 'SPAN' && element.getAttribute('aria-labelledby') === first.id) put(first, 'hidden', "");
    if (element.tagName === 'BUTTON' && element.shadcnParts !== told.parts) {
      element.shadcnParts = told.parts;
      for (const part of element.querySelectorAll('*')) apply(part);
    }
    // An input has no content, so the button inside a field comes after it instead.
    if (input) for (const part of [...element.children]) {
      part.style.marginLeft = element.style.left;
      part.style.marginTop = element.style.top;
      element.after(part);
    }
    const target = told.part ? access.elements.get(told.part) : element;
    if (told.focused && target && root.activeElement && root.activeElement !== target && !told.view) target.focus();
    if (told.view) Module['_shadcn_access_view'](address);
  };
  access.update = address => { const element = access.elements.get(address); if (element) apply(element); };
  access.updateAll = () => {
    for (const [address, element] of access.elements)
      if (element.isConnected) apply(element); else { access.elements.delete(address); access.views.delete(address); }
  };
  let waiting = 0;
  const soon = () => { if (!waiting) waiting = setTimeout(() => { waiting = 0; access.updateAll(); }, 60); };

  // A list, table or tree: one element with everything in it, which keeps the focus.
  access.show = (address, json) => {
    const element = access.elements.get(address);
    if (!element || !element.isConnected || access.views.get(address)?.json === json) return;
    const told = JSON.parse(json);
    let view = access.views.get(address);
    if (!view || !view.box.isConnected) {
      const box = document.createElement('div');
      box.id = 'view' + address.toString(16);
      box.tabIndex = -1;
      box.style.cssText = 'position:absolute;inset:0;z-index:-1';
      box.addEventListener('click', event => {
        event.stopPropagation();
        const item = event.target.closest('[data-item]');
        if (item) Module['_shadcn_access_click'](address, Number(item.dataset.item));
      });
      element.prepend(box);
      element.focus = () => box.focus();
      access.views.set(address, view = { box });
    }
    const { box } = view;
    view.json = json;
    for (const name in told.attributes) put(box, name, told.attributes[name]);
    const prefix = 'item' + address.toString(16) + '_';
    const make = ([id, attributes, words, place, parts]) => {
      const item = document.createElement('div');
      if (id >= 0) { item.id = prefix + id; item.dataset.item = id; }
      for (const name in attributes) item.setAttribute(name, attributes[name]);
      if (place) {
        item.style.cssText = 'position:absolute;overflow:hidden';
        ['left', 'top', 'width', 'height'].forEach((side, at) => item.style[side] = place[at] + 'px');
      }
      if (words) item.textContent = words;
      for (const part of parts || []) item.appendChild(make(part));
      return item;
    };
    box.replaceChildren(...told.items.map(make));
    put(box, 'aria-activedescendant', told.current < 0 ? null : prefix + told.current);
    if (told.focused && box.getRootNode().activeElement && box.getRootNode().activeElement !== box) box.focus();
  };

  const watch = root => {
    const tidy = () => {
      for (const field of root.querySelectorAll('.qt-window-input-element')) if (field.tabIndex !== -1) field.tabIndex = -1;
      // The pictures in the title bar that Qt draws
      for (const picture of root.querySelectorAll('img:not([alt])')) picture.alt = "";
    };
    // Qt can make a second element for the same thing, and forgets the first. Only the last it put
    // in is right. The box and the mark of a checkbox are two that belong together.
    const latest = new Map();
    const only = element => {
      const same = element.tagName + interfaceOf(element);
      const before = latest.get(same);
      if (before && before !== element) before.remove();
      latest.set(same, element);
    };
    const observer = new MutationObserver(records => {
      const changed = new Set();
      const add = node => {
        if (node.nodeType !== 1 || !node.isConnected) return;
        for (const part of [node, ...node.querySelectorAll('*')])
          if (interfaceOf(part) !== undefined) { only(part); changed.add(part); }
      };
      for (const record of records) {
        if (record.attributeName === 'style' && !record.target.shadcnScaled) continue;
        for (const node of record.addedNodes) add(node);
        let element = record.target;
        while (element && element !== root && interfaceOf(element) === undefined) element = element.parentNode;
        for (; element && element !== root; element = element.parentNode)
          if (interfaceOf(element) !== undefined && (element === record.target || element.tagName === 'BUTTON' || !changed.size))
            changed.add(element);
      }
      tidy();
      for (const element of changed) apply(element);
      observer.takeRecords();
    });
    observer.observe(root, { subtree: true, childList: true, attributes: true,
      attributeFilter: ['aria-label', 'aria-describedby', 'aria-disabled', 'aria-owns', 'title', 'checked', 'inert', 'style'] });
    tidy();
    for (const element of root.querySelectorAll('*'))
      if (interfaceOf(element) !== undefined) { only(element); apply(element); }
    observer.takeRecords();

    // Qt moves the focus on Tab and steps a number itself, and lets the browser do it once more.
    root.addEventListener('keydown', event => {
      const number = event.target.type === 'number' || event.target.type === 'range';
      if (event.key === 'Tab' || (number && event.key.startsWith('Arrow'))) event.preventDefault();
    }, true);
    // The same with what is typed: Qt has put it into the element already. It lets only the events
    // through that it had dealt with before, so take those back.
    let typed;
    root.addEventListener('beforeinput', event => { typed = { field: event.target, value: event.target.value }; }, true);
    root.addEventListener('input', event => {
      if (typed && typed.field === event.target) event.target.value = typed.value;
      typed = undefined;
    });
    // Qt listens to what is a button for it, and not to a combo box or a link.
    root.addEventListener('click', event => {
      if (interfaceOf(event.target) !== undefined) Module['_shadcn_access_press'](interfaceOf(event.target));
    });
    root.addEventListener('change', event => {
      const field = event.target;
      if ((field.type === 'range' || field.type === 'number') && interfaceOf(field) !== undefined)
        Module['_shadcn_access_value'](interfaceOf(field), Number(field.value));
    }, true);
    for (const type of ['keyup', 'pointerup', 'focusin', 'change']) root.addEventListener(type, soon, true); // Qt stops them
  };
  const found = new Set();
  const look = () => {
    for (const host of document.querySelectorAll('#qt-shadow-container'))
      if (host.shadowRoot && !found.has(host)) { found.add(host); watch(host.shadowRoot); }
    if (!found.size) setTimeout(look, 50);
  };
  look();
})
EM_JS(void, shadcn_access_update, (size_t address), { Module['shadcnAccess']?.update(address); })
EM_JS(void, shadcn_access_show, (size_t address, const char* json), { Module['shadcnAccess']?.show(address, UTF8ToString(json)); })
EM_JS(void, shadcn_access_say, (const char* text, int urgent), {
  if ('ariaNotify' in Element.prototype) return;
  const access = Module['shadcnAccess'];
  if (!access) return;
  const regions = access.regions = access.regions || [false, true].map(now => {
    const region = document.createElement('div');
    region.setAttribute('aria-live', now ? 'assertive' : 'polite');
    region.style.cssText = 'position:absolute;width:1px;height:1px;overflow:hidden;clip-path:inset(50%)';
    document.body.appendChild(region);
    return region;
  });
  const line = document.createElement('p');
  line.textContent = UTF8ToString(text);
  regions[urgent].appendChild(line);
  setTimeout(() => line.remove(), 5000);
})

namespace shadcn::detail {
namespace {

QAccessibleInterface* interfaceAt(size_t address) {
    auto* found = reinterpret_cast<QAccessibleInterface*>(address);
    return found && found->isValid() ? found : nullptr;
}

QJsonValue spoken(bool value) { return value ? QStringLiteral("true") : QStringLiteral("false"); }
QJsonValue orNothing(const QString& text) { return text.isEmpty() ? QJsonValue() : QJsonValue(text); }

/// Qt calls a combo box what is chosen in it, and leaves the name to a label. A menu is called what
/// opens it.
QString nameOf(const QAccessibleInterface& node) {
    const auto* combo = qobject_cast<QComboBox*>(node.object());
    if (combo && !combo->accessibleName().isEmpty()) return combo->accessibleName();
    if (combo)
        for (const auto& [label, relation] : node.relations(QAccessible::Label))
            if (const auto text = label->text(QAccessible::Name); !text.isEmpty()) return text;
    const auto name = node.text(QAccessible::Name);
    const auto* menu = name.isEmpty() ? qobject_cast<QMenu*>(node.object()) : nullptr;
    if (!menu) return name;
    if (!menu->title().isEmpty()) return menu->title().remove(u'&');
    for (auto* opener : menu->menuAction()->associatedObjects())
        if (auto* button = QAccessible::queryAccessibleInterface(opener); button && qobject_cast<QAbstractButton*>(opener))
            return button->text(QAccessible::Name);
    return {};
}
/// The list that a combo box opens, which ViewWatcher::show gives this id.
QString popupOf(const QComboBox& combo) {
    const auto* view = combo.view();
    if (const auto* suggestions = combo.completer(); suggestions && suggestions->popup()->isVisible()) view = suggestions->popup();
    return QStringLiteral("view") + QString::number(reinterpret_cast<size_t>(QAccessible::queryAccessibleInterface(const_cast<QAbstractItemView*>(view))), 16);
}
bool isOpen(const QComboBox& combo) {
    return combo.view()->isVisible() || (combo.completer() && combo.completer()->popup()->isVisible());
}

class ViewInterface final : public QAccessibleWidget {
public:
    explicit ViewInterface(QAbstractItemView& view) : QAccessibleWidget(&view, QAccessible::Tree) {}
    /// The view tells of the item that has the focus by its number.
    QAccessibleInterface* child(int index) const override {
        return index < childCount() ? QAccessibleWidget::child(index) : const_cast<ViewInterface*>(this);
    }
};

/// Everything in a list, a table or a tree.
class ViewWatcher final : public QObject {
public:
    ViewWatcher(QAbstractItemView* view, size_t address) : QObject(view), address_(address), view_(view) {
        setObjectName(QStringLiteral("shadcnAccessView"));
        timer_.setSingleShot(true);
        timer_.setInterval(40);
        connect(&timer_, &QTimer::timeout, this, &ViewWatcher::show);
        for (auto* bar : {view->verticalScrollBar(), view->horizontalScrollBar()})
            connect(bar, &QScrollBar::valueChanged, this, &ViewWatcher::later);
        if (auto* tree = qobject_cast<QTreeView*>(view)) {
            connect(tree, &QTreeView::expanded, this, &ViewWatcher::later);
            connect(tree, &QTreeView::collapsed, this, &ViewWatcher::later);
        }
        view->installEventFilter(this);
        timer_.start();
    }
    void later() { if (!timer_.isActive()) timer_.start(); }
    void setAddress(size_t address) { address_ = address; later(); }
    /// What a click with the mouse does, which is all that a list knows how to answer.
    void click(int id) {
        if (id < 0 || id >= shown_.size() || !shown_.at(id).isValid()) return;
        const QModelIndex index = shown_.at(id);
        view_->scrollTo(index);
        const QPointF at = view_->visualRect(index).center();
        auto* port = view_->viewport();
        const QPointer<QWidget> alive = port;
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, at, port->mapToGlobal(at), Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            if (alive) QCoreApplication::sendEvent(port, &event);
        }
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        switch (event->type()) {
        case QEvent::FocusIn:
        case QEvent::Show:
        case QEvent::Resize:
        case QEvent::EnabledChange: later(); break;
        default: break;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    void follow() {
        auto* model = view_->model();
        if (model != model_) {
            if (model_) disconnect(model_, nullptr, this, nullptr);
            model_ = model;
            if (model) {
                connect(model, &QAbstractItemModel::dataChanged, this, &ViewWatcher::later);
                connect(model, &QAbstractItemModel::headerDataChanged, this, &ViewWatcher::later);
                connect(model, &QAbstractItemModel::layoutChanged, this, &ViewWatcher::later);
                connect(model, &QAbstractItemModel::modelReset, this, &ViewWatcher::later);
                connect(model, &QAbstractItemModel::rowsInserted, this, &ViewWatcher::later);
                connect(model, &QAbstractItemModel::rowsRemoved, this, &ViewWatcher::later);
            }
        }
        auto* selection = view_->selectionModel();
        if (selection == selection_) return;
        if (selection_) disconnect(selection_, nullptr, this, nullptr);
        selection_ = selection;
        if (!selection) return;
        connect(selection, &QItemSelectionModel::currentChanged, this, &ViewWatcher::later);
        connect(selection, &QItemSelectionModel::selectionChanged, this, &ViewWatcher::later);
    }

    static QString words(const QModelIndex& index) {
        auto text = index.data(Qt::AccessibleTextRole).toString();
        if (text.isEmpty()) text = index.data(Qt::DisplayRole).toString();
        const auto more = index.data(Qt::AccessibleDescriptionRole).toString();
        return more.isEmpty() ? text : text + QStringLiteral(", ") + more;
    }
    QJsonArray place(const QRect& box, const QPoint& origin) const {
        const auto at = box.topLeft() + view_->viewport()->pos() - origin;
        return {at.x(), at.y(), box.width(), box.height()};
    }
    QJsonObject states(const QModelIndex& index, const QString& role, bool selectable) const {
        QJsonObject said{{QStringLiteral("role"), role}};
        const auto flags = index.flags();
        if (!(flags & Qt::ItemIsEnabled)) said[QStringLiteral("aria-disabled")] = QStringLiteral("true");
        if (selectable && flags & Qt::ItemIsSelectable)
            said[QStringLiteral("aria-selected")] = spoken(view_->selectionModel() && view_->selectionModel()->isSelected(index));
        if (const auto check = index.data(Qt::CheckStateRole); check.isValid() && role != QLatin1String("listitem")) {
            const auto now = static_cast<Qt::CheckState>(check.toInt());
            said[QStringLiteral("aria-checked")] = now == Qt::PartiallyChecked ? QJsonValue(QStringLiteral("mixed")) : spoken(now == Qt::Checked);
        }
        return said;
    }
    int number(const QModelIndex& index) {
        shown_.append(index);
        return static_cast<int>(shown_.size()) - 1;
    }

    void addRow(QJsonArray& items, const QTreeView& tree, const QModelIndex& index, int level, bool selectable) {
        const auto parent = index.parent();
        auto said = states(index, QStringLiteral("treeitem"), selectable);
        said[QStringLiteral("aria-level")] = QString::number(level);
        said[QStringLiteral("aria-posinset")] = QString::number(index.row() + 1);
        said[QStringLiteral("aria-setsize")] = QString::number(model_->rowCount(parent));
        if (model_->hasChildren(index)) said[QStringLiteral("aria-expanded")] = spoken(tree.isExpanded(index));
        QStringList text;
        for (int column = 0; column < model_->columnCount(parent); ++column)
            if (!tree.isColumnHidden(column)) text << words(index.siblingAtColumn(column));
        text.removeAll(QString());
        items.append(QJsonArray{number(index), said, text.join(QStringLiteral(", ")), place(tree.visualRect(index), {})});
    }
    void addRows(QJsonArray& items, const QTreeView& tree, const QModelIndex& parent, int level, bool selectable) {
        for (int row = 0; row < model_->rowCount(parent) && shown_.size() <= most; ++row) {
            const auto index = model_->index(row, 0, parent);
            if (tree.isRowHidden(row, parent)) continue;
            addRow(items, tree, index, level, selectable);
            if (tree.isExpanded(index)) addRows(items, tree, index, level + 1, selectable);
        }
    }
    void addTree(QJsonArray& items, const QTreeView& tree, bool selectable) {
        const auto root = tree.rootIndex();
        addRows(items, tree, root, 1, selectable);
        if (shown_.size() <= most) return;
        // All of a tree that is short. Of a long one, what there is to see.
        items = {};
        shown_.clear();
        for (auto index = tree.indexAt({0, 0}); index.isValid() && tree.visualRect(index).top() < tree.viewport()->height(); index = tree.indexBelow(index)) {
            int level = 1;
            for (auto above = index.parent(); above.isValid() && above != root; above = above.parent()) ++level;
            addRow(items, tree, index.siblingAtColumn(0), level, selectable);
        }
    }
    void addTable(QJsonArray& items, QTableView& table, bool selectable) {
        const auto root = table.rootIndex();
        const int rows = model_->rowCount(root), columns = model_->columnCount(root);
        // The days of the week are a row of the calendar like the weeks.
        const bool calendar = qobject_cast<QCalendarWidget*>(table.parentWidget());
        if (auto* header = table.horizontalHeader(); !header->isHidden()) {
            QJsonArray cells;
            for (int at = 0; at < columns; ++at) {
                const int column = header->logicalIndex(at);
                if (table.isColumnHidden(column)) continue;
                cells.append(QJsonArray{-1, QJsonObject{{QStringLiteral("role"), QStringLiteral("columnheader")}},
                    model_->headerData(column, Qt::Horizontal).toString(),
                    QJsonArray{header->sectionViewportPosition(column), 0, header->sectionSize(column), header->height()}});
            }
            items.append(QJsonArray{-1, QJsonObject{{QStringLiteral("role"), QStringLiteral("row")}}, QString(),
                QJsonArray{header->x(), header->y(), header->width(), header->height()}, cells});
        }
        // All of a table that is short. Of a long one, what there is to see.
        int first = 0, last = rows - 1;
        if (rows * columns > most) {
            first = std::max(0, table.rowAt(0));
            const int end = table.rowAt(table.viewport()->height() - 1);
            last = end < 0 ? rows - 1 : end;
            last = std::min(last, first + most / std::max(1, columns));
        }
        for (int row = first; row <= last; ++row) {
            if (table.isRowHidden(row)) continue;
            QJsonArray cells;
            QRect whole;
            for (int column = 0; column < columns; ++column)
                if (!table.isColumnHidden(column)) whole |= table.visualRect(model_->index(row, column, root));
            for (int at = 0; at < columns; ++at) {
                const int column = table.horizontalHeader()->logicalIndex(at);
                if (table.isColumnHidden(column)) continue;
                const auto index = model_->index(row, column, root);
                const bool day = calendar && row == 0;
                auto said = day ? QJsonObject{{QStringLiteral("role"), QStringLiteral("columnheader")}}
                                : states(index, QStringLiteral("gridcell"), selectable);
                cells.append(QJsonArray{day ? -1 : number(index), said, words(index), place(table.visualRect(index), whole.topLeft() + table.viewport()->pos())});
            }
            items.append(QJsonArray{-1, QJsonObject{{QStringLiteral("role"), QStringLiteral("row")},
                {QStringLiteral("aria-rowindex"), QString::number(row + (table.horizontalHeader()->isHidden() ? 1 : 2))}}, QString(), place(whole, {}), cells});
        }
    }

    void show() {
        follow();
        auto* node = interfaceAt(address_);
        if (!node || !model_ || !view_->isVisible()) return;
        shown_.clear();
        const auto mode = view_->selectionMode();
        const bool selectable = mode != QAbstractItemView::NoSelection;
        const auto root = view_->rootIndex();
        QJsonArray items;
        QString role;
        QJsonObject said;
        if (auto* table = qobject_cast<QTableView*>(view_)) {
            role = QStringLiteral("grid");
            said[QStringLiteral("aria-rowcount")] = QString::number(model_->rowCount(root) + !table->horizontalHeader()->isHidden());
            addTable(items, *table, selectable);
        } else if (auto* tree = qobject_cast<QTreeView*>(view_)) {
            role = QStringLiteral("tree");
            addTree(items, *tree, selectable);
        } else {
            const auto* list = qobject_cast<QListView*>(view_);
            const int column = list ? list->modelColumn() : 0;
            const int rows = model_->rowCount(root);
            bool any = selectable;
            for (int row = 0; row < rows && !any; ++row) any = model_->index(row, column, root).data(Qt::CheckStateRole).isValid();
            role = any ? QStringLiteral("listbox") : QStringLiteral("list");
            const bool all = rows <= most;
            for (int row = all ? 0 : std::max(0, view_->indexAt({1, 1}).row()); row < rows; ++row) {
                if (list && list->isRowHidden(row)) continue;
                const auto index = model_->index(row, column, root);
                const auto box = view_->visualRect(index);
                if (!all && box.top() >= view_->viewport()->height()) break;
                // The heading of a group is not one of the choices.
                const bool choice = any && index.flags() & (Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
                auto own = any && !choice ? QJsonObject{{QStringLiteral("role"), QStringLiteral("presentation")}}
                                          : states(index, any ? QStringLiteral("option") : QStringLiteral("listitem"), selectable);
                if (!all) {
                    own[QStringLiteral("aria-posinset")] = QString::number(row + 1);
                    own[QStringLiteral("aria-setsize")] = QString::number(rows);
                }
                items.append(QJsonArray{number(index), own, words(index), place(box, {})});
            }
        }
        said[QStringLiteral("role")] = role;
        said[QStringLiteral("aria-label")] = orNothing(node->text(QAccessible::Name));
        said[QStringLiteral("aria-description")] = orNothing(node->text(QAccessible::Description));
        said[QStringLiteral("aria-disabled")] = view_->isEnabled() ? QJsonValue() : QJsonValue(QStringLiteral("true"));
        said[QStringLiteral("aria-multiselectable")] = role != QLatin1String("list") && selectable && mode != QAbstractItemView::SingleSelection
                                                           ? QJsonValue(QStringLiteral("true")) : QJsonValue();
        const int current = role == QLatin1String("list") ? -1 : static_cast<int>(shown_.indexOf(QPersistentModelIndex(view_->currentIndex())));
        const auto json = QJsonDocument(QJsonObject{{QStringLiteral("attributes"), said}, {QStringLiteral("items"), items},
            {QStringLiteral("current"), current}, {QStringLiteral("focused"), hasOwnFocus(*view_)}}).toJson(QJsonDocument::Compact);
        shadcn_access_show(address_, json.constData());
    }

    static constexpr int most = 2000;
    size_t address_;
    QAbstractItemView* view_;
    QPointer<QAbstractItemModel> model_;
    QPointer<QItemSelectionModel> selection_;
    QList<QPersistentModelIndex> shown_;
    QTimer timer_;
};

ViewWatcher* watcherOf(size_t address) {
    auto* node = interfaceAt(address);
    auto* view = node ? qobject_cast<QAbstractItemView*>(node->object()) : nullptr;
    return view ? static_cast<ViewWatcher*>(view->findChild<QObject*>(QStringLiteral("shadcnAccessView"), Qt::FindDirectChildrenOnly)) : nullptr;
}

QString roleName(QAccessibleInterface& node) {
    switch (node.role()) {
    case QAccessible::Graphic: return QStringLiteral("img");
    case QAccessible::Link: return QStringLiteral("link");
    case QAccessible::ComboBox: return QStringLiteral("combobox");
    case QAccessible::AlertMessage: return QStringLiteral("alert");
    case QAccessible::StatusBar: return QStringLiteral("status");
    case QAccessible::ToolTip: return QStringLiteral("tooltip");
    case QAccessible::PopupMenu: return QStringLiteral("menu");
    case QAccessible::MenuBar: return QStringLiteral("menubar");
    case QAccessible::Separator:
        // One that can be moved has to say where it is, which Qt does not know.
        return node.state().focusable ? QString() : QStringLiteral("separator");
    default: return {};
    }
}

QByteArray describe(QAccessibleInterface& node, bool input) {
    const auto state = node.state();
    const auto role = node.role();
    const auto name = nameOf(node);
    auto* widget = qobject_cast<QWidget*>(node.object());
    QJsonObject said, told;
    const auto say = [&said](const char* key, const QJsonValue& value) { said[QLatin1String(key)] = value; };

    say("aria-owns", {}); // Qt says with it that a tab contains the list that it is in
    say("inert", state.invisible ? QJsonValue(QString()) : QJsonValue());
    // A table says what its headers do. The button in its corner has no name, and the keys select all.
    if (widget && (qobject_cast<QHeaderView*>(widget) || (qobject_cast<QAbstractButton*>(widget) && qobject_cast<QTableView*>(widget->parentWidget()))))
        told[QStringLiteral("header")] = true;
    if (const auto kind = roleName(node); !kind.isEmpty()) {
        say("role", kind);
        say("aria-label", orNothing(name));
        say("title", {});
    }
    if (const auto* more = node.attributesInterface(); more && more->attributeKeys().contains(QAccessible::Attribute::Level)) {
        say("role", QStringLiteral("heading"));
        say("aria-level", QString::number(more->attributeValue(QAccessible::Attribute::Level).toInt()));
    }
    if (state.expandable) say("aria-expanded", spoken(state.expanded));
    if (widget && isCurrent(*widget)) say("aria-current", spoken(qobject_cast<QAbstractButton*>(widget)->isChecked()));

    switch (role) {
    case QAccessible::EditableText: {
        say("aria-label", orNothing(name));
        const bool lines = qobject_cast<QPlainTextEdit*>(widget) || qobject_cast<QTextEdit*>(widget);
        if (lines) {
            say("aria-multiline", QStringLiteral("true"));
            told[QStringLiteral("lines")] = true;
            told[QStringLiteral("text")] = node.text(QAccessible::Value);
        }
        // The field of a combo box is what has the focus, so it is the combo box here.
        if (const auto* combo = widget ? qobject_cast<QComboBox*>(widget->parentWidget()) : nullptr) {
            const bool open = isOpen(*combo);
            say("role", QStringLiteral("combobox"));
            say("aria-label", orNothing(nameOf(*QAccessible::queryAccessibleInterface(widget->parentWidget()))));
            say("aria-haspopup", QStringLiteral("listbox"));
            say("aria-expanded", spoken(open));
            say("aria-controls", open ? QJsonValue(popupOf(*combo)) : QJsonValue());
        }
        if (auto* text = node.textInterface()) {
            int from = text->cursorPosition(), to = from;
            if (text->selectionCount() > 0) text->selection(0, &from, &to);
            told[QStringLiteral("selection")] = QJsonArray{from, to};
        }
        break;
    }
    case QAccessible::ComboBox: {
        const auto* combo = qobject_cast<QComboBox*>(widget);
        if (combo && combo->isEditable()) {
            say("role", QStringLiteral("group"));
            break;
        }
        const bool open = combo && isOpen(*combo);
        say("aria-haspopup", QStringLiteral("listbox"));
        say("aria-expanded", spoken(open));
        say("aria-controls", open ? QJsonValue(popupOf(*combo)) : QJsonValue());
        told[QStringLiteral("content")] = node.text(QAccessible::Value);
        break;
    }
    case QAccessible::ButtonMenu:
    case QAccessible::ButtonDropDown: {
        const auto* push = qobject_cast<QPushButton*>(widget);
        say("role", {});
        say("title", {});
        say("aria-label", orNothing(name));
        say("aria-haspopup", QStringLiteral("menu"));
        say("aria-expanded", spoken(push && push->menu() && push->menu()->isVisible()));
        break;
    }
    case QAccessible::MenuItem: {
        const auto* action = qobject_cast<QAction*>(node.object());
        const bool one = action && action->actionGroup() && action->actionGroup()->isExclusive();
        if (action && action->isSeparator()) {
            say("role", QStringLiteral("separator"));
            break;
        }
        say("title", {});
        say("aria-label", orNothing(name));
        if (action && action->isCheckable()) {
            say("role", one ? QStringLiteral("menuitemradio") : QStringLiteral("menuitemcheckbox"));
            say("aria-checked", spoken(action->isChecked()));
        }
        if (action && action->menu()) {
            say("aria-haspopup", QStringLiteral("menu"));
            say("aria-expanded", spoken(action->menu()->isVisible()));
        }
        break;
    }
    case QAccessible::Grouping: // or a button until something else to press appeared in it
        // Without a name there is nothing to say about a group.
        say("role", name.isEmpty() && !state.focusable ? QJsonValue() : QJsonValue(QStringLiteral("group")));
        told[QStringLiteral("parts")] = true;
        break;
    case QAccessible::PageTab:
        say("aria-selected", spoken(state.selected || state.checked));
        say("title", {});
        break;
    case QAccessible::Dialog:
        say("aria-label", orNothing(name));
        say("aria-modal", widget && widget->isModal() ? QJsonValue(QStringLiteral("true")) : QJsonValue());
        break;
    case QAccessible::ProgressBar:
    case QAccessible::ToolBar: say("aria-label", orNothing(name)); break;
    case QAccessible::CheckBox:
        if (input) told[QStringLiteral("checked")] = static_cast<bool>(state.checked);
        break;
    case QAccessible::RadioButton:
        // All radio buttons on the page are one group to Qt, of which the browser lets one be checked.
        told[QStringLiteral("group")] = QStringLiteral("group%1").arg(reinterpret_cast<quintptr>(node.parent()));
        told[QStringLiteral("checked")] = static_cast<bool>(state.checked);
        break;
    case QAccessible::Slider:
        say("type", QStringLiteral("range"));
        if (auto* value = node.valueInterface()) told[QStringLiteral("value")] = value->currentValue().toString();
        break;
    default: break;
    }
    if (role != QAccessible::EditableText || !input || widget) told[QStringLiteral("description")] = node.text(QAccessible::Description);
    if (state.focusable && !input && role != QAccessible::Button) say("tabindex", QStringLiteral("-1"));
    if (widget) {
        told[QStringLiteral("focused")] = hasOwnFocus(*widget);
        // One thumb of a slider has it, and not the whole. The same goes for the field of a combo box.
        const auto* combo = qobject_cast<QComboBox*>(widget);
        const auto* part = combo && combo->isEditable() ? QAccessible::queryAccessibleInterface(combo->lineEdit()) : node.focusChild();
        if (part && part != &node && (combo || !part->object()))
            told[QStringLiteral("part")] = static_cast<qint64>(reinterpret_cast<size_t>(part));
        if (widget->window()->graphicsProxyWidget()) {
            const auto drawn = QSizeF(widget->size()) * drawnScale(*widget);
            told[QStringLiteral("size")] = QJsonArray{qRound(drawn.width()), qRound(drawn.height())};
        }
        if (qobject_cast<QAbstractItemView*>(widget) && !qobject_cast<QHeaderView*>(widget)) told[QStringLiteral("view")] = true;
    }
    told[QStringLiteral("attributes")] = said;
    return QJsonDocument(told).toJson(QJsonDocument::Compact);
}

/// What a window is. Nothing for one that holds an application.
QByteArray describeWindow(const QAccessibleInterface& content) {
    const auto* node = &content;
    while (node && !qobject_cast<QWidget*>(node->object())) node = node->parent();
    const auto* part = node ? qobject_cast<QWidget*>(node->object()) : nullptr;
    const auto* window = part ? part->window() : nullptr;
    const auto* dialog = qobject_cast<const QDialog*>(window);
    const auto* menu = qobject_cast<const QMenu*>(window);
    QString role, name = window ? window->accessibleName() : QString();
    if (dialog) role = qobject_cast<const AlertDialog*>(window) ? QStringLiteral("alertdialog") : QStringLiteral("dialog");
    else if (menu) role = QStringLiteral("menu");
    else if (qobject_cast<const Tooltip*>(window)) role = QStringLiteral("tooltip");
    else if (qobject_cast<const Popover*>(window)) role = name.isEmpty() ? QStringLiteral("group") : QStringLiteral("dialog");
    if (name.isEmpty() && dialog) name = window->windowTitle();
    if (menu) name = nameOf(*QAccessible::queryAccessibleInterface(const_cast<QWidget*>(window)));
    QJsonObject said{{QStringLiteral("role"), orNothing(role)}, {QStringLiteral("aria-label"), role.isEmpty() ? QJsonValue() : orNothing(name)}};
    said[QStringLiteral("aria-modal")] = dialog && dialog->isModal() ? QJsonValue(QStringLiteral("true")) : QJsonValue();
    said[QStringLiteral("aria-description")] = role.isEmpty() ? QJsonValue() : orNothing(window->accessibleDescription());
    QJsonObject told{{QStringLiteral("attributes"), said}};
    if (auto* view = qobject_cast<const QAbstractItemView*>(window))
        told[QStringLiteral("view")] = static_cast<qint64>(reinterpret_cast<size_t>(QAccessible::queryAccessibleInterface(const_cast<QAbstractItemView*>(view))));
    return QJsonDocument(told).toJson(QJsonDocument::Compact);
}
} // namespace

QAccessibleInterface* createWebView(QAbstractItemView& view) { return new ViewInterface(view); }

void startWebAccessibility() { shadcn_access_start(); }

void updateWebAccessibility(QWidget& widget) {
    if (auto* node = QAccessible::isActive() ? QAccessible::queryAccessibleInterface(&widget) : nullptr)
        shadcn_access_update(reinterpret_cast<size_t>(node));
}

void announceOnWeb(const QString& text, bool urgent) { shadcn_access_say(text.toUtf8().constData(), urgent); }

} // namespace shadcn::detail

extern "C" {
EMSCRIPTEN_KEEPALIVE const char* shadcn_access_describe(size_t address, int input) {
    static QByteArray said;
    auto* node = shadcn::detail::interfaceAt(address);
    if (!node) return nullptr;
    said = shadcn::detail::describe(*node, input != 0);
    return said.constData();
}
EMSCRIPTEN_KEEPALIVE const char* shadcn_access_window(size_t address) {
    static QByteArray said;
    auto* node = shadcn::detail::interfaceAt(address);
    said = node ? shadcn::detail::describeWindow(*node) : QByteArrayLiteral("{\"attributes\":{}}");
    return said.constData();
}
EMSCRIPTEN_KEEPALIVE void shadcn_access_view(size_t address) {
    if (auto* known = shadcn::detail::watcherOf(address)) return known->setAddress(address);
    auto* node = shadcn::detail::interfaceAt(address);
    if (auto* view = node ? qobject_cast<QAbstractItemView*>(node->object()) : nullptr)
        new shadcn::detail::ViewWatcher(view, address);
}
EMSCRIPTEN_KEEPALIVE void shadcn_access_click(size_t address, int item) {
    if (auto* watcher = shadcn::detail::watcherOf(address)) watcher->click(item);
}
EMSCRIPTEN_KEEPALIVE void shadcn_access_press(size_t address) {
    auto* node = shadcn::detail::interfaceAt(address);
    auto* action = node && !node->state().disabled ? node->actionInterface() : nullptr;
    if (!action) return;
    for (const auto& name : {QAccessibleActionInterface::showMenuAction(), QAccessibleActionInterface::pressAction()})
        if (action->actionNames().contains(name)) return action->doAction(name);
}
EMSCRIPTEN_KEEPALIVE void shadcn_access_value(size_t address, double value) {
    auto* node = shadcn::detail::interfaceAt(address);
    if (auto* number = node && !node->state().disabled ? node->valueInterface() : nullptr; number && number->currentValue().toDouble() != value)
        number->setCurrentValue(value);
}
}
