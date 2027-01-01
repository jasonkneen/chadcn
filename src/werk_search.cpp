// SPDX-License-Identifier: MIT
// Native Qt adaptations of n8n Werk's search and inline completion controls.
#include <shadcn/werk_search.hpp>
#include <shadcn/werk_icons.hpp>

#include "code_font.hpp"

#include <QApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QRegularExpression>
#include <QSet>
#include <QSignalBlocker>
#include <QTextBlock>
#include <QTextDocument>
#include <algorithm>
#include <utility>

namespace shadcn {
namespace {
QFont searchFont(QFont font, int px, QFont::Weight weight = QFont::Normal) {
    font.setPixelSize(px);
    font.setWeight(weight);
    return font;
}
void muted(QLabel& label) {
    label.setFont(searchFont(label.font(), 12));
    label.setForegroundRole(QPalette::PlaceholderText);
    label.setMinimumHeight(18);
}
void searchField(Input& field) {
    field.setFont(searchFont(field.font(), 13));
    field.setMinimumHeight(33);
}
Button* action(QWidget* host, const QIcon& icon, const QString& name) {
    auto* button = new Button({}, host);
    button->setIcon(icon);
    button->setButtonSize(ButtonSize::IconSm);
    button->setVariant(Variant::Ghost);
    button->setAccessibleName(name);
    button->setToolTip(name);
    return button;
}
class SearchToggle final : public Toggle {
public:
    using Toggle::Toggle;
    QSize sizeHint() const override {
        auto size = Toggle::sizeHint();
        size.rwidth() -= 6; // six pixels of inline padding plus the border
        return size.expandedTo({24, 24});
    }
};
Toggle* option(QWidget* host, const QString& label, const QString& name) {
    auto* toggle = new SearchToggle(label, host);
    toggle->setFont(searchFont(toggle->font(), 13));
    toggle->setToggleSize(ToggleSize::Sm);
    toggle->setAccessibleName(name);
    toggle->setToolTip(name);
    return toggle;
}
constexpr int findProperty = QTextFormat::UserProperty + 0x5346;
constexpr int rowLimit = 100;
constexpr int matchLimit = 1000;
} // namespace

FindBar::FindBar(QWidget* parent)
    : QWidget(parent), query_(new Input(this)), counter_(new QLabel(this)),
      matchCase_(option(this, tr("Aa"), tr("Match case"))),
      previous_(action(this, werkIcon("arrow-up"), tr("Previous match"))),
      next_(action(this, werkIcon("arrow-down"), tr("Next match"))) {
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    searchField(*query_);
    muted(*counter_);
    query_->setPlaceholderText(tr("Find in page"));
    query_->installEventFilter(this);
    setFocusProxy(query_);
    counter_->setAccessibleName(tr("Match count"));
    auto* close = action(this, werkIcon("x"), tr("Close find"));
    layout->addWidget(query_, 1);
    layout->addWidget(counter_);
    layout->addWidget(matchCase_);
    layout->addWidget(previous_);
    layout->addWidget(next_);
    layout->addWidget(close);
    connect(close, &Button::clicked, this, &FindBar::dismiss);
    connect(query_, &Input::textChanged, this, &FindBar::refresh);
    connect(matchCase_, &Toggle::toggled, this, &FindBar::refresh);
    connect(previous_, &Button::clicked, this, &FindBar::previous);
    connect(next_, &Button::clicked, this, &FindBar::next);
    refresh();
}
FindBar::~FindBar() { highlight(false); }
void FindBar::attach(QPlainTextEdit& editor) { bind(editor, *editor.document()); }
void FindBar::attach(QTextEdit& editor) { bind(editor, *editor.document()); }
void FindBar::bind(QWidget& editor, QTextDocument& document) {
    detach();
    editor_ = &editor;
    document_ = &document;
    connect(&document, &QTextDocument::contentsChanged, this, &FindBar::refresh);
    connect(&editor, &QObject::destroyed, this, [this] {
        editor_.clear();
        detach();
    });
    refresh();
}
void FindBar::detach() {
    highlight(false);
    if (document_) disconnect(document_, nullptr, this, nullptr);
    if (editor_) disconnect(editor_, nullptr, this, nullptr);
    document_.clear();
    editor_.clear();
    refresh();
}
void FindBar::setCaseSensitive(bool enabled) { matchCase_->setChecked(enabled); }
bool FindBar::caseSensitive() const { return matchCase_->isChecked(); }
void FindBar::open() {
    show();
    query_->setFocus();
    query_->selectAll();
}
void FindBar::dismiss() {
    hide();
    if (editor_) editor_->setFocus();
    emit dismissed();
}
void FindBar::hideEvent(QHideEvent* event) {
    highlight(false);
    QWidget::hideEvent(event);
}
void FindBar::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    refresh();
}
void FindBar::next() {
    if (matchCount()) selectMatch((current_ + 1) % matchCount());
}
void FindBar::previous() {
    if (matchCount()) selectMatch((current_ + matchCount() - 1) % matchCount());
}
void FindBar::refresh() {
    matches_.clear();
    const auto text = query_->text();
    if (document_ && !text.isEmpty()) {
        const auto flags = caseSensitive() ? QTextDocument::FindCaseSensitively : QTextDocument::FindFlags{};
        QTextCursor cursor(document_);
        while (!(cursor = document_->find(text, cursor, flags)).isNull()) matches_.append(cursor);
    }
    previous_->setEnabled(!matches_.isEmpty());
    next_->setEnabled(!matches_.isEmpty());
    selectMatch(matches_.isEmpty() ? -1 : 0);
}
void FindBar::selectMatch(int index) {
    current_ = index;
    counter_->setText(query_->text().isEmpty() ? QString{} : tr("%1/%2").arg(currentMatch()).arg(matchCount()));
    if (isVisible()) highlight(true);
    emit resultChanged(currentMatch(), matchCount());
}
void FindBar::highlight(bool enabled) {
    if (!editor_) return;
    const auto apply = [this, enabled](auto& edit) {
        auto selections = edit.extraSelections();
        selections.removeIf([this](const QTextEdit::ExtraSelection& s) {
            return s.format.property(findProperty).value<QObject*>() == this;
        });
        if (enabled && document_ && document_ == edit.document() && current_ >= 0) {
            const auto active = edit.palette().highlight().color();
            auto faint = active;
            faint.setAlpha(51);
            for (int i = 0; i < matchCount(); ++i) {
                QTextEdit::ExtraSelection selection;
                selection.cursor = matches_.at(i);
                selection.format.setBackground(i == current_ ? active : faint);
                if (i == current_) selection.format.setForeground(edit.palette().highlightedText());
                selection.format.setProperty(findProperty, QVariant::fromValue<QObject*>(this));
                selections.append(selection);
            }
            // Select the active occurrence in the editor so its native scrolling
            // and accessibility mechanisms follow it without moving keyboard focus.
            edit.setTextCursor(matches_.at(current_));
        }
        edit.setExtraSelections(selections);
    };
    if (auto* plain = qobject_cast<QPlainTextEdit*>(editor_)) apply(*plain);
    else if (auto* rich = qobject_cast<QTextEdit*>(editor_)) apply(*rich);
}
bool FindBar::eventFilter(QObject* object, QEvent* event) {
    if (object == query_ && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) dismiss();
        else if (key->matches(QKeySequence::Find)) query_->selectAll();
        else if (key->matches(QKeySequence::FindPrevious)) previous();
        else if (key->matches(QKeySequence::FindNext)) next();
        else if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter ||
                 (key->key() == Qt::Key_G && key->modifiers().testFlag(Qt::ControlModifier))) {
            if (key->modifiers().testFlag(Qt::ShiftModifier)) previous(); else next();
        } else return false;
        return true;
    }
    return QWidget::eventFilter(object, event);
}

