// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "cardpainting.h"
#include "frameclock.h"
#include "motionstyle.h"

#include <QList>
#include <QPointF>
#include <functional>
#include <optional>

class QWidget;

namespace Mobile
{
struct Spot {
    int pile = -1;
    int row = -1;

    bool operator==(const Spot &other) const { return pile == other.pile && row == other.row; }
    bool operator!=(const Spot &other) const { return !(*this == other); }
};

// Where the cards of a board are drawn. The game has always applied a move
// already: the stage only moves the cards from where they are seen to where
// they now belong. Nothing here feeds back into the game.
class CardStage
{
public:
    struct Placed {
        Card card;
        QPointF point;
    };
    using Scene = QList<QList<Placed>>;

    // A card that changes piles or enters the board.
    struct Arrival {
        Spot to;
        Spot from; // Before the change.
        QPointF origin; // Used if no card is visible at "from".
        qreal delay = 0;
        qreal travel = 0; // By default all cards travel together.
        bool dealt = false; // Comes face down out of the stock.
    };

    // A card that leaves the board, after first going to "via".
    struct Departure {
        Spot from;
        Spot key; // Where a later change can pick it up again.
        Card card;
        QPointF via;
        QPointF out;
        qreal delay = 0;
        qreal travel = 0;
        std::optional<QPointF> origin; // Dealt cards that complete a run.
        qreal originDelay = 0;
    };

    struct Change {
        Style::Travel travel = Style::Move;
        QList<Arrival> arrivals;
        QList<Departure> departures;
        bool reverse = false; // Undo or redo replaces departing cards.
    };

    explicit CardStage(QWidget *board);

    // Cards rest on whole display pixels. Only their movement is fractional.
    QPointF aligned(QPointF point) const;

    // Show the scene at once.
    void place(const Scene &scene, QSizeF cardSize);
    // Move there from what is visible now.
    void change(const Scene &scene, const Change &change);
    // The change that takes a deck without duplicate cards to the scene.
    Change difference(const Scene &scene) const;
    void finish();
    bool isMoving() const;

    // Let the cards from this row on follow the finger.
    void hold(Spot spot);
    void drag(QPointF offset);
    void release();
    bool isHolding() const { return m_held.pile >= 0; }
    QRectF heldRect() const;

    void shake(Spot spot);
    void setDimmed(Spot spot);

    QSizeF cardSize() const { return m_size; }
    // Resting place of the cards from this row on.
    QRectF restingRect(Spot spot) const;
    // Where a card is drawn now.
    std::optional<QPointF> visiblePoint(Spot spot) const;
    // Cards drawn now, including those that are leaving.
    int visibleCount() const;

    // The callback paints between the resting and the moving cards.
    void paint(QPainter &painter, const std::function<void(QPainter &)> &between = {});

private:
    struct Sprite {
        Card card = 0;
        QPointF from;
        QPointF target;
        qreal start = 0;
        qreal travel = 0;
        bool raised = false;
        bool waiting = false; // Not visible until it starts.
        qreal shadow = 0; // Strength when the movement started.
        int group = 0;
        bool shownUp = false; // Face before the flip.
        qreal flipStart = 0;
        qreal flipTime = 0;
    };

    struct Leaving {
        Sprite sprite;
        Spot key;
        QPointF out;
        qreal start;
        qreal travel;
    };

    qreal progress(const Sprite &sprite) const;
    bool isHeld(Spot spot) const { return isHolding() && spot.pile == m_held.pile && spot.row >= m_held.row; }
    bool isHidden(const Sprite &sprite) const { return sprite.waiting && m_now < sprite.start; }
    QPointF position(const Sprite &sprite, bool held = false) const;
    QPointF position(const Leaving &leaving) const;
    qreal shadow(const Sprite &sprite, bool held) const;
    const Sprite *sprite(Spot spot) const;
    void flip(Sprite &sprite, bool up, qreal delay, qreal duration);
    void draw(QPainter &painter, const Sprite &sprite, QPointF point, bool dimmed);
    void restart();
    void advance(qreal elapsed);

    QWidget *m_board;
    CardPainter m_cards;
    FrameTicker m_ticker;
    QSizeF m_size;
    QList<QList<Sprite>> m_piles;
    QList<Leaving> m_leaving;
    qreal m_now = 0;
    int m_group = 0;
    QRectF m_painted;
    Spot m_held;
    QPointF m_dragOffset;
    qreal m_lift = 0;
    Spot m_shaken;
    qreal m_shakeStart = 0;
    Spot m_dimmed;
};
}
