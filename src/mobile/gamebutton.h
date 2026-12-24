// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "cardpainting.h"
#include "frameclock.h"
#include "motionstyle.h"

#include <QPainter>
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

    // Point the player to this button without pressing it.
    void setHinted(bool hinted)
    {
        m_hinted = hinted;
        m_elapsed = 0;
        if (hinted) {
            m_ticker.start();
        } else {
            m_ticker.stop();
        }
        update();
    }

    bool isHinted() const { return m_hinted; }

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

    void paintEvent(QPaintEvent *event) override
    {
        QPushButton::paintEvent(event);
        if (m_hinted) {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            paintHighlight(painter, QRectF(rect()).adjusted(3, 3, -3, -3), Style::Source, Style::pulse(m_elapsed));
        }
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

private:
    bool m_hinted = false;
    qreal m_elapsed = 0;
    FrameTicker m_ticker{[this](qreal elapsed) {
        m_elapsed += elapsed;
        if (m_elapsed > (Style::Pulses + 1) * Style::PulsePeriod) {
            m_ticker.stop();
        }
        update();
    }};
};
}
