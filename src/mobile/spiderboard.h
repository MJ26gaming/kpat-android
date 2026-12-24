// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "spidergame.h"
#include "cardstage.h"
#include <QPointF>
#include <QRectF>
#include <QWidget>
#include <optional>

class QLabel;
class QPushButton;

namespace Mobile
{
class SpiderBoard final : public QWidget
{
    Q_OBJECT

public:
    // The row below the tableau shows the completed runs and the stock.
    // Cards leave the stock from there and complete runs go there.
    SpiderBoard(const Spider::Game &game, QLabel *completed, QPushButton *stock, QWidget *parent = nullptr);

    void resetInteraction();
    // The game has already made, undone or redone this move.
    enum class Direction { Play, Undo, Redo };
    void animateMove(const Spider::Position &before, Spider::Move move, Direction direction = Direction::Play);
    void animateDeal();
    // Marks both ends of a move without moving any card.
    void showHint(Spider::Move move);
    void clearHint();
    std::optional<Spider::Move> shownHint() const { return m_hint; }
    const CardStage &stage() const { return m_stage; }
    QRectF cardRect(int column, int row) const;

Q_SIGNALS:
    void moveRequested(Spider::Move move);
    void invalidDestination();
    void touched();

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    struct Layout {
        CardStage::Scene cards;
        std::array<QRectF, Spider::ColumnCount> targets;
        QSizeF cardSize;
    };

    qreal tableauHeight() const;
    Layout layoutCards(const Spider::Position &position) const;
    QPointF centeredOn(const QWidget *widget) const;
    void relayout();
    Spot locate(QPointF point) const;
    bool selectable(Spot spot) const;
    int dropColumn(QPointF point) const;
    void press(QPointF point);
    void move(QPointF point);
    void release(QPointF point);
    void cancelPress();
    void tap(Spot spot);
    void paintHint(QPainter &painter);

    const Spider::Game &m_game;
    QLabel *m_completed;
    QPushButton *m_stock;
    CardStage m_stage{this};
    Layout m_layout;
    Spot m_pressed;
    QPointF m_pressPoint;
    QPointF m_pointer;
    bool m_pressActive = false;
    bool m_dragging = false;
    bool m_dropped = false;
    bool m_touchActive = false;
    std::array<bool, Spider::ColumnCount> m_legal{};
    int m_dropColumn = -1;
    std::optional<Spider::Move> m_hint;
    qreal m_hintElapsed = 0;
    FrameTicker m_hintTicker;
};
}
