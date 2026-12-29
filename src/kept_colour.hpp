// SPDX-License-Identifier: MIT
#pragma once

// Keeps one palette colour of a child widget in step with the theme. Internal: include this
// from src/ only.
//
// When the theme changes, a stylesheet on any ancestor (a ScrollArea is enough) puts back the
// palette its descendants had before. That happens after the owning control has handled the
// change, and only the descendant hears of it, so the descendant has to set its own colour.

#include <QEvent>
#include <QPalette>
#include <QPointer>
#include <QWidget>

#include <functional>
#include <utility>

namespace shadcn::detail {

class KeptColour final : public QObject {
public:
    using Source = std::function<QColor(const QWidget&)>;

    KeptColour(QWidget& widget, QPalette::ColorRole role) : QObject(&widget), widget_(widget), role_(role) {
        widget.installEventFilter(this);
    }
    [[nodiscard]] QPalette::ColorRole role() const { return role_; }
    void setSource(const QWidget& owner, Source source) {
        owner_ = &owner;
        source_ = std::move(source);
        apply();
    }

protected:
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type() == QEvent::StyleChange) apply();
        return false;
    }

private:
    void apply() {
        auto palette = widget_.palette();
        palette.setColor(role_, source_(owner_ ? *owner_ : widget_));
        widget_.setPalette(palette);
    }
    QWidget& widget_;
    QPalette::ColorRole role_;
    QPointer<const QWidget> owner_;
    Source source_;
};

/// Sets `role` of `widget` to what `source` returns for `owner`, now and after each theme
/// change. A later call for the same role replaces the earlier one.
inline void keepColour(QWidget& widget, const QWidget& owner, QPalette::ColorRole role,
                       KeptColour::Source source) {
    for (auto* child : widget.children())
        if (auto* kept = dynamic_cast<KeptColour*>(child); kept && kept->role() == role)
            return kept->setSource(owner, std::move(source));
    (new KeptColour(widget, role))->setSource(owner, std::move(source));
}

} // namespace shadcn::detail
