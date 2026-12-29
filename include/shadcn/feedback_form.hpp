// SPDX-License-Identifier: MIT
#pragma once

#include <shadcn/widgets.hpp>

#include <QString>

namespace shadcn {
class Alert;
class Empty;
class Form;
class Textarea;
class ToggleGroup;

/// Collects an optional 1 to 5 rating, a message and an optional reply address.
/// The form locks when submitted() fires. The application delivers the entry,
/// then calls finish() to thank the user or to show an error and allow a retry.
class FeedbackForm : public Card {
    Q_OBJECT
  public:
    struct Entry {
        int rating = 0; ///< 0 when no rating was chosen.
        QString message;
        QString email;
        bool operator==(const Entry&) const = default;
    };

    explicit FeedbackForm(QWidget* parent = nullptr);
    [[nodiscard]] Entry entry() const;
    [[nodiscard]] bool isSubmitting() const noexcept { return submitting_; }

  public slots:
    void submit();
    /// Ends a submission. An empty error means it was delivered. A failure keeps the draft.
    void finish(const QString& error = {});
    void reset();

  signals:
    void submitted(const shadcn::FeedbackForm::Entry& entry);

  private:
    void setSubmitting(bool submitting);
    Form* form_;
    ToggleGroup* rating_;
    Textarea* message_;
    Input* email_;
    Alert* failure_;
    Button* send_;
    Empty* thanks_;
    bool submitting_ = false;
};

} // namespace shadcn
