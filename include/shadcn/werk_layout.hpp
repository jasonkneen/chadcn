// SPDX-License-Identifier: MIT
// Native layout and navigation primitives adapted from Werk's desktop and mobile shells.
#pragma once

#include <shadcn/overlays.hpp>
#include <shadcn/widgets.hpp>

#include <QAbstractButton>
#include <QIcon>
#include <QJsonObject>
#include <QTimer>
#include <QList>
#include <QScrollArea>
#include <QStringList>

namespace shadcn {

/// A presentation-only artifact. The host supplies the platform surface and
/// publishes snapshots. Hidden views retain only the latest snapshot.
class WebArtifact : public QWidget {
public:
    explicit WebArtifact(QWidget* parent = nullptr);
    void publish(QJsonObject snapshot);
protected:
    virtual void present(const QJsonObject& snapshot) = 0;
    virtual void suspend() = 0;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
private:
    QTimer frame_;
    QJsonObject snapshot_;
};

/// Consumer-owned identifiers, not display strings, identify destinations. A negative
/// count omits the badge. Attention is both a visual dot and its accessible explanation.
struct NavigationItem {
    QString id;
    QString label;
    QIcon icon = {};
    int count = -1;
    QString attention = {};
    QString caption = {};
    bool enabled = true;
};

/// Shared single-selection behaviour for the three strips. Changes to the items
/// retain the current id if possible. Empty and duplicate ids are ignored.
class NavigationStrip : public QFrame {
    Q_OBJECT
public:
    void setItems(const QList<NavigationItem>& items);
    void addItem(const NavigationItem& item);
    void removeItem(const QString& id);
    [[nodiscard]] const QList<NavigationItem>& items() const noexcept { return items_; }
    [[nodiscard]] QAbstractButton* button(const QString& id) const;
    [[nodiscard]] QString currentValue() const { return current_; }
    void setCurrentValue(const QString& id);
    void setCount(const QString& id, int count);
    void setAttention(const QString& id, const QString& text);
    void setItemEnabled(const QString& id, bool enabled);
signals:
    void currentChanged(const QString& id);
    /// User activation, including a second activation of the current destination.
    void activated(const QString& id);
protected:
    enum class Kind { Rail, Tabs, Bottom };
    class StripButton;
    NavigationStrip(Kind kind, QWidget* parent);
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent*) override;
    void showCaptions(bool visible, bool inlineLabels);
    void setNarrow(bool narrow);
    [[nodiscard]] QVBoxLayout& outer() { return *outer_; }
private:
    void refresh(int index);
    void select(const QString& id);
    Kind kind_;
    QVBoxLayout* outer_;
    QBoxLayout* strip_;
    QList<NavigationItem> items_;
    QList<StripButton*> buttons_;
    QString current_;
    bool captions_ = false;
    bool inlineLabels_ = false;
    bool narrow_ = false;
};

/// A scrollable workspace rail. The logo/header and account/footer stay put.
class AppRail : public NavigationStrip {
    Q_OBJECT
public:
    explicit AppRail(QWidget* parent = nullptr);
    [[nodiscard]] QVBoxLayout& header() { return *header_; }
    [[nodiscard]] QVBoxLayout& footer() { return *footer_; }
    void setLabelsVisible(bool visible);
    /// In compact shells, replace each monogram instead of adding a caption beneath it.
    void setInlineLabels(bool enabled);
    void setCompact(bool compact);
    [[nodiscard]] bool labelsVisible() const noexcept { return labelsVisible_; }
signals:
    void labelsVisibleChanged(bool visible);
protected:
    void contextMenuEvent(QContextMenuEvent* event) override;
private:
    QVBoxLayout* header_;
    QVBoxLayout* footer_;
    bool labelsVisible_ = false;
    bool inline_ = false;
};

/// Compact icon-only action. Its label is used for both the tooltip and accessible name.
class PanelAction : public Button {
    Q_OBJECT
public:
    PanelAction(const QString& label, const QIcon& icon, QWidget* parent = nullptr);
    void setLabel(const QString& label);
    void setAttention(const QString& text);
    [[nodiscard]] QString attention() const { return attention_; }
protected:
    void paintEvent(QPaintEvent*) override;
    QColor labelColour(const QColor& base) const override;
private:
    QString label_;
    QString attention_;
};

