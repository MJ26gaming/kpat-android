// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QPushButton>
#include <QStyleOptionButton>

namespace Mobile
{
class GameButton final : public QPushButton
{
public:
    GameButton(const QString &label, QWidget *parent)
        : QPushButton(label, parent)
    {
        setMinimumHeight(44);
        setFocusPolicy(Qt::TabFocus);
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        // A click on a tab-focused button does not change focus, so Qt
        // would otherwise keep drawing its keyboard indicator.
        if (window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
            window()->setAttribute(Qt::WA_KeyboardFocusChange, false);
            if (auto *focused = window()->focusWidget()) {
                focused->update();
            }
        }
        QPushButton::mousePressEvent(event);
    }

    void initStyleOption(QStyleOptionButton *option) const override
    {
        QPushButton::initStyleOption(option);
        // Keep keyboard navigation visible without leaving a focus ring on
        // the first button or the next enabled button after a touch.
        if (!(option->state & QStyle::State_KeyboardFocusChange)) {
            option->state &= ~QStyle::State_HasFocus;
        }
    }
};
}
