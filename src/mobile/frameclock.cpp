// SPDX-License-Identifier: GPL-2.0-or-later
#include "frameclock.h"
#include "motionstyle.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QtMath>
#include <algorithm>
#include <cmath>

#ifdef Q_OS_ANDROID
#include <android/choreographer.h>
#include <android/looper.h>
#include <atomic>
#include <future>
#include <thread>
#endif

namespace Mobile
{
namespace
{
qreal refreshInterval()
{
    const auto *screen = QGuiApplication::primaryScreen();
    const qreal rate = screen ? screen->refreshRate() : 60;
    return 1000 / std::clamp<qreal>(rate, 30, 480);
}

class FrameClock final : public QObject
{
    Q_OBJECT

public:
    static FrameClock &instance()
    {
        static QPointer<FrameClock> clock;
        if (!clock) {
            clock = new FrameClock;
        }
        return *clock;
    }

    void retain()
    {
        if (m_users++ == 0) {
            run(true);
        }
    }

    void release()
    {
        if (--m_users == 0) {
            run(false);
        }
    }

Q_SIGNALS:
    void frame(qreal now);

private:
    int m_users = 0;

#ifdef Q_OS_ANDROID
    // Choreographer needs a looper, which Qt's main thread does not have.
    FrameClock()
        : QObject(qApp)
    {
        std::promise<ALooper *> ready;
        auto looper = ready.get_future();
        m_thread = std::thread([this, &ready] {
            auto *own = ALooper_prepare(0);
            ALooper_acquire(own);
            m_choreographer = AChoreographer_getInstance();
            ready.set_value(own);
            while (!m_quit) {
                if (m_running && !m_posted) {
                    post();
                }
                ALooper_pollOnce(-1, nullptr, nullptr, nullptr);
            }
        });
        m_looper = looper.get();
    }

    ~FrameClock() override
    {
        m_quit = true;
        ALooper_wake(m_looper);
        m_thread.join();
        ALooper_release(m_looper);
    }

    void run(bool on)
    {
        m_running = on;
        if (on) {
            ALooper_wake(m_looper);
        }
    }

    void post()
    {
        m_posted = true;
        AChoreographer_postFrameCallback(m_choreographer, [](long time, void *self) { static_cast<FrameClock *>(self)->vsync(time); }, this);
    }

    void vsync(qint64 nanoseconds)
    {
        m_posted = false;
        if (!m_running) {
            return;
        }
        m_time = nanoseconds;
        // If the main thread is late it draws the latest frame only.
        if (!m_queued.exchange(true)) {
            QMetaObject::invokeMethod(this, [this] {
                m_queued = false;
                Q_EMIT frame(qreal(m_time) / 1e6);
            }, Qt::QueuedConnection);
        }
        post();
    }

    std::thread m_thread;
    ALooper *m_looper = nullptr;
    AChoreographer *m_choreographer = nullptr;
    bool m_posted = false;
    std::atomic<bool> m_quit{false};
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_queued{false};
    std::atomic<qint64> m_time{0};
#else
    FrameClock()
        : QObject(qApp)
    {
        m_elapsed.start();
        m_timer.setTimerType(Qt::PreciseTimer);
        connect(&m_timer, &QTimer::timeout, this, [this] { Q_EMIT frame(qreal(m_elapsed.nsecsElapsed()) / 1e6); });
    }

    void run(bool on)
    {
        if (on) {
            m_timer.start(std::max(1, int(refreshInterval())));
        } else {
            m_timer.stop();
        }
    }

    QTimer m_timer;
    QElapsedTimer m_elapsed;
#endif
};
}

FrameTicker::FrameTicker(std::function<void(qreal)> callback)
    : m_callback(std::move(callback))
{
}

FrameTicker::~FrameTicker()
{
    stop();
}

void FrameTicker::start()
{
    if (!m_active) {
        m_active = true;
        m_last = -1;
        auto &clock = FrameClock::instance();
        connect(&clock, &FrameClock::frame, this, &FrameTicker::frame);
        clock.retain();
    }
}

void FrameTicker::stop()
{
    if (m_active) {
        m_active = false;
        // The clock belongs to the application and may already be gone.
        if (qApp) {
            auto &clock = FrameClock::instance();
            disconnect(&clock, nullptr, this, nullptr);
            clock.release();
        }
    }
}

void FrameTicker::frame(qreal now)
{
    // The first frame already shows movement.
    const qreal elapsed = m_last < 0 ? refreshInterval() : now - m_last;
    m_last = now;
    m_callback(std::clamp<qreal>(elapsed, 0, Style::LongestFrame));
}

qreal Style::pulse(qreal elapsed)
{
    if (elapsed < 0) {
        return 0;
    }
    const qreal cycle = elapsed / PulsePeriod;
    if (cycle >= Pulses + .5) {
        return 1;
    }
    return .5 - .5 * std::cos(2 * M_PI * cycle);
}
}

#include "frameclock.moc"
