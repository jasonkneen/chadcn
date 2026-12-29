// SPDX-License-Identifier: MIT
#include <shadcn/agent_controls.hpp>
#include <shadcn/werk_icons.hpp>

#include <QDateTime>

namespace gallery {

QWidget* agentControls(const QString& slug, QWidget* parent) {
    using namespace shadcn;
    if (slug == "agent-lanes") {
        using enum AgentLanes::Status;
        auto* lanes = new AgentLanes(parent);
        const auto now = QDateTime::currentMSecsSinceEpoch();
        const auto ago = [now](int minutes) { return now - minutes * 60'000; };
        lanes->setLanes({{"scout", "Scout", "Research"}, {"quill", "Quill", "Writing"},
                         {"atlas", "Atlas", "Publishing"}, {"moss", "Moss", "Quality"}},
                        {{"notes", "scout", "Collect notes", Done, ago(30), ago(19),
                          "Grouped 18 reader comments into three topics.", "draft"},
                         {"links", "scout", "Check links", Running, ago(13), {},
                          "Checking references in the spring field guide."},
                         {"draft", "quill", "Write guide", Done, ago(18), ago(11),
                          "Prepared a four-page draft for review.", "publish"},
                         {"publish", "atlas", "Publish guide", Waiting, ago(10), {},
                          "Add the spring field guide to the public collection?"},
                         {"check", "moss", "Print proof", Failed, ago(28), ago(16),
                          "The cover image is too small for print."},
                         {"alt", "moss", "Review captions", Running, ago(14), {},
                          "Matching figure captions to their descriptions."}});
        return lanes;
    }
    if (slug == "autonomy-dial") {
        using enum AutonomyDial::Risk;
        auto* dial = new AutonomyDial(parent);
        dial->setActions({{"read", "Read drafts", Safe, "Field guide folder", "folder-open"},
                          {"check", "Check citations", Safe, "Saved references", "search"},
                          {"edit", "Update copy", Risky, "Shared manuscript", "pencil"},
                          {"publish", "Publish", Risky, "Public collection", "globe", true},
                          {"delete", "Delete proofs", Destructive, "Previous editions", "trash"}});
        return dial;
    }
    if (slug == "decision-inbox") {
        auto* inbox = new DecisionInbox(parent);
        const QList<DecisionInbox::Decision> sample{
            {"photo", "Use the new cover photo?", "The landscape crop keeps the ridge and leaves room for the title.",
             "Use photo", "Keep original"},
            {"print", "Order a print proof?", "One copy of the field guide costs $12, including shipping."},
            {"index", "Refresh the index?", "Six page references changed in the latest draft.",
             "Refresh", "Skip", true}};
        inbox->setDecisions(sample);
        auto* reset = new Button(QObject::tr("Reset example"), inbox);
        reset->setButtonSize(ButtonSize::Sm);
        reset->setVariant(Variant::Ghost);
        reset->setIcon(werkIcon("retry"));
        inbox->footer().addStretch();
        inbox->footer().addWidget(reset);
        QObject::connect(reset, &Button::clicked, inbox, [inbox, sample] { inbox->setDecisions(sample); });
        return inbox;
    }
    return nullptr;
}

} // namespace gallery