namespace {
class SearchIcon final : public QWidget {
public:
    explicit SearchIcon(QWidget* parent) : QWidget(parent) {
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override { return {16, 16}; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setPen(palette().windowText().color());
        werkIcon("search").paint(&painter, rect());
    }
};

class QuickRows final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override {
        return {0, index.flags().testFlag(Qt::ItemIsEnabled) ? 37 : 26};
    }
    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& index) const override {
        p->save();
        p->setClipRect(opt.rect, Qt::IntersectClip);
        p->setRenderHint(QPainter::Antialiasing);
        const auto row = opt.rect.adjusted(0, 1, 0, -1);
        const auto visual = [&](const QRect& box) { return QStyle::visualRect(opt.direction, row, box); };
        const bool heading = !index.flags().testFlag(Qt::ItemIsEnabled);
        if (!heading && opt.state.testFlag(QStyle::State_Selected)) {
            p->setPen(Qt::NoPen);
            p->setBrush(opt.palette.alternateBase());
            p->drawRoundedRect(row, 6, 6);
        }
        auto label = row.adjusted(10, 0, -10, 0);
        p->setPen((heading ? opt.palette.placeholderText() : opt.palette.text()).color());
        if (!heading) {
            const auto icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
            icon.paint(p, visual(QRect(label.x(), label.y() + (label.height() - 16) / 2, 16, 16)));
            label.adjust(22, 0, 0, 0);
            const auto hint = index.data(Qt::AccessibleDescriptionRole).toString();
            if (!hint.isEmpty()) {
                p->setFont(searchFont(opt.font, 11, QFont::Medium));
                const int width = std::min(p->fontMetrics().horizontalAdvance(hint), std::max(0, label.width() / 2));
                const QRect meta(label.right() - width + 1, label.top(), width, label.height());
                p->drawText(visual(meta), Qt::AlignTrailing | Qt::AlignVCenter,
                            p->fontMetrics().elidedText(hint, Qt::ElideRight, width));
                label.adjust(0, 0, -width - 8, 0);
            }
        }
        p->setFont(searchFont(opt.font, heading ? 12 : 13, heading ? QFont::DemiBold : QFont::Medium));
        p->drawText(visual(label), Qt::AlignLeading | Qt::AlignVCenter,
                    p->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, label.width()));
        p->restore();
    }
};
} // namespace

