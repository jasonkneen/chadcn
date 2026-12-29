// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/controls.hpp>

#include <QKeySequence>
#include <QUrl>
#include <memory>

namespace shadcn {

class Tooltip;
namespace detail {
class ChoicePopup;
}

enum class StatusTone { Idle, Good, Warn, Bad, Info };

/// Ringed connection indicator. Pulse runs only while visible with motion enabled.
class StatusDot : public QWidget {
    Q_OBJECT
    Q_PROPERTY(bool pulse READ pulse WRITE setPulse)
public:
    explicit StatusDot(QWidget* parent = nullptr);
    explicit StatusDot(StatusTone tone, QWidget* parent = nullptr);
    [[nodiscard]] StatusTone tone() const noexcept { return tone_; }
    void setTone(StatusTone tone);
    [[nodiscard]] bool pulse() const noexcept { return pulse_; }
    void setPulse(bool enabled);
    QSize sizeHint() const override;
protected:
    void paintEvent(QPaintEvent*) override;
    bool event(QEvent*) override;
private:
    void updatePulse();
    StatusTone tone_ = StatusTone::Idle;
    bool pulse_ = false;
    QVariantAnimation* animation_;
};

/// A clipboard action with transient success feedback. The payload is not the button label.
class CopyButton : public Button {
    Q_OBJECT
    Q_PROPERTY(QString copyText READ copyText WRITE setCopyText)
    Q_PROPERTY(bool copied READ isCopied NOTIFY copiedChanged)
public:
    explicit CopyButton(QWidget* parent = nullptr);
    explicit CopyButton(const QString& text, QWidget* parent = nullptr);
    void setCopyText(const QString& text);
    [[nodiscard]] QString copyText() const { return text_; }
    void setLabel(const QString& label);
    [[nodiscard]] bool isCopied() const noexcept { return reset_.isActive(); }
public slots:
    void copy();
signals:
    void copied();
    void copiedChanged(bool copied);
protected:
    QColor labelColour(const QColor& base) const override;
private:
    void resetFeedback();
    QString text_;
    QString label_;
    Tooltip* tip_;
    QTimer reset_;
};

/// Supporting text available on hover, focus and activation (including touch).
class InfoHint : public Button {
    Q_OBJECT
    Q_PROPERTY(QString hint READ hint WRITE setHint)
public:
    explicit InfoHint(QWidget* parent = nullptr);
    explicit InfoHint(const QString& hint, QWidget* parent = nullptr);
    void setHint(const QString& hint);
    [[nodiscard]] QString hint() const { return accessibleDescription(); }
    void setLabel(const QString& label);
private:
    Tooltip* tip_;
};

/// Short LTR link label. Activation is a request; the host decides which URLs to open.
class LinkChip : public Button {
    Q_OBJECT
    Q_PROPERTY(QUrl url READ url WRITE setUrl)
    Q_PROPERTY(QString title READ title WRITE setTitle)
public:
    explicit LinkChip(QWidget* parent = nullptr);
    explicit LinkChip(const QUrl& url, QWidget* parent = nullptr);
    LinkChip(const QUrl& url, const QString& title, QWidget* parent = nullptr);
    void setUrl(const QUrl& url);
    [[nodiscard]] QUrl url() const { return url_; }
    void setTitle(const QString& title);
    [[nodiscard]] QString title() const { return title_; }
    [[nodiscard]] static QString linkLabel(const QUrl& url, const QString& title = {});
signals:
    void activated(const QUrl& url);
protected:
    void keyPressEvent(QKeyEvent*) override;
private:
    void refresh();
    QUrl url_;
    QString title_;
    Tooltip* tip_;
};

/// Compact USD amount. Connect clicked() to request a breakdown.
class CostTag : public Button {
    Q_OBJECT
    Q_PROPERTY(double usd READ usd WRITE setUsd)
    Q_PROPERTY(bool subscription READ subscription WRITE setSubscription)
    Q_PROPERTY(QString hint READ hint WRITE setHint)
public:
    explicit CostTag(QWidget* parent = nullptr);
    explicit CostTag(double usd, QWidget* parent = nullptr);
    [[nodiscard]] static QString formatUsd(double usd);
    void setUsd(double usd);
    [[nodiscard]] double usd() const noexcept { return usd_; }
    void setSubscription(bool subscription);
    [[nodiscard]] bool subscription() const noexcept { return subscription_; }
    void setHint(const QString& hint);
    [[nodiscard]] QString hint() const { return hint_; }
private:
    void refresh();
    double usd_ = 0;
    bool subscription_ = false;
    QString hint_;
    Tooltip* tip_;
};

/// Inline key and explanation for a command footer. Does not register a shortcut.
class KeyHint : public QWidget {
    Q_OBJECT
    Q_PROPERTY(QString key READ key WRITE setKey)
    Q_PROPERTY(QString label READ label WRITE setLabel)
public:
    explicit KeyHint(QWidget* parent = nullptr);
    KeyHint(const QString& key, const QString& label, QWidget* parent = nullptr);
    void setKey(const QString& key);
    [[nodiscard]] QString key() const { return key_->text(); }
    void setLabel(const QString& label);
    [[nodiscard]] QString label() const { return label_->text(); }
protected:
    void changeEvent(QEvent*) override;
private:
    void refresh();
    Kbd* key_;
    QLabel* label_;
};

enum class PopupAlign { Start, End };

struct SplitMenuItem {
    QString label;
    QString detail = {};
    QIcon icon = {};
    bool enabled = true;
};

/// Joined primary and dropdown buttons. Menu indices include disabled actions.
class SplitMenu : public ButtonGroup {
    Q_OBJECT
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged)
public:
    explicit SplitMenu(QWidget* parent = nullptr);
    explicit SplitMenu(const QString& text, QWidget* parent = nullptr);
    ~SplitMenu() override;
    [[nodiscard]] Button& primaryButton() { return *primary_; }
    [[nodiscard]] Button& menuButton() { return *more_; }
    void setItems(const QList<SplitMenuItem>& items);
    [[nodiscard]] QList<SplitMenuItem> items() const { return items_; }
    void setVariant(Variant variant);
    void setButtonSize(ButtonSize size);
    void setPopupAlign(PopupAlign align);
    [[nodiscard]] bool isOpen() const;
public slots:
    void showMenu();
    void hideMenu();
signals:
    void primaryTriggered();
    void itemTriggered(int index);
    void openChanged(bool open);
protected:
    bool eventFilter(QObject*, QEvent*) override;
private:
    Button* primary_;
    Button* more_;
    detail::ChoicePopup* popup_;
    QList<SplitMenuItem> items_;
};

