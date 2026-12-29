// SPDX-License-Identifier: MIT
#include <shadcn/feedback_form.hpp>

#include <shadcn/controls.hpp>
#include <shadcn/data.hpp>

#include <QRegularExpression>
#include <QVBoxLayout>

namespace shadcn {

FeedbackForm::FeedbackForm(QWidget* parent)
    : Card(parent), form_(new Form(this)), rating_(new ToggleGroup(Qt::Horizontal, form_)),
      message_(new Textarea(form_)), email_(new Input(form_)), failure_(new Alert(form_)),
      send_(new Button(tr("Send feedback"), form_)), thanks_(new Empty(this)) {
    setTitle(tr("Send feedback"));
    setDescription(tr("Tell us what works and what could be better."));

    for (int score = 1; score <= 5; ++score) {
        const auto value = QString::number(score);
        auto* toggle = new Toggle(value, rating_);
        toggle->setVariant(ToggleVariant::Outline);
        toggle->setAccessibleName(tr("%1 out of 5").arg(score));
        rating_->addToggle(*toggle, value);
    }
    rating_->setSpacing(6);
    form_->addField(tr("Rating (optional)"), rating_)
        .setDescription(tr("1 is poor and 5 is excellent."));

    message_->setPlaceholderText(tr("What is on your mind?"));
    message_->setTabChangesFocus(true);
    form_->addField(tr("Message"), message_).setValidator([this] {
        return entry().message.isEmpty() ? tr("Enter a message.") : QString();
    });

    email_->setPlaceholderText("m@example.com");
    email_->setInputMethodHints(Qt::ImhEmailCharactersOnly | Qt::ImhNoPredictiveText);
    form_->addField(tr("Email (optional)"), email_).setValidator([this] {
        static const QRegularExpression pattern(QStringLiteral(R"(^[^\s@]+@[^\s@]+\.[^\s@]+$)"));
        const auto address = entry().email;
        return address.isEmpty() || pattern.match(address).hasMatch()
                   ? QString()
                   : tr("Enter an email address, like m@example.com.");
    });

    failure_->setVariant(AlertVariant::Destructive);
    failure_->setTitle(tr("Feedback was not sent"));
    failure_->hide();
    form_->content().addWidget(failure_);
    form_->content().addWidget(send_);
    content().addWidget(form_);

    thanks_->setTitle(tr("Thanks for your feedback"));
    auto* again = new Button(tr("Send more feedback"), thanks_);
    again->setVariant(Variant::Outline);
    thanks_->addWidget(*again);
    thanks_->hide();
    content().addWidget(thanks_);

    connect(send_, &Button::clicked, this, &FeedbackForm::submit);
    connect(email_, &Input::returnPressed, this, &FeedbackForm::submit);
    connect(form_, &Form::submitted, this, [this] {
        failure_->hide();
        setSubmitting(true);
        emit submitted(entry());
    });
    connect(again, &Button::clicked, this, [this] {
        reset();
        message_->setFocus();
    });
}

FeedbackForm::Entry FeedbackForm::entry() const {
    return {rating_->checkedValues().value(0).toInt(), message_->toPlainText().trimmed(),
            email_->text().trimmed()};
}

void FeedbackForm::submit() {
    if (!submitting_ && !form_->isHidden())
        form_->submit();
}

void FeedbackForm::finish(const QString& error) {
    if (!submitting_)
        return;
    setSubmitting(false);
    if (!error.isEmpty()) {
        failure_->setDescription(error);
        failure_->show();
        send_->setFocus();
        return;
    }
    form_->hide();
    thanks_->show();
}

void FeedbackForm::reset() {
    setSubmitting(false);
    rating_->setCheckedValues({});
    message_->clear();
    email_->clear();
    for (auto* field : form_->findChildren<Field*>())
        field->setError({});
    failure_->hide();
    thanks_->hide();
    form_->show();
}

void FeedbackForm::setSubmitting(bool submitting) {
    submitting_ = submitting;
    form_->setEnabled(!submitting);
    send_->setText(submitting ? tr("Sending…") : tr("Send feedback"));
}

} // namespace shadcn
