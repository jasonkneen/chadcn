// SPDX-License-Identifier: MIT
#include <shadcn/werk_files.hpp>
#include <shadcn/werk_icons.hpp>

#include <QApplication>
#include <QButtonGroup>
#include <QFileDialog>
#include <QFileInfo>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QTimer>
#include <algorithm>

namespace gallery {
namespace {
using namespace shadcn;

QColor ink(Role role) {
    const auto* style = qobject_cast<const Style*>(qApp->style());
    const auto c = (style ? style->theme() : Theme::neutral()).color(role);
    return QColor::fromRgbF(float(c.r), float(c.g), float(c.b), float(c.a));
}

QLabel* note(QWidget* owner, const QString& message) {
    auto* label = new QLabel(owner);
    label->setTextFormat(Qt::PlainText);
    label->setText(message);
    label->setForegroundRole(QPalette::PlaceholderText);
    label->setWordWrap(true);
    return label;
}

QImage landscape() {
    QImage image(840, 420, QImage::Format_ARGB32_Premultiplied);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient sky(0, 0, 0, 320);
    sky.setColorAt(0, QColor(0x67, 0x7f, 0xc4));
    sky.setColorAt(.52, QColor(0xe8, 0xab, 0xc0));
    sky.setColorAt(1, QColor(0xff, 0xe4, 0xa9));
    p.fillRect(image.rect(), sky);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0xff, 0xf2, 0xcf));
    p.drawEllipse(QPoint(590, 125), 54, 54);
    const QColor layers[]{QColor(0xa0, 0x7b, 0xa0), QColor(0x58, 0x58, 0x85), QColor(0x26, 0x34, 0x51)};
    for (int layer = 0; layer < 3; ++layer) {
        const int y = 189 + 62 * layer;
        QPainterPath hills;
        hills.moveTo(0, y);
        hills.cubicTo(180, y - 130, 335, y + 168, 510, y + 58);
        hills.cubicTo(630, y - 5, 755, y - 112, 840, y - 8);
        hills.lineTo(840, 420);
        hills.lineTo(0, 420);
        hills.closeSubpath();
        p.fillPath(hills, layers[layer]);
    }
    return image;
}

// Match the web stage's container queries, including the shared editor height.
constexpr int stackBelow = 2 * 238 + 8;
int editorFrameHeight(int width) { return 2 + 38 + std::clamp(qRound(width * .25), 142, 205) + 37; }

class FileDemo : public QWidget {
public:
    explicit FileDemo(QWidget* parent) : QWidget(parent) {
        auto f = font();
        f.setPixelSize(12);
        setFont(f);
        status = note(this, {});
    }
    bool hasHeightForWidth() const override { return true; }
    QSize sizeHint() const override { return {812, heightForWidth(812)}; }
    int heightForWidth(int w) const override {
        const int lines = std::max(1, qRound(double(status->heightForWidth(w)) / status->fontMetrics().lineSpacing()));
        return bodyHeight(w) + 12 + qRound(lines * 12 * 1.45);
    }
protected:
    virtual int bodyHeight(int w) const = 0;
    virtual void layoutBody(int w) = 0;
    void resizeEvent(QResizeEvent*) override { arrange(); }
    void arrange() {
        layoutBody(width());
        const auto y = bodyHeight(width()) + 12;
        status->setGeometry(0, y, width(), std::max(0, height() - y));
    }
    void relayout() {
        arrange();
        updateGeometry();
        if (parentWidget()) QCoreApplication::postEvent(parentWidget(), new QEvent(QEvent::LayoutRequest));
    }
    QLabel* status;
};

class Segments final : public QWidget {
public:
    explicit Segments(QWidget* owner) : QWidget(owner) {
        setFixedSize(108, 30);
        setAccessibleName(tr("Pane layout"));
        auto* group = new QButtonGroup(this);
        single = new QPushButton(tr("Single"), this);
        split = new QPushButton(tr("Split"), this);
        single->setGeometry(3, 3, 56, 24);
        split->setGeometry(59, 3, 46, 24);
        for (auto* option : {single, split}) {
            option->setCheckable(true);
            group->addButton(option);
        }
        split->setChecked(true);
        refresh();
    }
    QPushButton *single, *split;
protected:
    void changeEvent(QEvent* event) override {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::PaletteChange) refresh();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(ink(Role::Muted));
        p.drawRoundedRect(rect(), 10, 10);
    }