/// Single choice, keyed by value rather than display text. Ungrouped options precede groups.
/// Set Variant::Secondary (filled), Ghost or Outline on the inherited Button trigger.
class SettingsSelect : public Button {
    Q_OBJECT
    Q_PROPERTY(QString value READ value WRITE setValue NOTIFY valueChanged)
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged)
    Q_PROPERTY(bool iconOnly READ iconOnly WRITE setIconOnly)
public:
    struct Option {
        QString value;
        QString label;
        QIcon icon = {};
        QString description = {};
        QString meta = {};
        QString badge = {};
        QString hint = {};
        bool singleLineDescription = false;
        bool danger = false;
        bool enabled = true;
        bool alwaysShown = false;
    };
    struct Group {
        QString label;
        QList<Option> options;
    };
    explicit SettingsSelect(QWidget* parent = nullptr);
    ~SettingsSelect() override;
    void setOptions(const QList<Option>& options);
    [[nodiscard]] QList<Option> options() const { return options_; }
    void setGroups(const QList<Group>& groups);
    [[nodiscard]] QList<Group> groups() const { return groups_; }
    void setHeading(const QString& heading);
    void setPlaceholderText(const QString& placeholder);
    /// Optional fixed trigger label; by default the chosen option's label is used.
    void setTriggerLabel(const QString& label);
    void setTriggerIcon(const QIcon& icon);
    void setIconOnly(bool enabled);
    [[nodiscard]] bool iconOnly() const noexcept { return iconOnly_; }
    void setPopupAlign(PopupAlign align);
    [[nodiscard]] PopupAlign popupAlign() const;
    /// Values survive asynchronous replacement of the choices. Use unique values.
    void setValue(const QString& value);
    [[nodiscard]] QString value() const { return value_; }
    [[nodiscard]] QString currentLabel() const;
    [[nodiscard]] bool isOpen() const;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