/// The title slot also accepts e.g. a branch picker in place of a text title.
class PanelHeader : public QFrame {
    Q_OBJECT
public:
    explicit PanelHeader(QWidget* parent = nullptr);
    void setCompact(bool enabled);
    void setTitle(const QString& title);
    void setCount(int count);
    [[nodiscard]] QHBoxLayout& titleSlot() { return *titleSlot_; }
    [[nodiscard]] QHBoxLayout& actions() { return *actions_; }
    PanelAction& addAction(const QString& label, const QIcon& icon);
    [[nodiscard]] QVBoxLayout& content() { return *content_; }
private:
    QLabel* title_;
    QLabel* count_;
    QHBoxLayout* titleSlot_;
    QHBoxLayout* actions_;
    QVBoxLayout* content_;
};

/// Segmented tabs with manual activation: arrows move focus, Space/Return select.
class PanelSubTabs : public NavigationStrip {
    Q_OBJECT
public:
    explicit PanelSubTabs(QWidget* parent = nullptr);
    void setCompact(bool compact) { setNarrow(compact); }
    /// Keep accessible names and tooltips. Tabs without icons retain a visible label.
    void setIconsOnly(bool enabled) { showCaptions(!enabled, false); }
    void addTab(const QString& id, const QString& label, int count = -1);
    /// Inline, non-interactive decoration between the label and count, e.g. a check.
    [[nodiscard]] QHBoxLayout* extra(const QString& id) const;
};

/// Display heading and description; optional Back link and trailing controls.
class PageHeader : public QWidget {
    Q_OBJECT
public:
    explicit PageHeader(QWidget* parent = nullptr);
    void setTitle(const QString& title);
    void setDescription(const QString& description);
    void setBackVisible(bool visible);
    [[nodiscard]] Button& backButton() { return *back_; }
    [[nodiscard]] QHBoxLayout& actions() { return *actions_; }
    [[nodiscard]] QVBoxLayout& content() { return *content_; }
signals:
    void backRequested();
protected:
    void changeEvent(QEvent* event) override;
private:
    Button* back_;
    QLabel* title_;
    QLabel* description_;
    QHBoxLayout* actions_;
    QVBoxLayout* content_;
};

/// End-aligned form actions with an optional status that wraps above them.
class PageActions : public QWidget {
    Q_OBJECT
public:
    explicit PageActions(QWidget* parent = nullptr);
    void setStatus(const QString& text);
    Button& addButton(const QString& label, Variant variant = Variant::Default);
    [[nodiscard]] QHBoxLayout& actions() { return *actions_; }
private:
    QLabel* status_;
    QHBoxLayout* actions_;
};

/// A labelled setting. addControl associates the first control with the label
/// and supplies an accessible name and description unless already provided.
class SettingsRow : public QWidget {
    Q_OBJECT
public:
    explicit SettingsRow(QWidget* parent = nullptr);
    void setTitle(const QString& title);
    void setDescription(const QString& description);
    void addControl(QWidget& control);
    [[nodiscard]] QHBoxLayout& leading() { return *leading_; }
    [[nodiscard]] QHBoxLayout& controls() { return *controls_; }
private:
    Label* title_;
    QLabel* description_;
    QHBoxLayout* leading_;
    QHBoxLayout* controls_;
    QPointer<QWidget> buddy_;
    bool namesBuddy_ = false;
    bool describesBuddy_ = false;
};

/// Soft card with full-width dividers between visible rows.
class SettingsCard : public QFrame {
    Q_OBJECT
public:
    explicit SettingsCard(QWidget* parent = nullptr);
    SettingsRow& addRow(const QString& title, const QString& description = {});
    [[nodiscard]] QVBoxLayout& content() { return *content_; }
protected:
    void paintEvent(QPaintEvent*) override;
    void changeEvent(QEvent*) override;
private:
    void syncSurface();
    QVBoxLayout* content_;
};

