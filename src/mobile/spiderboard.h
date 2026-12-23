// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "spidergame.h"
#include "cardpainting.h"
#include <QPointF>
#include <QRectF>
#include <QVariantAnimation>
#include <QWidget>

namespace Mobile
{
class SpiderBoard final : public QWidget
{
    Q_OBJECT

public:
    explicit SpiderBoard(const Spider::Game &game, QWidget *parent = nullptr);

    void resetInteraction();
    void animateMove(const Spider::Position &other, Spider::Move move, std::optional<QPointF> drop = {}, bool reverse = false);
    void animateDeal();
    void showHint(Spider::Move move);

Q_SIGNALS:
    void moveRequested(Spider::Move move, std::optional<QPointF> drop);
    void invalidDestination();

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    struct Location {
        int column = -1;
        int row = -1;

        bool operator==(const Location &other) const
        {
            return column == other.column && row == other.row;
        }
    };

    struct Layout {
        std::array<QList<QRectF>, Spider::ColumnCount> cards;
        std::array<QRectF, Spider::ColumnCount> targets;
        QSizeF cardSize;
    };

    Layout layoutCards(const Spider::Position &position) const;
    QRectF stockOrigin(const Layout &layout) const;
    QPointF dragOrigin(const Layout &layout, int count) const;
    Location locate(QPointF point) const;
    bool selectable(Location location) const;
    void press(QPointF point);
    void move(QPointF point);
    void release(QPointF point);
    void cancelPress();
    void tap(Location location);
    void clearFeedback();
    void requestMove(Location from, int destination);

    const Spider::Game &m_game;
    Location m_blocker;
    Location m_wiggle;
    QVariantAnimation m_wiggleAnimation;
    CardPainter m_cards;
    CardMotion m_motion{this};
    qreal m_wiggleOffset = 0;
    Location m_pressed;
    QPointF m_pressPoint;
    QPointF m_pointer;
    bool m_pressActive = false;
    bool m_dragging = false;
    bool m_touchActive = false;
    std::optional<Spider::Move> m_hint;
};
}
