// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QObject>
#include <functional>
#include <memory>

namespace Mobile
{
// Calls back once per display refresh while started. Android has a vsync
// callback for this. Elsewhere a timer follows the screen's refresh rate.
// Qt's own animations tick every 16 ms regardless of the display.
class FrameTicker final : public QObject
{
    Q_OBJECT

public:
    // The callback receives the time since the previous frame.
    explicit FrameTicker(std::function<void(qreal elapsed)> callback);
    ~FrameTicker() override;

    void start();
    void stop();
    bool isActive() const { return m_active; }

private:
    void frame(qreal now);

    std::function<void(qreal)> m_callback;
    qreal m_last = -1;
    bool m_active = false;
};
}
