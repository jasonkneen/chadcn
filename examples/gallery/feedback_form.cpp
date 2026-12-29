// SPDX-License-Identifier: MIT
#include <shadcn/feedback_form.hpp>

#include <QTimer>

namespace gallery {

QWidget* feedbackForm(const QString&, QWidget* parent) {
    using shadcn::FeedbackForm;
    auto* form = new FeedbackForm(parent);
    form->setMaximumWidth(440);
    // This demo sends nothing. An application would deliver the entry here.
    QObject::connect(form, &FeedbackForm::submitted, form, [form] {
        QTimer::singleShot(900, form, [form] { form->finish(); });
    });
    return form;
}

} // namespace gallery