private:
    void refresh() {
        const auto sheet = QStringLiteral("QPushButton{background:transparent;color:%1;border:0;border-radius:7px;"
                                          "font-size:12px;font-weight:500} QPushButton:checked{background:%2;color:%3}"
                                          "QPushButton:hover{color:%3} QPushButton:focus{border:1px solid %4}")
            .arg(ink(Role::MutedForeground).name(), ink(Role::Background).name(),
                 ink(Role::Foreground).name(), ink(Role::Ring).name());
        for (auto* option : {single, split}) if (option->styleSheet() != sheet) option->setStyleSheet(sheet);
    }
};

class PaneDemo final : public FileDemo {
public:
    explicit PaneDemo(QWidget* parent) : FileDemo(parent) {
        path->setAncestors({"Studio"});
        path->setThread("guide", "Release notes");
        panes->setStackBelow(stackBelow);
        status->setText("Drag tabs to reorder or move them. In a single pane, drop at an edge to split.");
        connect(mode->single, &QPushButton::clicked, this, [this] {
            const auto ids = panes->paneIds();
            const auto keep = panes->strip(ids.first())->currentId();
            for (auto i = ids.size() - 1; i > 0; --i) panes->closePane(ids.at(i));
            panes->setCurrentId(keep);
        });
        connect(mode->split, &QPushButton::clicked, this, [this] {
            if (panes->paneIds().size() > 1) return;
            const auto first = panes->activePane();
            auto* tabs = panes->strip(first);
            if (tabs->count() == 0) newNote(first);
            if (tabs->count() == 1) newNote(first);
            (void)panes->splitTab(tabs->tabIds().last(), first, Qt::RightEdge);
        });
        connect(panes, &PaneManager::paneAdded, this, [this](const QString& id) {
            setupPane(id);
            mode->split->setChecked(true);
            relayout();
        });
        connect(panes, &PaneManager::paneClosed, this, [this] {
            if (panes->paneIds().size() == 1) mode->single->setChecked(true);
            relayout();
        });
        connect(panes, &PaneManager::newTabRequested, this, [this](const QString& pane, const QString& action) {
            if (action != "art") return newNote(pane);
            if (panes->page("art")) {
                panes->moveTab("art", pane);
                panes->setCurrentId("art");
            } else {
                auto* image = new ImageViewer;
                image->setImage("Hills.png", landscape());
                panes->addTab({"art", "Hills.png"}, image, pane);
            }
        });
        connect(panes, &PaneManager::tabCloseRequested, this, [this](const QString& id) {
            if (panes->strip(panes->paneOf(id))->tab(id).dirty) {
                panes->setCurrentId(id);
                status->setText("Save or revert " + id + " before closing.");
            } else panes->closeTab(id);
        });
        connect(path, &TabPath::ancestorActivated, this, [this] { openPlan(); });
        connect(path, &TabPath::conversationRequested, this, [this] { openPlan(); });
        connect(path, &TabPath::renameRequested, this, [this](const QString& id, const QString& title) {
            path->setThread(id, title);
        });
        connect(path, &TabPath::actionRequested, this, [this](const QString& id, const QString& action) {
            if (action == "archive" || action == "restore") path->setThread(id, path->title(), action == "archive");
            status->setText("Thread action: " + action);
        });
        const auto first = panes->activePane();
        setupPane(first);
        openPlan();
        open(first, "README.md", "# Studio\n\nEdit here, then save.\nUse + to create a tab.");
        open(first, "Tasks.txt", "01  Review\n02  Publish\n03  Celebrate");
        (void)panes->splitTab("Tasks.txt", first, Qt::RightEdge);
        panes->setCurrentId("Plan.md");
    }
private:
    static int barHeight(int w) { return w < 334 ? 62 : 30; }
    int bodyHeight(int w) const override {
        const int rows = w < stackBelow && panes->paneIds().size() > 1 ? 2 : 1;
        return barHeight(w) + 12 + rows * editorFrameHeight(w) + (rows - 1) * 8;
    }
    void layoutBody(int w) override {
        const bool wrap = w < 334;
        path->setGeometry(0, wrap ? 0 : 3, wrap ? w : w - 116, 24);
        mode->move(wrap ? 0 : w - 108, wrap ? 32 : 0);
        const int y = barHeight(w) + 12;
        panes->setGeometry(0, y, w, bodyHeight(w) - y);
    }
    void setupPane(const QString& id) {
        auto& menu = panes->strip(id)->newTabMenu();
        menu.setSplitEnabled(false);
        menu.setChoices({{"new", "New note"}, {"art", "Open illustration"}});
    }
    void openPlan() {
        if (panes->page("Plan.md")) panes->setCurrentId("Plan.md");
        else open(panes->activePane(), "Plan.md", "# June release\n\n- Review the guide\n- Ship examples");
    }
    void newNote(const QString& pane) { open(pane, QString("Note %1.md").arg(++serial), {}); }
    void open(const QString& pane, const QString& id, const QString& text) {
        auto* file = new FileViewer;
        file->setFont(font());
        file->setHeaderVisible(false);
        file->setText(id, text, true);
        if (!panes->addTab({id, id}, file, pane)) { delete file; return; }
        connect(file, &FileViewer::dirtyChanged, this, [this, id](bool dirty) {
            if (auto* tabs = panes->strip(panes->paneOf(id))) tabs->setDirty(id, dirty);
        });
        connect(file, &FileViewer::saveRequested, this, [this, file](const QString& name, const QString& saved) {
            file->editor().markSaved(saved);
            status->setText("Saved in memory: " + name);
        });
    }
    TabPath* path = new TabPath(this);
    Segments* mode = new Segments(this);
    PaneManager* panes = new PaneManager(this);
    int serial = 0;
};