/// Heading, hint, optional count and actions over one or more cards.
class SettingsGroup : public QWidget {
    Q_OBJECT
public:
    enum class Placement { Above, Beside };
    explicit SettingsGroup(QWidget* parent = nullptr);
    void setTitle(const QString& title);
    void setHint(const QString& hint);
    void setCount(int count);
    [[nodiscard]] QHBoxLayout& actions() { return *actions_; }
    [[nodiscard]] QVBoxLayout& content() { return *content_; }
    SettingsCard& addCard();
protected:
    SettingsGroup(Placement placement, QWidget* parent);
    QLabel* hint_;
private:
    QLabel* title_;
    QLabel* count_;
    QHBoxLayout* actions_;
    QVBoxLayout* content_;
};

/// A divided settings section: a 220 px title rail on wide containers, stacked
/// on narrow ones. Actions stay above the content in either arrangement.
class SettingsSection : public SettingsGroup {
    Q_OBJECT
public:
    explicit SettingsSection(QWidget* parent = nullptr);
    SettingsSection(Placement placement, QWidget* parent = nullptr);
    void setHintToolTip(const QString& text);
};

/// A bounded browser-style history of opaque location keys. visit() records
/// arrivals; only stepping back/forward requests restoration from the consumer.
class NavigationHistory : public QObject {
    Q_OBJECT
public:
    explicit NavigationHistory(QObject* parent = nullptr);
    [[nodiscard]] bool canGoBack() const noexcept { return index_ > 0; }
    [[nodiscard]] bool canGoForward() const noexcept { return index_ + 1 < entries_.size(); }
    [[nodiscard]] QString currentValue() const { return entries_.value(index_); }
    [[nodiscard]] int count() const noexcept { return static_cast<int>(entries_.size()); }
public slots:
    void visit(const QString& location);
    /// Focus-only changes in a split view need not push a new step.
    void replaceCurrent(const QString& location);
    void back();
    void forward();
    void clear();
signals:
    void changed();
    void navigationRequested(const QString& location);
private:
    void step(int delta);
    QStringList entries_;
    int index_ = -1;
};

/// Window chrome with built-in history and slots for breadcrumbs, status and actions.
class WindowBar : public QFrame {
    Q_OBJECT
public:
    enum class PanelDock { End, Bottom };
    Q_ENUM(PanelDock)
    explicit WindowBar(QWidget* parent = nullptr);
    [[nodiscard]] NavigationHistory& history() { return *history_; }
    [[nodiscard]] QHBoxLayout& content() { return *content_; }
    [[nodiscard]] QHBoxLayout& actions() { return *actions_; }
    [[nodiscard]] PanelAction& backButton() { return *back_; }
    [[nodiscard]] PanelAction& forwardButton() { return *forward_; }
    [[nodiscard]] PanelAction& sidebarButton() { return *sidebar_; }
    [[nodiscard]] PanelAction& panelButton() { return *panel_; }
    void setCompact(bool compact);
    void setSidebarOpen(bool open);
    void setPanelOpen(bool open);
    [[nodiscard]] bool sidebarOpen() const { return sidebar_->isChecked(); }
    [[nodiscard]] bool panelOpen() const { return panel_->isChecked(); }
    void setPanelDock(PanelDock dock);
    void setPanelAttention(const QString& text);
    /// Opt in for frameless windows. Only unused bar space starts a system move.
    void setDraggable(bool enabled) { draggable_ = enabled; }
signals:
    void sidebarToggled(bool open);
    void panelToggled(bool open);
protected:
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* event) override;
private:
    void refreshActions();
    NavigationHistory* history_;
    PanelAction* sidebar_;
    PanelAction* back_;
    PanelAction* forward_;
    PanelAction* panel_;
    QHBoxLayout* content_;
    QHBoxLayout* actions_;
    PanelDock dock_ = PanelDock::End;
    QString attention_;
    bool draggable_ = false;
};

