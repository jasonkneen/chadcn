// SPDX-License-Identifier: MIT
#pragma once

#include <QPlainTextDocumentLayout>
#include <QTextBlock>
#include <QTextLayout>

namespace shadcn::detail {

// Both the code diff and the document panes use the web editor's 12px/1.65
// line box. Set the native block geometry too, so the caret and hit tests agree.
class EditorLayout final : public QPlainTextDocumentLayout {
public:
    using QPlainTextDocumentLayout::QPlainTextDocumentLayout;
    static constexpr int lineHeight = 20;

    QRectF blockBoundingRect(const QTextBlock& block) const override {
        auto bounds = QPlainTextDocumentLayout::blockBoundingRect(block);
        if (block.isValid() && block.isVisible() && block.layout()->lineCount() == 1) {
            auto line = block.layout()->lineAt(0);
            if (line.height() < lineHeight) {
                line.setPosition({line.x(), (lineHeight - line.height()) / 2});
                bounds.setHeight(lineHeight + (block.next().isValid() ? 0 : document()->documentMargin()));
            }
        }
        return bounds;
    }
};

} // namespace shadcn::detail
