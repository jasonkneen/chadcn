// SPDX-License-Identifier: MIT
#pragma once

#include <QList>
#include <QWidget>

class QLabel;
namespace shadcn {
class Badge;
class Button;
class Input;
class ScrollArea;
class SettingsSelect;
class Tabs;
}

namespace gallery {
class WerkPage : public QWidget {
public:
    explicit WerkPage(QWidget* parent = nullptr);
    void open(const QString& slug);
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {1, 1}; }

protected:
    bool event(QEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    struct Entry;
    void filter();
    void select(Entry* entry, bool reset = false);
    void setCodeVisible(bool visible);
    int layoutPage(int width, bool apply) const;
    void arrange();

    QWidget *overview_, *result_, *header_, *stage_, *types_, *source_ = nullptr;
    QLabel *status_, *hint_, *title_;
    shadcn::Input* search_;
    shadcn::ScrollArea* directory_;
    shadcn::SettingsSelect* picker_;
    shadcn::Button* reset_;
    shadcn::Tabs* view_;
    QList<shadcn::Badge*> tags_;
    QList<Entry*> entries_, matches_;
    Entry *route_ = nullptr, *current_ = nullptr;
    bool pending_ = false;
    bool reveal_ = true;
};
} // namespace gallery