QuickOpen::QuickOpen(QWidget* parent) : Command(parent) {
    auto* stack = static_cast<QVBoxLayout*>(layout());
    stack->setContentsMargins(15, 15, 15, 15);
    stack->setSpacing(12);
    stack->removeWidget(&search());
    auto* bar = new QHBoxLayout;
    bar->setSpacing(8);
    bar->addWidget(new SearchIcon(this));
    bar->addWidget(&search(), 1);
    auto* back = new Button(tr("Back"), this);
    back->setButtonSize(ButtonSize::Sm);
    back->setVariant(Variant::Ghost);
    back->setAccessibleName(tr("Back to recent files"));
    bar->addWidget(back);
    stack->insertLayout(0, bar);
    connect(back, &Button::clicked, this, [this] { switchTo(Mode::Files); });
    searchField(search());
    search().setAccessibleName(tr("Quick open"));
    list().setAccessibleName(tr("Quick open results"));
    list().setItemDelegate(new QuickRows(&list()));
    connect(&list(), &QListWidget::itemEntered, this, [this](QListWidgetItem* item) {
        if (item->flags().testFlag(Qt::ItemIsEnabled)) list().setCurrentItem(item);
    });
    connect(&search(), &Input::textChanged, this, [this] {
        if (mode_ == Mode::Files) refresh();
        else fitRows();
    });
    connect(this, &Command::triggered, this, [this](const QVariant& value) {
        if (mode_ != Mode::Files) {
            const auto chosen = mode_;
            switchTo(Mode::Files);
            if (chosen == Mode::Workspaces) emit workspaceRequested(value);
            else emit branchRequested(value);
        } else if (value.metaType().id() == QMetaType::Int) switchTo(static_cast<Mode>(value.toInt()));
        else emit fileRequested(value.toString());
    });
    switchTo(Mode::Files);
}
void QuickOpen::setFiles(const QStringList& paths) { files_ = paths; refresh(); }
void QuickOpen::setRecentFiles(const QStringList& oldestFirst) { recent_ = oldestFirst; refresh(); }
void QuickOpen::setWorkspaces(const QList<CommandEntry>& workspaces) { workspaces_ = workspaces; refresh(); }
void QuickOpen::setBranches(const QList<CommandEntry>& branches) { branches_ = branches; refresh(); }
void QuickOpen::switchTo(Mode mode) {
    mode_ = mode;
    search().clear();
    search().setPlaceholderText(mode == Mode::Files ? tr("Search files by name…") :
                                mode == Mode::Workspaces ? tr("Switch workspace") : tr("Switch branch"));
    refresh();
    search().setFocus();
}
void QuickOpen::fitRows() {
    int height = 0;
    for (int i = 0; i < list().count() && height < 350; ++i) {
        if (!list().item(i)->isHidden()) height += list().sizeHintForRow(i);
    }
    list().setFixedHeight(std::clamp(height, 0, 350));
}
void QuickOpen::refresh() {
    const auto showEntries = [this](const QList<CommandEntry>& entries) {
        setEmptyText(tr("No matches"));
        setItems(entries);
        const auto actionIcon = werkIcon("chevron-right");
        const auto fileIcon = werkIcon("file");
        for (int i = 0; i < list().count(); ++i) {
            auto* item = list().item(i);
            if (!item->flags().testFlag(Qt::ItemIsEnabled)) continue;
            const bool file = mode_ == Mode::Files && item->data(Qt::UserRole).metaType().id() == QMetaType::QString;
            item->setIcon(file ? fileIcon : actionIcon);
        }
        fitRows();
    };
    if (mode_ != Mode::Files) {
        showEntries(mode_ == Mode::Workspaces ? workspaces_ : branches_);
        return;
    }
    const auto term = search().text();
    QList<CommandEntry> entries;
    if (term.isEmpty()) {
        if (!workspaces_.isEmpty()) entries.append({tr("Switch workspace"), static_cast<int>(Mode::Workspaces)});
        if (!branches_.isEmpty()) entries.append({tr("Switch branch"), static_cast<int>(Mode::Branches)});
    }
    const bool recent = term.isEmpty() && !recent_.isEmpty();
    const auto& paths = recent ? recent_ : files_;
    QSet<QString> seen;
    for (qsizetype i = 0; i < paths.size() && seen.size() < rowLimit; ++i) {
        const auto& path = paths.at(recent ? paths.size() - i - 1 : i);
        if (path.isEmpty() || seen.contains(path) || !path.contains(term, Qt::CaseInsensitive)) continue;
        seen.insert(path);
        const auto slash = std::max(path.lastIndexOf('/'), path.lastIndexOf('\\'));
        entries.append({path.mid(slash + 1), path, recent ? tr("Recently opened") : QString{}, {path},
                        slash > 0 ? path.left(slash) : QString{}});
    }
    showEntries(entries);
}
bool QuickOpen::eventFilter(QObject* object, QEvent* event) {
    if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        if (mode_ != Mode::Files || !search().text().isEmpty()) switchTo(Mode::Files);
        else emit dismissed();
        return true;
    }
    return Command::eventFilter(object, event);
}