class FileFrame final : public QWidget {
public:
    explicit FileFrame(QWidget* parent) : QWidget(parent) {}
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(ink(Role::Card));
        p.setPen(ink(Role::Border));
        p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 10, 10);
    }
};

class Explorer final : public FileDemo {
public:
    explicit Explorer(QWidget* parent) : FileDemo(parent) {
        auto* title = new QLabel("Project", treeHeader);
        auto* add = new Button({}, treeHeader);
        add->setButtonSize(ButtonSize::IconXs);
        add->setAccessibleName("New file");
        add->setIcon(werkIcon("plus"));
        add->setIconSize({14, 14});
        add->setVariant(Variant::Ghost);
        auto* row = new QHBoxLayout(treeHeader);
        row->setContentsMargins(12, 5, 6, 6);
        row->addWidget(title, 1);
        row->addWidget(add);
        treeHeader->setBackgroundRole(QPalette::Button);
        treeHeader->setAutoFillBackground(true);
        tree->setFont(font());
        auto treePalette = tree->palette();
        treePalette.setColor(QPalette::Highlight, ink(Role::Secondary));
        treePalette.setColor(QPalette::HighlightedText, ink(Role::SecondaryForeground));
        tree->setPalette(treePalette);
        drop->setPrompt({});
        drop->setAccessibleName("Drop a project or local file");
        auto* glyph = new FileThemeIcon(drop);
        glyph->setFile("file.md");
        glyph->setIconSize(14);
        auto* text = new QVBoxLayout;
        text->setSpacing(0);
        auto* prompt = new QLabel("Drop a project or local file", drop);
        auto promptFont = font();
        promptFont.setWeight(QFont::DemiBold);
        prompt->setFont(promptFont);
        text->addWidget(prompt);
        text->addWidget(note(drop, "TXT, MD, CPP, HPP · PNG"));
        auto* choose = new Button("Choose file", drop);
        auto* sample = new Button("Sample", drop);
        choose->setButtonSize(ButtonSize::Xs);
        sample->setButtonSize(ButtonSize::Xs);
        choose->setVariant(Variant::Outline);
        sample->setVariant(Variant::Ghost);
        auto* actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addWidget(choose);
        actions->addWidget(sample);
        dropGrid->setContentsMargins(13, 13, 13, 13);
        dropGrid->setSpacing(8);
        dropGrid->addWidget(glyph, 0, 0);
        dropGrid->addLayout(text, 0, 1);
        dropGrid->setColumnStretch(1, 1);
        dropGrid->addLayout(actions, 0, 2);
        dropActions = actions;
        connect(sample, &Button::clicked, this, [this] { showFile("assets/Hills.png"); });
        connect(choose, &Button::clicked, drop, &FileDropZone::browseRequested);
        connect(drop, &FileDropZone::browseRequested, this, [this] {
            const QPointer<Explorer> guard(this);
            QFileDialog::getOpenFileContent("Text or PNG (*.txt *.md *.cpp *.hpp *.png)", [guard](const QString& name, const QByteArray& bytes) {
                if (!guard || name.isEmpty()) return;
                if (bytes.size() > 1024 * 1024) { guard->status->setText("Choose a file under 1 MB."); return; }
                const auto base = QFileInfo(name).fileName();
                if (base.endsWith(".png", Qt::CaseInsensitive)) {
                    if (guard->viewer->editor().isDirty()) { guard->status->setText("Save or revert your draft first."); return; }
                    const auto image = QImage::fromData(bytes, "PNG");
                    if (!image.isNull()) guard->viewer->setImage(base, image);
                } else if (bytes.isValidUtf8()) guard->putFile(base, QString::fromUtf8(bytes));
            });
        });
        connect(add, &Button::clicked, this, [this] { putFile(QString("Note %1.md").arg(++serial), {}); });
        connect(tree, &ProjectTree::fileActivated, this, &Explorer::showFile);
        connect(tree, &ProjectTree::actionRequested, this, [this](const QString& action, const QString& path) {
            status->setText(action + ": " + path);
        });
        connect(tree, &ProjectTree::moveRequested, this, [this](const QString& from, const QString& to) {
            status->setText("Move requested: " + from + " → " + (to.isEmpty() ? "/" : to));
        });
        connect(viewer, &FileViewer::reloadRequested, this, &Explorer::showFile);
        connect(viewer, &FileViewer::saveRequested, this, [this](const QString& path, const QString& text) {
            samples.insert(path, text);
            viewer->editor().markSaved(text);
            status->setText("Saved in memory: " + path);
        });
        connect(&viewer->fileLink(), &FileLink::openRequested, this, &Explorer::showFile);
        connect(&viewer->fileLink(), &FileLink::actionRequested, this, [this](const QString& action, const QString& path) {
            status->setText(action + ": " + path);
        });
        connect(drop, &FileDropZone::projectFileDropped, this, &Explorer::showFile);
        connect(drop, &FileDropZone::filesDropped, this, [this](const QStringList& paths) {
            status->setText(QString("Received %1 paths; files were not read.").arg(paths.size()));
        });
        tree->setEntries(entries);
        tree->expandAll();
        showFile("src/main.cpp");
        status->setText("Edit and save in memory. Drag files onto folders to move them. Nothing is uploaded.");
    }
private:
    int projectHeight(int w) const { return editorFrameHeight(w) + (w < 450 ? 211 : 0); }
    int bodyHeight(int w) const override { return projectHeight(w) + 12 + (w < 410 ? 93 : 61); }
    void layoutBody(int w) override {
        const bool stacked = w < 450;
        const int treeWidth = stacked ? w - 2 : std::clamp(qRound(w * .29), 145, 210);
        const int left = stacked ? 1 : treeWidth + 1;
        const int top = stacked ? 212 : 1;
        project->setGeometry(0, 0, w, projectHeight(w));
        treeHeader->setGeometry(1, 1, treeWidth, 38);
        tree->setGeometry(6, 44, treeWidth - 10, stacked ? 162 : project->height() - 50);
        viewer->setGeometry(left, top, w - left - 1, project->height() - top - 1);
        if (narrowDrop != (w < 410)) {
            narrowDrop = !narrowDrop;
            dropGrid->removeItem(dropActions);
            dropGrid->addLayout(dropActions, narrowDrop ? 1 : 0, narrowDrop ? 0 : 2, 1, narrowDrop ? 2 : 1, Qt::AlignLeft);
        }
        drop->setGeometry(0, project->height() + 12, w, narrowDrop ? 93 : 61);
    }
    void putFile(const QString& path, const QString& text) {
        if (viewer->editor().isDirty()) { status->setText("Save or revert your draft first."); return; }
        if (!samples.contains(path)) entries.append(ProjectTree::Entry{path});
        samples.insert(path, text);
        tree->setEntries(entries);
        showFile(path);
    }
    void showFile(const QString& path) {
        if (viewer->editor().isDirty()) {
            tree->reveal(viewer->path());
            status->setText("Save or revert your draft before switching files.");
            return;
        }
        if (!tree->reveal(path)) return;
        if (path.endsWith(".png")) viewer->setImage(path, landscape());
        else viewer->setText(path, samples.value(path), true);
        status->setText(path);
    }
    FileFrame* project = new FileFrame(this);
    QWidget* treeHeader = new QWidget(project);
    ProjectTree* tree = new ProjectTree(project);
    FileViewer* viewer = new FileViewer(project);
    FileDropZone* drop = new FileDropZone(this);
    QGridLayout* dropGrid = new QGridLayout(drop);
    QHBoxLayout* dropActions = nullptr;
    bool narrowDrop = false;
    int serial = 0;
    QList<ProjectTree::Entry> entries{{"src/main.cpp", false, ProjectTree::Status::Modified}, {"src/theme.hpp"},
                                     {"assets/Hills.png", false, ProjectTree::Status::Added}, {"README.md"}};
    QHash<QString, QString> samples{{"src/main.cpp", "#include \"theme.hpp\"\n\nint main() {\n    return 0;\n}\n"},
                                    {"src/theme.hpp", "#pragma once\n\nconstexpr auto ink = 42;"},
                                    {"README.md", "# Studio\n\nMake something small."}};
};

