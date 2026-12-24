// SPDX-License-Identifier: GPL-2.0-or-later
#include "cardpainting.h"
#include "motionstyle.h"

#include <QPainter>
#include <QtMath>
#include <algorithm>
#include <cmath>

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

static void drawCard(QPainter &painter, const QRectF &rect, Card card, bool dimmed)
{
    const bool up = faceUp(card);
    painter.setPen(QPen(QColor("#243e34"), 1));
    painter.setBrush(dimmed ? QColor("#aab0ad") : up ? QColor("#fffdf6") : QColor("#324d63"));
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
    const int pixels = std::clamp(int(rect.width() * .4), 7, 19);
    auto font = painter.font();
    font.setPixelSize(pixels);
    font.setBold(true);
    painter.setFont(font);
    painter.setPen(suit == Hearts || suit == Diamonds ? QColor("#a51d2e") : QColor("#17221e"));
    painter.drawText(rect.adjusted(0, 1, 0, -1), Qt::AlignTop | Qt::AlignHCenter, rank + symbol);
}

void CardPainter::prepare(const QPainter &painter, QSizeF size)
{
    const qreal scale = painter.device()->devicePixelRatioF();
    if (m_size != size || m_scale != scale || m_font != painter.font()) {
        m_faces.clear();
        m_shadow = {};
        m_size = size;
        m_scale = scale;
        m_font = painter.font();
    }
}

void CardPainter::paint(QPainter &painter, const QRectF &rect, Card card, bool dimmed)
{
    prepare(painter, rect.size());
    const int key = (faceUp(card) ? card : 0) | (dimmed << 8);
    auto *face = m_faces.object(key);
    if (!face) {
        const QSizeF padded = m_size + QSizeF(2, 2);
        face = new QPixmap(qCeil(padded.width() * m_scale), qCeil(padded.height() * m_scale));
        face->setDevicePixelRatio(m_scale);
        face->fill(Qt::transparent);
        QPainter buffer(face);
        buffer.setFont(m_font);
        buffer.setRenderHint(QPainter::Antialiasing);
        drawCard(buffer, QRectF(QPointF(1, 1), m_size), card, dimmed);
        buffer.end();
        const QPixmap copy = *face;
        m_faces.insert(key, face, face->width() * face->height() * 4);
        painter.drawPixmap(rect.topLeft() - QPointF(1, 1), copy);
        return;
    }
    painter.drawPixmap(rect.topLeft() - QPointF(1, 1), *face);
}

void CardPainter::paintShadow(QPainter &painter, const QRectF &stack, QSizeF cardSize, qreal strength)
{
    if (strength <= 0) {
        return;
    }
    prepare(painter, cardSize);
    const qreal blur = Style::ShadowBlur;
    if (m_shadow.isNull()) {
        const QSizeF size = cardSize + QSizeF(2 * blur, 2 * blur);
        m_shadow = QPixmap(qCeil(size.width() * m_scale), qCeil(size.height() * m_scale));
        m_shadow.setDevicePixelRatio(m_scale);
        m_shadow.fill(Qt::transparent);
        QPainter buffer(&m_shadow);
        buffer.setRenderHint(QPainter::Antialiasing);
        buffer.setPen(Qt::NoPen);
        constexpr int layers = 7;
        buffer.setBrush(QColor::fromRgbF(0, 0, 0, float(1 - std::pow(1 - Style::ShadowOpacity, 1.0 / layers))));
        for (int i = 0; i < layers; ++i) {
            const qreal inset = 2 * blur * i / layers;
            buffer.drawRoundedRect(QRectF(QPointF(0, 0), size).adjusted(inset, inset, -inset, -inset), blur, blur);
        }
    }
    // Keep the ends and stretch the uniform middle to the stack's height.
    const QRectF target = stack.adjusted(-blur, -blur, blur, blur).translated(0, Style::ShadowDrop);
    const qreal width = m_shadow.width();
    const qreal height = m_shadow.height();
    const qreal end = std::floor(height / 2) - 1;
    const qreal shown = end / m_scale;
    const qreal opacity = painter.opacity();
    painter.setOpacity(opacity * std::min<qreal>(1, strength));
    painter.drawPixmap(QRectF(target.topLeft(), QSizeF(target.width(), shown)), m_shadow, QRectF(0, 0, width, end));
    painter.drawPixmap(QRectF(target.left(), target.top() + shown, target.width(), target.height() - 2 * shown), m_shadow, QRectF(0, end, width, 1));
    painter.drawPixmap(QRectF(target.left(), target.bottom() - shown, target.width(), shown), m_shadow, QRectF(0, height - end, width, end));
    painter.setOpacity(opacity);
}

void paintHighlight(QPainter &painter, const QRectF &rect, const QColor &color, qreal strength)
{
    auto tone = color;
    painter.setPen(Qt::NoPen);
    tone.setAlphaF(float(.03 + .06 * strength));
    painter.setBrush(tone);
    painter.drawRoundedRect(rect, 3, 3);
    painter.setBrush(Qt::NoBrush);
    tone.setAlphaF(float(.1 + .22 * strength));
    painter.setPen(QPen(tone, 5));
    painter.drawRoundedRect(rect, 4, 4);
    tone.setAlphaF(float(.6 + .4 * strength));
    painter.setPen(QPen(tone, 2));
    painter.drawRoundedRect(rect, 3, 3);
}
}
