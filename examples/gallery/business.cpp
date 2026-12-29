// SPDX-License-Identifier: MIT
#include <shadcn/business.hpp>

namespace gallery {

QWidget* business(const QString& slug, QWidget* parent) {
    using namespace shadcn;
    if (slug == "crm-pipeline") {
        using enum CrmPipeline::Stage;
        auto* pipeline = new CrmPipeline(parent);
        pipeline->setDeals({
            {"northstar", "Northstar", "Alex Chen", "alex@example.com", 2'400'000, Discovery},
            {"orbit", "Orbit Labs", "Maya Patel", "maya@example.com", 4'200'000, Proposal},
            {"forma", "Forma", "Sam Reed", "sam@example.com", 1'800'000, Won},
            {"fieldwork", "Fieldwork", "Jordan Lee", "jordan@example.com", 3'200'000, Proposal},
        });
        return pipeline;
    }
    if (slug == "mail-workspace") {
        auto* mailbox = new MailWorkspace(parent);
        mailbox->setMessages({
            {"1", "Alex Morgan", "alex@example.com", "The next chapter",
             "The designs are ready for review. Could we walk through the onboarding flow together this afternoon?", true},
            {"2", "Jamie Lee", "jamie@example.com", "Friday product review",
             "A quick reminder: our product review starts at 2 pm. Bring your ideas for the next release.", true},
            {"3", "Sam Rivera", "sam@example.com", "Project assets",
             "The new illustrations and brand assets are in the shared folder. Let me know what you think."},
        });
        return mailbox;
    }
    return nullptr;
}

} // namespace gallery