namespace {
// Keep the tree's native selection, keyboard handling and accessible text, but draw
// file summaries and individual matches as the two distinct rows in the preview.
class ContentRows final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    static constexpr int headingHeight = 20;
    static constexpr int matchHeight = 28;
    static constexpr int gap = 12;
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override {
        return {0, index.parent().isValid() ? matchHeight : headingHeight + (index.row() ? gap : 0)};
    }
    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& index) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        auto row = opt.rect;
        p->setClipRect(row, Qt::IntersectClip);
        p->setPen(opt.palette.text().color());
        if (!index.parent().isValid()) {
            row.setTop(row.bottom() + 1 - headingHeight);
            const auto arrow = werkIcon(opt.state.testFlag(QStyle::State_Open) ? "chevron-down" : "chevron-right");
            arrow.paint(p, QStyle::visualRect(opt.direction, row, QRect(row.x(), row.y() + 2, 16, 16)));
            p->setFont(searchFont(opt.font, 14, QFont::DemiBold));
            const auto title = QStyle::visualRect(opt.direction, row, row.adjusted(18, 0, 0, 0));
            p->drawText(title, Qt::AlignLeading | Qt::AlignVCenter,
                        p->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, title.width()));
        } else {
            if (opt.state & (QStyle::State_Selected | QStyle::State_MouseOver)) {
                p->setPen(Qt::NoPen);
                p->setBrush(opt.palette.alternateBase());
                p->drawRoundedRect(row, 6, 6);
            }
            const int column = index.data(Qt::UserRole + 1).toInt();
            const auto position = QStringLiteral("%1:%2").arg(index.data(Qt::UserRole).toInt()).arg(column);
            row.adjust(11, 0, -11, 0);
            p->setFont(searchFont(opt.font, 12));
            p->setPen(opt.palette.placeholderText().color());
            p->drawText(row, Qt::AlignLeading | Qt::AlignVCenter, position);
            row = QStyle::visualRect(opt.direction, row, row.adjusted(p->fontMetrics().horizontalAdvance(position) + 6, 0, 0, 0));
            auto code = searchFont(opt.font, 11, QFont::Medium);
            code.setFamily(detail::inlineCodeFontFamily());
            p->setFont(code);
            const auto fm = p->fontMetrics();
            const auto text = fm.elidedText(index.data(Qt::UserRole + 2).toString(), Qt::ElideRight, row.width());
            const int length = index.data(Qt::UserRole + 3).toInt();
            if (length > 0 && column > 0 && column <= text.size()) {
                const int left = fm.horizontalAdvance(text.left(column - 1));
                const int width = fm.horizontalAdvance(text.mid(column - 1, length));
                auto highlight = opt.palette.highlight().color();
                highlight.setAlpha(51);
                p->setPen(Qt::NoPen);
                p->setBrush(highlight);
                p->drawRoundedRect(QRect(row.x() + left, row.y() + (row.height() - fm.height()) / 2,
                                         width, fm.height()), 2, 2);
            }
            p->setPen(opt.palette.text().color());
            p->drawText(row, Qt::AlignLeft | Qt::AlignAbsolute | Qt::AlignVCenter | Qt::TextSingleLine, text);
        }
        p->restore();
    }
};
} // namespace

