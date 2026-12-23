// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "solitairecard.h"

#include <QCache>
#include <QFont>
#include <QPixmap>
#include <QVariantAnimation>

namespace Mobile
{
class CardPainter
{
public:
    void paint(QPainter &painter, const QRectF &rect, Card card, bool selected = false, bool blocked = false);

private:
    QCache<int, QPixmap> m_faces{8 * 1024 * 1024};
    QSizeF m_size;
    QFont m_font;
    qreal m_scale = 0;
};

// The game has already applied the move. Hide the landing cards in the
// static tableau until their animated copies have arrived.
class CardMotion
{
public:
    explicit CardMotion(QWidget *board);
    void add(Card card, const QRectF &from, const QRectF &to, int pile, int row, int delay = 0, bool fade = false);
    void start(int travelMs, bool dropped = false);
    void clear();
    bool hides(int pile, int row) const;
    void paint(QPainter &painter, CardPainter &cards) const;

private:
    struct Flight {
        Card card;
        QRectF from;
        QRectF to;
        int delay;
        bool fade;
    };
    qreal progress(const Flight &flight) const;
    QRectF currentRect(const Flight &flight) const;

    QWidget *m_board;
    QVariantAnimation m_clock;
    QList<Flight> m_flights;
    QHash<int, int> m_firstHidden;
    QRect m_previous;
    int m_travelMs = 1;
    bool m_dropped = false;
};
}
