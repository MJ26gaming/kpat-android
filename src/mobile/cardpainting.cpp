// SPDX-License-Identifier: GPL-2.0-or-later
#include "cardpainting.h"

#include <QPainter>
#include <QWidget>
#include <algorithm>

namespace Mobile
{
static QString rankLabel(int rank)
{
    switch (rank) {
    case 1: return QStringLiteral("A");
    case 11: return QStringLiteral("J");
    case 12: return QStringLiteral("Q");
    case 13: return QStringLiteral("K");
    default: return QString::number(rank);
    }
}

static void drawCard(QPainter &painter, const QRectF &rect, Card card, bool selected, bool blocked)
{
    const bool up = faceUp(card);
    painter.setPen(QPen(selected ? QColor("#f7d37a") : QColor("#243e34"), selected ? 2 : 1));
    painter.setBrush(blocked ? QColor("#aab0ad") : up ? (selected ? QColor("#fff0c8") : QColor("#fffdf6")) : QColor("#324d63"));
    painter.drawRoundedRect(rect, 3, 3);
    if (!up) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QColor("#7390a5"));
        painter.drawRoundedRect(rect.adjusted(3, 3, -3, -3), 2, 2);
        return;
    }

    const auto suit = Mobile::suit(card);
    const auto rank = rankLabel(Mobile::rank(card));
    const auto symbol = QStringLiteral("♣♦♥♠").mid(suit, 1);
    const int pixels = std::clamp(int(rect.width() * .37), 7, 18);
    auto font = painter.font();
    font.setPixelSize(pixels);
    font.setBold(true);
    painter.setFont(font);
    painter.setPen(suit == Hearts || suit == Diamonds ? QColor("#a51d2e") : QColor("#17221e"));
    painter.drawText(rect.adjusted(1, 1, -1, -1), Qt::AlignTop | Qt::AlignHCenter, rank + symbol);
}

void CardPainter::paint(QPainter &painter, const QRectF &rect, Card card, bool selected, bool blocked)
{
    const qreal scale = painter.device()->devicePixelRatioF();
    if (m_size != rect.size() || m_scale != scale || m_font != painter.font()) {
        m_faces.clear();
        m_size = rect.size();
        m_scale = scale;
        m_font = painter.font();
    }
    const int key = (faceUp(card) ? card : 0) | (selected << 8) | (blocked << 9);
    if (const auto *face = m_faces.object(key)) {
        painter.drawPixmap(rect.topLeft() - QPointF(1, 1), *face);
        return;
    }

    // Render text and rounded borders once per face at native pixel density.
    const QSizeF padded = rect.size() + QSizeF(2, 2);
    QPixmap face(qCeil(padded.width() * scale), qCeil(padded.height() * scale));
    face.setDevicePixelRatio(scale);
    face.fill(Qt::transparent);
    QPainter buffer(&face);
    buffer.setFont(m_font);
    buffer.setRenderHint(QPainter::Antialiasing);
    drawCard(buffer, QRectF(QPointF(1, 1), m_size), card, selected, blocked);
    buffer.end();
    painter.drawPixmap(rect.topLeft() - QPointF(1, 1), face);
    m_faces.insert(key, new QPixmap(face), face.width() * face.height() * 4);
}

CardMotion::CardMotion(QWidget *board)
    : m_board(board)
{
    m_clock.setStartValue(0);
    QObject::connect(&m_clock, &QVariantAnimation::valueChanged, board, [this] {
        QRect bounds;
        for (const auto &flight : std::as_const(m_flights)) {
            if (m_clock.currentTime() >= flight.delay && m_clock.currentTime() <= flight.delay + m_travelMs) {
                bounds |= currentRect(flight).toAlignedRect().adjusted(-2, -2, 2, 2);
                // A tick can skip the exact landing time.
                bounds |= flight.to.toAlignedRect().adjusted(-2, -2, 2, 2);
            }
        }
        m_board->update(m_previous | bounds);
        m_previous = bounds;
    });
    QObject::connect(&m_clock, &QVariantAnimation::finished, board, [this] { clear(); });
}

void CardMotion::add(Card card, const QRectF &from, const QRectF &to, int pile, int row, int delay, bool fade)
{
    m_flights.append({card, from, to, delay, fade});
    if (!fade) {
        m_firstHidden.insert(pile, std::min(row, m_firstHidden.value(pile, row)));
    }
}

void CardMotion::start(int travelMs, bool dropped)
{
    if (m_flights.isEmpty()) {
        return;
    }
    m_travelMs = travelMs;
    m_dropped = dropped;
    int duration = 0;
    for (const auto &flight : std::as_const(m_flights)) {
        duration = std::max(duration, flight.delay + travelMs);
    }
    m_clock.setDuration(duration);
    m_clock.setEndValue(duration);
    m_clock.start();
    m_board->update();
}

void CardMotion::clear()
{
    if (!m_flights.isEmpty()) {
        m_clock.stop();
        m_flights.clear();
        m_firstHidden.clear();
        m_previous = {};
        m_board->update();
    }
}

bool CardMotion::hides(int pile, int row) const
{
    auto it = m_firstHidden.constFind(pile);
    return it != m_firstHidden.cend() && row >= it.value();
}

qreal CardMotion::progress(const Flight &flight) const
{
    return std::clamp(qreal(m_clock.currentTime() - flight.delay) / m_travelMs, 0.0, 1.0);
}

QRectF CardMotion::currentRect(const Flight &flight) const
{
    const qreal t = progress(flight);
    const qreal eased = m_dropped ? t * (2 - t) : t * t * (3 - 2 * t);
    return QRectF(flight.from.topLeft() + (flight.to.topLeft() - flight.from.topLeft()) * eased, flight.to.size());
}

void CardMotion::paint(QPainter &painter, CardPainter &cards) const
{
    for (const auto &flight : m_flights) {
        if (m_clock.currentTime() < flight.delay && !(flight.fade && flight.from == flight.to)) {
            continue;
        }
        if (flight.fade) {
            painter.setOpacity(std::min(1.0, (1 - progress(flight)) * 4));
        }
        cards.paint(painter, currentRect(flight), flight.card);
        if (flight.fade) {
            painter.setOpacity(1);
        }
    }
}
}