ContentSearch::ContentSearch(QWidget* parent)
    : QWidget(parent), query_(new Input(this)), matchCase_(option(this, tr("Aa"), tr("Match case"))),
      wholeWord_(option(this, tr("ab"), tr("Whole word"))), regex_(option(this, tr(".*"), tr("Regular expression"))),
      filters_(option(this, tr("…"), tr("Filter files"))), include_(new Input(this)), exclude_(new Input(this)),
      status_(new QLabel(this)), results_(new QTreeWidget(this)) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    auto* bar = new QHBoxLayout;
    bar->setSpacing(4);
    layout->addLayout(bar);
    bar->addWidget(query_, 1);
    for (auto* toggle : {matchCase_, wholeWord_, regex_, filters_}) bar->addWidget(toggle);
    query_->setPlaceholderText(tr("Search in files"));
    include_->setPlaceholderText(tr("Files to include, e.g. *.cpp"));
    exclude_->setPlaceholderText(tr("Files to exclude, e.g. src/*"));
    auto* filterRow = new QHBoxLayout;
    filterRow->setSpacing(8);
    layout->addLayout(filterRow);
    for (auto* input : {include_, exclude_}) {
        input->hide();
        filterRow->addWidget(input, 1);
        connect(filters_, &Toggle::toggled, input, &QWidget::setVisible);
    }
    for (auto* input : {query_, include_, exclude_}) {
        searchField(*input);
        input->installEventFilter(this);
        connect(input, &Input::textChanged, this, &ContentSearch::schedule);
        connect(input, &Input::returnPressed, this, &ContentSearch::searchNow);
    }
    for (auto* toggle : {matchCase_, wholeWord_, regex_}) connect(toggle, &Toggle::toggled, this, &ContentSearch::schedule);
    muted(*status_);
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);
    layout->addWidget(status_);
    results_->setAccessibleName(tr("Matches by file"));
    results_->setHeaderHidden(true);
    results_->setFrameShape(QFrame::NoFrame);
    results_->setRootIsDecorated(false);
    results_->setIndentation(0);
    results_->setExpandsOnDoubleClick(false);
    results_->setMouseTracking(true);
    results_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    results_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    results_->setItemDelegate(new ContentRows(results_));
    results_->viewport()->setAutoFillBackground(false);
    results_->installEventFilter(this);
    layout->addWidget(results_, 1);
    connect(results_, &QTreeWidget::itemClicked, this, &ContentSearch::openItem);
    connect(results_, &QTreeWidget::itemExpanded, this, &ContentSearch::fitResults);
    connect(results_, &QTreeWidget::itemCollapsed, this, &ContentSearch::fitResults);
    fitResults();
    setFocusProxy(query_);
    timer_.setSingleShot(true);
    timer_.setInterval(200);
    connect(&timer_, &QTimer::timeout, this, &ContentSearch::searchNow);
}
ContentQuery ContentSearch::query() const {
    return {query_->text().trimmed(), matchCase_->isChecked(), wholeWord_->isChecked(), regex_->isChecked(),
            include_->text().trimmed(), exclude_->text().trimmed()};
}
void ContentSearch::setQuery(const ContentQuery& q) {
    query_->setText(q.text);
    matchCase_->setChecked(q.caseSensitive);
    wholeWord_->setChecked(q.wholeWord);
    regex_->setChecked(q.regex);
    include_->setText(q.include);
    exclude_->setText(q.exclude);
    filters_->setChecked(!q.include.isEmpty() || !q.exclude.isEmpty());
    schedule();
}
void ContentSearch::setDocuments(const QMap<QString, QString>& documents) {
    setOrderedDocuments(documents, documents.keys());
}
void ContentSearch::setOrderedDocuments(const QMap<QString, QString>& documents, const QStringList& paths) {
    documents_ = documents;
    paths_ = paths;
    local_ = true;
    schedule();
}
void ContentSearch::useExternalSearch() {
    documents_.clear();
    paths_.clear();
    local_ = false;
    schedule();
}
void ContentSearch::schedule() {
    ++request_; // Invalidate old replies now, not at the end of the debounce window.
    timer_.stop();
    results_->clear();
    fitResults();
    count_ = 0;
    const bool empty = query_->text().trimmed().isEmpty();
    status_->setText(empty ? QString{} : tr("Searching…"));
    if (!empty) timer_.start();
}
void ContentSearch::searchNow() {
    timer_.stop();
    const auto q = query();
    if (q.text.isEmpty()) return;
    ++request_;
    if (local_) searchBuffers(q);
    else emit searchRequested(request_, q);
}
void ContentSearch::searchBuffers(const ContentQuery& q) {
    auto pattern = q.regex ? q.text : QRegularExpression::escape(q.text);
    if (q.wholeWord) pattern = QStringLiteral("\\b(?:%1)\\b").arg(pattern);
    QRegularExpression re(pattern, QRegularExpression::UseUnicodePropertiesOption);
    if (!q.caseSensitive) re.setPatternOptions(re.patternOptions() | QRegularExpression::CaseInsensitiveOption);
    if (!re.isValid()) return setResults(request_, {}, re.errorString());
    const auto glob = [](const QString& text) {
        return QRegularExpression::fromWildcard(text, Qt::CaseInsensitive, QRegularExpression::NonPathWildcardConversion);
    };
    const auto include = glob(q.include), exclude = glob(q.exclude);
    QList<ContentMatch> found;
    for (const auto& path : std::as_const(paths_)) {
        const auto it = documents_.constFind(path);
        if (it == documents_.cend()) continue;
        if ((!q.include.isEmpty() && !include.match(path).hasMatch()) ||
            (!q.exclude.isEmpty() && exclude.match(path).hasMatch())) continue;
        int number = 0;
        for (auto line : QStringView(it.value()).tokenize(QChar(u'\n'))) {
            ++number;
            auto matches = re.globalMatchView(line);
            while (matches.hasNext()) {
                const auto match = matches.next();
                if (match.capturedLength() == 0) continue;
                found.append({path, number, static_cast<int>(match.capturedStart()) + 1, line.left(500).toString(),
                              static_cast<int>(match.capturedLength())});
                if (found.size() == matchLimit) return setResults(request_, found);
            }
        }
    }
    setResults(request_, found);
}
void ContentSearch::setResults(quint64 request, const QList<ContentMatch>& matches, const QString& error) {
    if (!request || request != request_ || query_->text().trimmed().isEmpty()) return;
    results_->clear();
    count_ = 0;
    if (!error.isEmpty()) {
        status_->setText(error);
        fitResults();
        return;
    }
    const auto q = query();
    const auto literalLength = q.regex ? 0 : static_cast<int>(q.text.size());
    QMap<QString, QTreeWidgetItem*> groups;
    for (const auto& match : matches) {
        auto*& group = groups[match.path];
        if (!group) {
            group = new QTreeWidgetItem(results_, {match.path});
            group->setExpanded(true);
        }
        auto* row = new QTreeWidgetItem(group, {tr("%1:%2  %3").arg(match.line).arg(match.column).arg(match.preview)});
        row->setData(0, Qt::UserRole, match.line);
        row->setData(0, Qt::UserRole + 1, match.column);
        row->setData(0, Qt::UserRole + 2, match.preview);
        row->setData(0, Qt::UserRole + 3, match.length > 0 ? match.length : literalLength);
        ++count_;
        if (count_ == matchLimit) break;
    }
    fitResults();
    const auto hits = count_ == 1 ? tr("1 match") : tr("%1%2 matches").arg(count_).arg(count_ == matchLimit ? "+" : "");
    const auto files = groups.size() == 1 ? tr("1 file") : tr("%1 files").arg(groups.size());
    status_->setText(count_ ? tr("%1 in %2").arg(hits, files) : tr("No matches"));
}
void ContentSearch::fitResults() {
    int height = 0;
    constexpr int limit = 400;
    for (int i = 0; i < results_->topLevelItemCount() && height < limit; ++i) {
        const auto* group = results_->topLevelItem(i);
        height += ContentRows::headingHeight + (i ? ContentRows::gap : 0);
        if (group->isExpanded()) height += group->childCount() * ContentRows::matchHeight;
    }
    results_->setFixedHeight(std::min(height, limit));
}
void ContentSearch::openItem(QTreeWidgetItem* item) {
    if (!item) return;
    if (!item->parent()) item->setExpanded(!item->isExpanded());
    else emit openRequested(item->parent()->text(0), item->data(0, Qt::UserRole).toInt(), item->data(0, Qt::UserRole + 1).toInt());
}
bool ContentSearch::eventFilter(QObject* object, QEvent* event) {
    if (event->type() == QEvent::KeyPress) {
        const auto key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Escape) {
            emit dismissed();
            return true;
        }
        if (object == results_ && (key == Qt::Key_Enter || key == Qt::Key_Return)) {
            openItem(results_->currentItem());
            return true;
        }
    }
    return QWidget::eventFilter(object, event);
}

