// SPDX-License-Identifier: MIT
// Native controls adapted from n8n Werk's composer, workspace and voice UI.
#pragma once

#include <shadcn/ai.hpp>
#include <shadcn/ai_elements_ext.hpp>
#include <shadcn/werk_controls.hpp>

namespace shadcn {

/// An action strip above PromptInput, e.g. a queued job or local changes.
class ComposerTab : public QFrame {
    Q_OBJECT
public:
    explicit ComposerTab(QWidget* parent = nullptr);
    void setTitle(const QString& text);
    void setCount(int count);
    Button& addAction(const QString& label, Variant variant = Variant::Ghost);
    [[nodiscard]] QHBoxLayout& actions() const { return *actions_; }
    [[nodiscard]] QVBoxLayout& content() const { return *content_; }
signals:
    void actionTriggered(const QString& label);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    Label* title_;
    Badge* count_;
    QHBoxLayout* actions_;
    QVBoxLayout* content_;
};

/// The policy selectors are UI only: the application decides whether to apply
/// a requested change. An empty value means follow the supplied inherited setting.
class ApprovalsPicker : public ChipSelect {
    Q_OBJECT
public:
    explicit ApprovalsPicker(QWidget* parent = nullptr);
    /// Common labels for draft preferences. Live providers may offer a subset or extra modes.
    [[nodiscard]] static QList<Option> standardOptions();
    /// Accepts the keys in standardOptions(). Empty disables inheritance.
    void setInheritedPolicy(const QString& policy, const QString& source = {});
    [[nodiscard]] QString effectivePolicy() const;
private:
    QString inherited_;
};

class NetworkPicker : public ChipSelect {
    Q_OBJECT
public:
    explicit NetworkPicker(QWidget* parent = nullptr);
    /// Accepted values are off, git and full. Empty disables inheritance.
    void setInheritedAccess(const QString& access, const QString& source = {});
    [[nodiscard]] QString effectiveAccess() const;
private:
    QString inherited_;
};

/// Compact mode keeps the vision and unsupported-tool indicators visible.
class ModelCapabilityBadges : public QWidget {
    Q_OBJECT
public:
    explicit ModelCapabilityBadges(QWidget* parent = nullptr);
    void setCapabilities(const ModelCapabilities& capabilities);
    [[nodiscard]] ModelCapabilities capabilities() const { return capabilities_; }
    void setCompact(bool compact);
    [[nodiscard]] bool isCompact() const { return compact_; }
private:
    void refresh();
    ModelCapabilities capabilities_;
    bool compact_ = false;
    Badge* tools_;
    Badge* vision_;
    Badge* reasoning_;
    Badge* json_;
};

/// A plan or authentication-method label, never a field for entering secrets.
class ModelAuthBadge : public Badge {
    Q_OBJECT
public:
    explicit ModelAuthBadge(QWidget* parent = nullptr);
    void setAuthLabel(const QString& label);
    [[nodiscard]] QString authLabel() const { return label_; }
    void setCompact(bool compact);
private:
    void refresh();
    QString label_;
    bool compact_ = false;
};

/// Model and effort, favorite pin, approval and network choices for a prompt.
class ComposerControls : public QWidget {
    Q_OBJECT
public:
    explicit ComposerControls(QWidget* parent = nullptr);
    [[nodiscard]] ModelSelector& modelSelector() const { return *models_; }
    [[nodiscard]] ApprovalsPicker& approvals() const { return *approvals_; }
    [[nodiscard]] NetworkPicker& network() const { return *network_; }
    [[nodiscard]] Toggle& favoriteButton() const { return *favorite_; }
    [[nodiscard]] ModelCapabilityBadges& capabilities() const { return *capabilities_; }
    [[nodiscard]] ModelAuthBadge& authBadge() const { return *auth_; }
    void setDetailsVisible(bool visible);
private:
    void refresh();
    ModelSelector* models_;
    Toggle* favorite_;
    ApprovalsPicker* approvals_;
    NetworkPicker* network_;
    QLabel* modelLabel_;
    QLabel* effortLabel_;
    QLabel* approvalsLabel_;
    QLabel* networkLabel_;
    ModelCapabilityBadges* capabilities_;
    ModelAuthBadge* auth_;
    bool showDetails_ = true;
};

/// Location and shortcuts below an input. Actions are requests, not OS operations.
class WorkspaceLine : public QWidget {
    Q_OBJECT
public:
    explicit WorkspaceLine(QWidget* parent = nullptr);
    void setWorkspace(const QString& name, const QString& branch = {});
    void setCloud(bool cloud);
    void setChangeCount(int count);
    [[nodiscard]] Button& changesButton() const { return *changes_; }
    [[nodiscard]] bool isCloud() const { return cloud_; }
signals:
    void workspaceRequested();
    void branchRequested();
    void changesRequested();
    void terminalRequested();
private:
    Label* location_;
    Button* workspace_;
    Button* branch_;
    Button* changes_;
    bool cloud_ = false;
};

/// Host-driven voice session. Never records audio or opens a device.
class VoiceHUD : public QFrame {
    Q_OBJECT
public:
    enum class State { Idle, Listening, Working, Speaking, Error };
    Q_ENUM(State)
    explicit VoiceHUD(QWidget* parent = nullptr);
    void setState(State state, const QString& detail = {});
    [[nodiscard]] State state() const { return state_; }
    void setLevel(double level);
    void setMuted(bool muted);
    [[nodiscard]] bool isMuted() const;
    void setSpeakerMuted(bool muted);
    [[nodiscard]] bool isSpeakerMuted() const;
signals:
    void mutedChanged(bool muted);
    void speakerMutedChanged(bool muted);
    void startRequested();
    void stopRequested();
    void retryRequested();
protected:
    void paintEvent(QPaintEvent*) override;
private:
    void refresh();
    State state_ = State::Idle;
    bool speakerMuted_ = false;
    QIcon glyph_;
    QVariantAnimation* spin_;
    Label* status_;
    Badge* muted_;
    Label* detail_;
    Progress* meter_;
    Button* mic_;
    Button* action_;
};

} // namespace shadcn
