// SPDX-License-Identifier: MIT
#include <shadcn/werk_search.hpp>
#include <shadcn/werk_icons.hpp>

#include <QAbstractTextDocumentLayout>
#include <QFontDatabase>
#include <QShortcut>
#include <QTextDocument>
#include <QTextEdit>
#include <QtMath>

namespace gallery {
using namespace shadcn;
namespace {

QLabel* filePreview(QWidget* parent) {
    auto* file = new QLabel(parent);
    file->setTextFormat(Qt::PlainText);
    file->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    file->setWordWrap(true);
    file->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font.setPixelSize(13);
    file->setFont(font);
    file->setBackgroundRole(QPalette::AlternateBase);
    file->setAutoFillBackground(true);
    file->setMargin(10);
    file->hide();
    return file;
}

void findInPage(Card* card) {
    auto* bar = new FindBar(card);
    auto* reopen = new Button(QObject::tr("Find in page"), card);
    reopen->setVariant(Variant::Ghost);
    reopen->setButtonSize(ButtonSize::Sm);
    reopen->setIcon(werkIcon("search"));
    reopen->hide();
    auto* paper = new QTextEdit(card);
    paper->setReadOnly(true);
    paper->setAccessibleName(QObject::tr("Page"));
    paper->setFrameShape(QFrame::NoFrame);
    paper->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    paper->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    paper->viewport()->setAutoFillBackground(false);
    auto* document = paper->document();
    document->setDocumentMargin(0);
    document->setDefaultStyleSheet(QStringLiteral(
        "h3, p { margin: 0 0 12px; line-height: 145%; } h3 { font-size: 15px; } p { font-size: 13px; }"));
    document->setHtml(QStringLiteral(
        "<h3>Field guide</h3><p>Follow the path along the ridge. The northern path returns to camp.</p>"
        "<h3>Path conditions</h3><p>The lower path is closed after rain. Take the stairs down to the river instead.</p>"));
    const auto fit = [paper](const QSizeF& size) { paper->setFixedHeight(qCeil(size.height()) + 12); };
    QObject::connect(document->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, paper, fit);
    fit(document->size());
    card->content().addWidget(bar);
    card->content().addWidget(reopen);
    card->content().addWidget(paper);
    bar->attach(*paper);
    bar->search().setText("path");
    QObject::connect(bar, &FindBar::dismissed, reopen, [reopen] {
        reopen->show();
        reopen->setFocus();
    });
    auto* shortcut = new QShortcut(QKeySequence::Find, card);
    shortcut->setContext(Qt::WidgetWithChildrenShortcut);
    QObject::connect(shortcut, &QShortcut::activated, reopen, &Button::click);
    QObject::connect(reopen, &Button::clicked, bar, &FindBar::open);
    QObject::connect(reopen, &Button::clicked, reopen, &Button::hide);
}

QWidget* quickOpen(QWidget* parent, const QMap<QString, QString>& files, const QStringList& paths) {
    auto* picker = new QuickOpen(parent);
    picker->setFiles(paths);
    const QStringList recent{"README.md", "docs/guide.md", "src/reader.cpp"};
    picker->setRecentFiles(recent);
    picker->setWorkspaces({{"Widgets"}, {"Examples"}, {"Documentation"}});
    picker->setBranches({{"main"}, {"fix-layout"}, {"feature/reader"}});
    auto* output = new QLabel(QObject::tr("↑ ↓ Navigate · Enter open · Esc back"), picker);
    output->setTextFormat(Qt::PlainText);
    output->setWordWrap(true);
    output->setForegroundRole(QPalette::PlaceholderText);
    auto font = output->font();
    font.setPixelSize(12);
    output->setFont(font);
    output->setMinimumHeight(18);
    auto* viewer = filePreview(picker);
    picker->layout()->addWidget(output);
    picker->layout()->addWidget(viewer);
    QObject::connect(picker, &QuickOpen::fileRequested, viewer, [=, history = recent](const QString& path) mutable {
        output->setText(path);
        viewer->setText(files.value(path));
        viewer->show();
        history.removeAll(path);
        history.append(path);
        picker->setRecentFiles(history);
    });
    QObject::connect(picker, &QuickOpen::branchRequested, output, [output](const QVariant& id) {
        output->setText(QObject::tr("Switch branch: %1").arg(id.toString()));
    });
    QObject::connect(picker, &QuickOpen::workspaceRequested, output, [output](const QVariant& id) {
        output->setText(QObject::tr("Switch workspace: %1").arg(id.toString()));
    });
    return picker;
}
} // namespace

QWidget* werkSearch(const QString& name, QWidget* parent) {
    const QMap<QString, QString> files{
        {"src/reader.cpp", "auto* title = new Label(heading, host);\nlayout->addWidget(title);"},
        {"src/page.cpp", "page.setTitle(name);\npage.setTitleVisible(true);"},
        {"include/page.hpp", "class Page : public QWidget {\n    void setTitle(const QString& text);\n};"},
        {"docs/guide.md", "Each story has a title.\nLabels describe the inputs."},
        {"README.md", "Build the reader with CMake.\nSee docs/guide.md."}
    };
    const QStringList paths{"src/reader.cpp", "src/page.cpp", "include/page.hpp", "docs/guide.md", "README.md"};
    if (name == "werk-quick-open") return quickOpen(parent, files, paths);

    auto* card = new Card(parent);
    card->layout()->setContentsMargins(15, 15, 15, 15);
    card->content().setContentsMargins(0, 0, 0, 0);
    card->content().setSpacing(12);
    if (name == "werk-find") {
        findInPage(card);
    } else {
        auto* search = new ContentSearch(card);
        search->setOrderedDocuments(files, paths);
        search->setQuery({"title"});
        search->searchNow();
        auto* viewer = filePreview(card);
        card->content().addWidget(search);
        card->content().addWidget(viewer);
        QObject::connect(search, &ContentSearch::openRequested, viewer, [=](const QString& path, int line, int column) {
            viewer->setText(QStringLiteral("%1:%2:%3\n").arg(path).arg(line).arg(column) + files.value(path));
            viewer->show();
        });
        QObject::connect(search->results().model(), &QAbstractItemModel::modelReset, viewer, &QLabel::hide);
        QObject::connect(search, &ContentSearch::dismissed, &search->search(), &Input::clear);
    }
    return card;
}
} // namespace gallery
