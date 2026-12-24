// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "solitairecard.h"

#include <QCache>
#include <QColor>
#include <QFont>
#include <QPixmap>
#include <QRectF>

class QPainter;

namespace Mobile
{
// Draws cards from faces rendered once at the display's pixel density.
class CardPainter
{
public:
    void paint(QPainter &painter, const QRectF &rect, Card card, bool dimmed = false);
    // A soft shadow for a stack at least as tall as one card.
    void paintShadow(QPainter &painter, const QRectF &stack, QSizeF cardSize, qreal strength);

private:
    void prepare(const QPainter &painter, QSizeF size);

    QCache<int, QPixmap> m_faces{8 * 1024 * 1024};
    QPixmap m_shadow;
    QSizeF m_size;
    QFont m_font;
    qreal m_scale = 0;
};

// Outline with a faint glow that leaves the ranks and suits readable.
void paintHighlight(QPainter &painter, const QRectF &rect, const QColor &color, qreal strength);
}