CompletionPicker::CompletionPicker(QChar prefix, QWidget* parent)
    : Popover(parent), prefix_(prefix), command_(new Command(this)), description_(new QLabel(this)) {
    setWindowFlags(Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);
    setContentWidth(340);
    content().setContentsMargins(6, 6, 6, 6);
    command_->search().hide();
    command_->list().setFocusPolicy(Qt::NoFocus);
    command_->list().setFixedHeight(156);
    command_->setFixedHeight(164);
    content().addWidget(command_);
    description_->setTextFormat(Qt::PlainText);
    description_->setWordWrap(true);
    description_->setMaximumHeight(fontMetrics().lineSpacing() * 3);
    content().addWidget(description_);
    content().addWidget(new QLabel(tr("↵ / Tab  Insert     Esc  Keep typing"), this));
    connect(command_, &Command::triggered, this, &CompletionPicker::acceptCurrent);
    connect(&command_->list(), &QListWidget::currentRowChanged, this, &CompletionPicker::updateDescription);
    connect(&command_->list(), &QListWidget::itemEntered, this, [this](QListWidgetItem* item) {
        if (item->flags().testFlag(Qt::ItemIsEnabled)) command_->list().setCurrentItem(item);
    });
}
MentionPicker::MentionPicker(QWidget* parent) : CompletionPicker('@', parent) { setAccessibleName(tr("Mentions")); }
SkillPicker::SkillPicker(QWidget* parent) : CompletionPicker('/', parent) { setAccessibleName(tr("Skills")); }
void CompletionPicker::attach(QPlainTextEdit& editor) {
    detach();
    editor_ = &editor;
    editor.installEventFilter(this);
    connect(&editor, &QPlainTextEdit::cursorPositionChanged, this, &CompletionPicker::followCursor);
    connect(&editor, &QPlainTextEdit::selectionChanged, this, &CompletionPicker::followCursor);
    connect(&editor, &QPlainTextEdit::textChanged, this, &CompletionPicker::followCursor);
    followCursor();
}
void CompletionPicker::detach() {
    hide();
    if (editor_) {
        editor_->removeEventFilter(this);
        disconnect(editor_, nullptr, this, nullptr);
    }
    editor_.clear();
    query_.clear();
    dismissedAt_ = tokenStart_ = -1;
}
void CompletionPicker::setEntries(const QList<CompletionEntry>& entries) {
    entries_ = entries;
    if (tokenStart_ >= 0) rebuild();
}
void CompletionPicker::followCursor() {
    if (!editor_ || !editor_->isVisible() || !editor_->hasFocus() || editor_->isReadOnly()) {
        hide();
        return;
    }
    const auto cursor = editor_->textCursor();
    const auto before = cursor.block().text().left(cursor.positionInBlock());
    int start = static_cast<int>(before.size());
    while (start > 0 && !before.at(start - 1).isSpace()) --start;
    const int position = cursor.block().position() + start;
    const auto token = before.mid(start);
    if (cursor.hasSelection() || !token.startsWith(prefix_) || token.indexOf(prefix_, 1) >= 0) {
        tokenStart_ = dismissedAt_ = -1;
        query_.clear();
        hide();
        return;
    }
    if (dismissedAt_ == position) return;
    const auto term = token.mid(1);
    if (tokenStart_ == position && query_ == term && isVisible()) return;
    dismissedAt_ = -1;
    tokenStart_ = position;
    query_ = term;
    rebuild();
    if (!isVisible()) showFor(*editor_, Side::Top);
    emit queryChanged(query_);
}
void CompletionPicker::rebuild() {
    QList<CommandEntry> rows;
    for (int i = 0; i < entries_.size() && rows.size() < rowLimit; ++i) {
        const auto& entry = entries_.at(i);
        if (entry.label.contains(query_, Qt::CaseInsensitive) || entry.id.contains(query_, Qt::CaseInsensitive) ||
            entry.metadata.contains(query_, Qt::CaseInsensitive) || entry.insertion.contains(query_, Qt::CaseInsensitive))
            rows.append({entry.label, i, entry.group, {}, entry.metadata});
    }
    command_->setEmptyText(prefix_ == '@' ? tr("No matching mentions") : tr("No matching skills"));
    command_->setItems(rows);
    updateDescription();
}
int CompletionPicker::currentIndex() const {
    auto* item = command_->list().currentItem();
    if (!item || !item->flags().testFlag(Qt::ItemIsEnabled)) return -1;
    const int index = item->data(Qt::UserRole).toInt();
    return index < entries_.size() ? index : -1;
}
QString CompletionPicker::currentId() const {
    const auto index = currentIndex();
    return index < 0 ? QString{} : entries_.at(index).id;
}
void CompletionPicker::updateDescription() {
    const auto index = currentIndex();
    description_->setText(index < 0 ? QString{} : entries_.at(index).description);
    description_->setVisible(!description_->text().isEmpty());
}
void CompletionPicker::dismiss() {
    dismissedAt_ = tokenStart_;
    tokenStart_ = -1;
    hide();
}
void CompletionPicker::acceptCurrent() {
    const int index = currentIndex();
    if (!editor_ || editor_->isReadOnly() || index < 0 || tokenStart_ < 0) return;
    const auto entry = entries_.at(index);
    auto cursor = editor_->textCursor();
    if (cursor.hasSelection() || cursor.position() != tokenStart_ + query_.size() + 1) return;
    cursor.setPosition(tokenStart_, QTextCursor::KeepAnchor);
    if (cursor.selectedText() != prefix_ + query_) return;
    dismiss();
    cursor.beginEditBlock();
    if (entry.replacement.isNull()) {
        const auto original = cursor.charFormat();
        auto format = original;
        format.setBackground(editor_->palette().alternateBase());
        format.setForeground(editor_->palette().link());
        cursor.insertText(prefix_ + (entry.insertion.isEmpty() ? entry.label : entry.insertion), format);
        cursor.insertText(QStringLiteral(" "), original);
    } else if (entry.replacement.isEmpty()) {
        cursor.removeSelectedText();
    } else {
        cursor.insertText(entry.replacement);
    }
    cursor.endEditBlock();
    editor_->setTextCursor(cursor);
    emit picked(entry.id);
}
bool CompletionPicker::eventFilter(QObject* object, QEvent* event) {
    if (object == editor_) {
        if (event->type() == QEvent::FocusOut || event->type() == QEvent::Hide) hide();
        if (isVisible() && event->type() == QEvent::ShortcutOverride &&
            static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
            event->accept(); // Dismiss autocomplete before a parent window's Escape shortcut.
            return true;
        }
        if (isVisible() && event->type() == QEvent::KeyPress) {
            auto* key = static_cast<QKeyEvent*>(event);
            if (key->key() == Qt::Key_Escape) { dismiss(); return true; }
            if (key->modifiers() == Qt::NoModifier) {
                if (key->key() == Qt::Key_Up || key->key() == Qt::Key_Down) {
                    QApplication::sendEvent(&command_->list(), key);
                    return true;
                }
                if (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
                    if (currentIndex() >= 0) acceptCurrent(); else dismiss();
                    return true;
                }
            }
        }
    }
    return Popover::eventFilter(object, event);
}

} // namespace shadcn