class ImageDemo final : public FileDemo {
public:
    explicit ImageDemo(QWidget* parent) : FileDemo(parent) {
        status->setText("Right-click the image or link for actions. Double-click to toggle actual size.");
        image->setImage("Hills.png", landscape());
        link->setVariant(Variant::Link);
        link->setButtonSize(ButtonSize::Xs);
        link->setIcon(werkIcon("globe"));
        link->setIconSize({14, 14});
        auto* menu = new LinkMenu(link);
        menu->setHref("https://example.test/gallery/hills");
        menu->attach(*link);
        connect(link, &Button::clicked, this, [this, menu] { menu->popup(link->mapToGlobal(link->rect().bottomLeft())); });
        connect(menu, &LinkMenu::openRequested, this, [this](const QString& url) { status->setText("Open: " + url); });
        connect(menu, &LinkMenu::externalOpenRequested, this, [this](const QString& url) { status->setText("External: " + url); });
        connect(menu, &LinkMenu::copyRequested, this, [this](const QString& url) { status->setText("Copy: " + url); });
        connect(menu, &LinkMenu::splitRequested, this, [this](const QString& url) { status->setText("Split: " + url); });
        connect(image, &ImageViewer::copyRequested, this, [this](const QImage& data) {
            status->setText(QString("Copy requested: %1 × %2").arg(data.width()).arg(data.height()));
        });
        connect(image, &ImageViewer::saveRequested, this, [this](const QString& file) { status->setText("Save requested: " + file); });
        sizeLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    }
private:
    int bodyHeight(int w) const override { return 40 + std::clamp(qRound(w * .46), 165, 340) + 12 + 24; }
    void layoutBody(int w) override {
        frame->setGeometry(0, 0, w, bodyHeight(w) - 36);
        image->setGeometry(frame->rect().adjusted(1, 1, -1, -1));
        link->setGeometry(0, frame->height() + 12, 136, 24);
        sizeLabel->setGeometry(136, frame->height() + 12, w - 136, 24);
    }
    FileFrame* frame = new FileFrame(this);
    ImageViewer* image = new ImageViewer(frame);
    Button* link = new Button("Image source", this);
    QLabel* sizeLabel = note(this, "840 × 420 · PNG");
};
} // namespace

QWidget* werkFiles(const QString& name, QWidget* parent) {
    if (name == "werk-panes") return new PaneDemo(parent);
    if (name == "werk-files") return new Explorer(parent);
    if (name == "werk-image-viewer") return new ImageDemo(parent);
    return nullptr;
}
} // namespace gallery
