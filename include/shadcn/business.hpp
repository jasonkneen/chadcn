// SPDX-License-Identifier: MIT
#pragma once

#include <QList>
#include <QString>
#include <QWidget>

namespace shadcn {

/// Local opportunities and their contacts. Supply stable, unique ids; listen
/// to dealsChanged to persist a snapshot. Monetary amounts are USD cents.
class CrmPipeline : public QWidget {
    Q_OBJECT
  public:
    enum class Stage { Discovery, Proposal, Won };
    Q_ENUM(Stage)
    struct Deal {
        QString id;
        QString name;
        QString person = {};
        QString email = {};
        qint64 cents = 0;
        Stage stage = Stage::Discovery;
        QString notes = {};
        bool operator==(const Deal&) const = default;
    };

    explicit CrmPipeline(QWidget* parent = nullptr);
    [[nodiscard]] QList<Deal> deals() const;
    [[nodiscard]] qint64 totalCents() const;
    [[nodiscard]] QString selectedId() const;
    bool setDeals(const QList<Deal>& deals);
    bool saveDeal(const Deal& deal);
    bool moveDeal(const QString& id, Stage stage);
    bool removeDeal(const QString& id);
    bool undoDelete();
    bool selectDeal(const QString& id);
    void setSearch(const QString& query);
    void setContactsVisible(bool visible);

  signals:
    void dealsChanged();
    void dealMoved(const QString& id, shadcn::CrmPipeline::Stage stage);

  private:
    class View;
    View* view_;
};

/// An in-memory mailbox. Sending only creates a local Sent record. Messages
/// with the same threadId share a conversation; an empty threadId starts one.
class MailWorkspace : public QWidget {
    Q_OBJECT
  public:
    enum class Folder { Inbox, Sent, Archive };
    Q_ENUM(Folder)
    struct Message {
        QString id;
        QString name;
        QString email;
        QString subject;
        QString body;
        bool unread = false;
        Folder folder = Folder::Inbox;
        QString threadId = {};
        bool operator==(const Message&) const = default;
    };

    explicit MailWorkspace(QWidget* parent = nullptr);
    [[nodiscard]] QList<Message> messages() const;
    [[nodiscard]] int unreadCount() const;
    [[nodiscard]] QString selectedId() const;
    [[nodiscard]] Folder folder() const;
    bool setMessages(const QList<Message>& messages);
    bool selectMessage(const QString& id);
    bool setUnread(const QString& id, bool unread);
    bool setArchived(const QString& id, bool archived);
    void setFolder(Folder folder);
    void setSearch(const QString& query);
    void compose();
    bool reply(const QString& id);

  signals:
    void messagesChanged();
    void messageAddedToSent(const QString& id);

  private:
    class View;
    View* view_;
};

} // namespace shadcn