/// Compact machine/workspace picker. Attention on *other* entries remains visible
/// on the closed trigger. The consumer supplies the choices (e.g. Local / Cloud).
class WorkspaceSwitcher : public Button {
    Q_OBJECT
public:
    explicit WorkspaceSwitcher(QWidget* parent = nullptr);
    void setWorkspaces(const QList<NavigationItem>& items);
    [[nodiscard]] const QList<NavigationItem>& workspaces() const noexcept { return items_; }
    [[nodiscard]] QString currentValue() const { return current_; }
    void setCurrentValue(const QString& id);
    QSize sizeHint() const override;
signals:
    void currentChanged(const QString& id);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    void refresh();
    QList<NavigationItem> items_;
    QString current_;
    bool attention_ = false;
};

/// Equal-width mobile destinations with a selected pill, count badges and dots.
class MobileNavigation : public NavigationStrip {
    Q_OBJECT
public:
    explicit MobileNavigation(QWidget* parent = nullptr);
    void setBottomInset(int pixels);
};

/// A touch-sized primary button and a separate trailing action area. Secondary
/// buttons never activate the row. Title and description are always plain text.
class MobileListRow : public QFrame {
    Q_OBJECT
public:
    explicit MobileListRow(QWidget* parent = nullptr);
    void setTitle(const QString& title);
    void setDescription(const QString& description);
    void setIcon(const QIcon& icon);
    /// Place the workspace icon or its initial on a 32 px tile.
    void setTileVisible(bool visible);
    void setDetail(const QString& detail);
    void setAttention(const QString& text);
    void setDestructive(bool destructive);
    void setChevronVisible(bool visible);
    void setDividerVisible(bool visible);
    [[nodiscard]] QAbstractButton& button();
    [[nodiscard]] QHBoxLayout& actions() { return *actions_; }
    PanelAction& addAction(const QString& label, const QIcon& icon);
signals:
    void clicked();
protected:
    void paintEvent(QPaintEvent*) override;
private:
    class RowButton;
    RowButton* button_;
    QHBoxLayout* actions_;
    bool divider_ = true;
};

/// Modal, swipe-dismissible bottom sheet. The scrollable body accepts arbitrary
/// widgets as well as action rows. Header, footer and dismissal come from Drawer.
class MobileActionSheet : public Drawer {
    Q_OBJECT
public:
    explicit MobileActionSheet(QWidget* parent = nullptr);
    void setTall(bool tall);
    [[nodiscard]] bool isTall() const noexcept { return tall_; }
    [[nodiscard]] QVBoxLayout& body() { return *body_; }
    MobileListRow& addAction(const QString& id, const QString& label,
                             const QIcon& icon = {}, const QString& description = {},
                             bool destructive = false);
    void setCloseOnAction(bool close) { closeOnAction_ = close; }
signals:
    void triggered(const QString& id);
protected:
    QRect panelGeometry() const override;
private:
    QVBoxLayout* body_;
    bool tall_ = false;
    bool closeOnAction_ = true;
};

/// Full-width mobile workspace picker with optional filters, an empty state,
/// per-workspace quick action and an Add workspace affordance.
class MobileWorkspaceSwitcher : public QWidget {
    Q_OBJECT
public:
    explicit MobileWorkspaceSwitcher(QWidget* parent = nullptr);
    void setWorkspaces(const QList<NavigationItem>& items);
    [[nodiscard]] const QList<NavigationItem>& workspaces() const noexcept { return items_; }
    [[nodiscard]] QString currentValue() const { return current_; }
    void setCurrentValue(const QString& id);
    [[nodiscard]] QHBoxLayout& filters() { return *filters_; }
    [[nodiscard]] MobileListRow* row(const QString& id) const;
    [[nodiscard]] Button& addButton() { return *add_; }
signals:
    void currentChanged(const QString& id);
    void activated(const QString& id);
    void newThreadRequested(const QString& id);
    void addRequested();
private:
    QHBoxLayout* filters_;
    QLabel* heading_;
    QVBoxLayout* list_;
    QScrollArea* scroll_;
    Button* add_;
    QList<NavigationItem> items_;
    QList<MobileListRow*> rows_;
    QString current_;
};

} // namespace shadcn
