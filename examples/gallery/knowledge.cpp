// SPDX-License-Identifier: MIT
#include <shadcn/knowledge.hpp>
#include <shadcn/controls.hpp>

namespace gallery {
using namespace shadcn;

QWidget* knowledge(const QString& slug, QWidget* parent) {
    if (slug == "prompt-library") {
        auto* library = new PromptLibrary(parent);
        library->setTemplates({
            {"guide", "Field guide", "Introduce {topic} to {audience}. Give a practical example of {topic} and end with a question.",
             "Learn", {{"audience", "new volunteers"}}},
            {"pitch", "Project pitch", "Explain why {project} matters for {community} in {words} words.",
             "Plan", {{"project", "a seed exchange"}, {"words", "80"}}},
            {"notes", "Meeting recap", "Summarize {meeting}. List decisions, owners and outstanding tasks.", "Team"},
            {"proof", "Check a draft", "Identify unsupported claims and suggest a source for each one.", "Review"}
        });
        auto* draft = new Textarea(library);
        draft->setAccessibleName(QObject::tr("Editable draft"));
        draft->setTabChangesFocus(true);
        draft->hide();
        library->content().addWidget(draft);
        QObject::connect(library, &PromptLibrary::used, draft, [draft](const QString&, const QString& text) {
            draft->setPlainText(text);
            draft->show();
            draft->setFocus();
        });
        return library;
    }
    if (slug == "memory-panel") {
        auto* panel = new MemoryPanel(parent);
        panel->setMemories({
            {"units", "Use metric units in all planting instructions.", "Personal", true, "Preferences"},
            {"site", "The courtyard gets direct sun after noon.", "Garden", false, "Site visit"},
            {"events", "Schedule the seed exchange on a Saturday.", "Team", false, "Planning notes"},
            {"access", "Leave a clear path between raised beds.", "Garden", false, "Design review"}
        });
        return panel;
    }
    if (slug != "experiments") return nullptr;
    auto* card = new ExperimentCard(parent);
    card->setTitle(QObject::tr("Garden help desk"));
    card->setRuns({
        {"v1", "Baseline", {{"Sun exposure", 4, 320, "Afternoons", "After noon"},
            {"Event day", 2, 280, "Saturday", "Sunday"}, {"Bed spacing", 3, 430, "Allow a path", "Leave space"}}},
        {"v2", "With context", {{"Sun exposure", 5, 490, "Afternoons", "Afternoons"},
            {"Event day", 5, 460, "Saturday", "Saturday"}, {"Bed spacing", 4, 510, "Allow a path", "Keep a clear path"}}},
        {"v3", "Short answers", {{"Sun exposure", 3, 230, "Afternoons", "Partial sun"},
            {"Event day", 5, 270, "Saturday", "Saturday"}, {"Bed spacing", 4, 190, "Allow a path", "Leave a path"}}}
    });
    auto* winner = new Label({}, card);
    card->footer().insertWidget(0, winner);
    QObject::connect(card, &ExperimentCard::winnerChosen, winner, [winner](const QString& id) {
        winner->setText(QObject::tr("Winner: %1").arg(id));
    });
    return card;
}
} // namespace gallery