public slots:
    void showPopup();
    void hidePopup();
signals:
    void valueChanged(const QString& value);
    /// A deliberate pick, including choosing the current value again.
    void activated(const QString& value);
    void openChanged(bool open);
protected:
    SettingsSelect(bool searchable, QWidget* parent);
    void keyPressEvent(QKeyEvent*) override;
    void paintEvent(QPaintEvent*) override;
    detail::ChoicePopup* popup_;
private:
    void rebuild();
    void refreshTrigger();
    QList<Option> options_;
    QList<Group> groups_;
    QString heading_;
    QString value_;
    QString placeholder_;
    QString triggerLabel_;
    QIcon triggerIcon_;
    QString displayLabel_;
    QIcon displayIcon_;
    QString defaultName_;
    bool iconOnly_ = false;
};

/// Compact, start-aligned toolbar picker, with the same option and grouping model.
class ChipSelect : public SettingsSelect {
    Q_OBJECT
public:
    explicit ChipSelect(QWidget* parent = nullptr);
};

/// Filter by label or description. Always-shown entries remain available as fallbacks.
class SearchSelect : public SettingsSelect {
    Q_OBJECT
public:
    enum class Look { Select, Command };
    Q_ENUM(Look)
    explicit SearchSelect(QWidget* parent = nullptr);
    [[nodiscard]] Input& search();
    void setSearchPlaceholder(const QString& text);
    void setEmptyText(const QString& text);
    void setLook(Look look);
    [[nodiscard]] Look look() const noexcept { return look_; }
private:
    Look look_ = Look::Select;
};

enum class NoticeTone { Done, Info, Warning, Error, Busy };

struct NoticeAction {
    QString label;
    Variant variant = Variant::Outline; // Default = primary, Ghost = quiet, Destructive = danger
    QList<SplitMenuItem> menu = {};
    QKeySequence shortcut = {};
    bool enabled = true;
};

/// Inline notification. A positive lifetime runs only while shown and unpaused.
/// Dismissal hides (doesn't destroy) the widget. Show it again to reuse it.
class Notice : public QFrame {
    Q_OBJECT
    Q_PROPERTY(QString title READ title WRITE setTitle)
    Q_PROPERTY(int count READ count WRITE setCount)
    Q_PROPERTY(int duration READ duration WRITE setDuration)
    Q_PROPERTY(bool detailsExpanded READ detailsExpanded WRITE setDetailsExpanded NOTIFY detailsExpandedChanged)
public:
    explicit Notice(QWidget* parent = nullptr);
    explicit Notice(const QString& title, QWidget* parent = nullptr);
    ~Notice() override;
    void setTone(NoticeTone tone);
    [[nodiscard]] NoticeTone tone() const;
    void setTitle(const QString& title);
    [[nodiscard]] QString title() const;
    void setLines(const QStringList& lines);
    [[nodiscard]] QStringList lines() const;
    void setConflicts(const QStringList& paths);
    [[nodiscard]] QStringList conflicts() const;
    /// One-line preview with an expandable, selectable plain text view and full-text copy.
    void setCode(const QString& code);
    [[nodiscard]] QString code() const;
    void setDetailsExpanded(bool expanded);
    [[nodiscard]] bool detailsExpanded() const;
    void setActions(const QList<NoticeAction>& actions);
    [[nodiscard]] QList<NoticeAction> actions() const;
    void setCount(int count);
    [[nodiscard]] int count() const;
    void setDuration(int milliseconds);
    [[nodiscard]] int duration() const;
    [[nodiscard]] int remainingTime() const;
    /// Explicit pause is independent of hover, keyboard focus and open action menus.
    void setPaused(bool paused);
    [[nodiscard]] bool isPaused() const;
public slots:
    void restartCountdown();
    void dismiss();
signals:
    void dismissed();
    void actionTriggered(int actionIndex);
    void menuItemTriggered(int actionIndex, int itemIndex);
    void detailsExpandedChanged(bool expanded);
protected:
    void paintEvent(QPaintEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;
    void changeEvent(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
private:
    struct State;
    std::unique_ptr<State> d;
    void refresh();
    void updateCountdown();
    void announce();
};

} // namespace shadcn
