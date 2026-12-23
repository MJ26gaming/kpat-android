// SPDX-License-Identifier: GPL-2.0-or-later
#include "spiderboard.h"
#include "cardpainting.h"

#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QStyleHints>
#include <QTouchEvent>
#include <algorithm>
#include <cmath>

namespace Mobile
{
namespace
{
const QColor Felt("#145139");
const QColor Highlight("#f7d37a");
constexpr qreal DragSpacing = .34;

}

SpiderBoard::SpiderBoard(const Spider::Game &game, QWidget *parent)
    : QWidget(parent)
    , m_game(game)
{
    setObjectName(QStringLiteral("spiderBoard"));
    setAttribute(Qt::WA_AcceptTouchEvents);
    setAccessibleName(tr("Spider tableau"));
    setMinimumHeight(120);
    setAttribute(Qt::WA_OpaquePaintEvent);
    m_wiggleAnimation.setDuration(260);
    m_wiggleAnimation.setKeyValues({{0.0, 0.0}, {0.17, -5.0}, {0.35, 5.0}, {0.55, -3.0}, {0.75, 3.0}, {1.0, 0.0}});
    connect(&m_wiggleAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_wiggleOffset = value.toReal();
        update();
    });
}

SpiderBoard::Layout SpiderBoard::layoutCards(const Spider::Position &position) const
{
    Layout layout;
    constexpr qreal gap = 2;
    constexpr qreal margin = 4;
    const qreal total = std::max(qreal(Spider::ColumnCount * 4), std::min(qreal(width()) - 2 * margin, height() * 2.55));
    const qreal stride = total / Spider::ColumnCount;
    const qreal left = (width() - total) / 2;
    const qreal cardWidth = stride - gap;
    const qreal cardHeight = cardWidth * 1.44;
    layout.cardSize = {cardWidth, cardHeight};

    for (int column = 0; column < Spider::ColumnCount; ++column) {
        const auto &cards = position.columns[column];
        const qreal columnLeft = left + column * stride;
        const qreal x = columnLeft + gap / 2;
        layout.targets[column] = {columnLeft, 0, stride, qreal(height())};
        qreal spread = 0;
        for (int row = 0; row + 1 < cards.size(); ++row) {
            spread += Spider::faceUp(cards[row]) ? .44 : .23;
        }
        const qreal available = std::max(qreal(0), height() - 2 * margin - cardHeight);
        const qreal step = spread > 0 ? std::min(cardHeight, available / spread) : 0;
        qreal y = margin;
        for (auto card : cards) {
            layout.cards[column].append(QRectF(x, y, cardWidth, cardHeight));
            y += step * (Spider::faceUp(card) ? .44 : .23);
        }
    }
    return layout;
}

void SpiderBoard::paintEvent(QPaintEvent *event)
{
    QPainter painter(this);
    painter.fillRect(rect(), Felt);
    painter.setRenderHint(QPainter::Antialiasing);
    const auto &position = m_game.position();
    const auto layout = layoutCards(position);
    const auto target = m_dragging ? locate(m_pointer).column : -1;

    for (int column = 0; column < Spider::ColumnCount; ++column) {
        if (!event->rect().intersects(layout.targets[column].toAlignedRect().adjusted(-6, 0, 6, 0))) {
            continue;
        }
        const bool destination = m_hint && m_hint->destination == column;
        const bool legalDrop = target == column && position.canApply({m_pressed.column, m_pressed.row, target});
        if (destination || legalDrop) {
            painter.fillRect(layout.targets[column].adjusted(1, 1, -1, -1), QColor(255, 236, 170, 45));
        }

        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(destination || legalDrop ? Highlight : QColor("#5f8d76"), 1));
        painter.drawRoundedRect(QRectF(layout.targets[column].left() + 1, 4, layout.cardSize.width(), layout.cardSize.height()), 3, 3);

        const auto &cards = position.columns[column];
        for (int row = 0; row < cards.size(); ++row) {
            if (m_dragging && column == m_pressed.column && row >= m_pressed.row) {
                break;
            }
            if (m_motion.hides(column, row)) {
                break;
            }
            const bool hinted = m_hint && column == m_hint->source && row >= m_hint->row;
            const bool blocked = column == m_blocker.column && row >= m_blocker.row;
            auto rect = layout.cards[column][row];
            if (column == m_wiggle.column && row >= m_wiggle.row) {
                rect.translate(m_wiggleOffset, 0);
            }
            if (event->rect().intersects(rect.toAlignedRect().adjusted(-2, -2, 2, 2))) {
                m_cards.paint(painter, rect, cards[row], hinted, blocked);
            }
        }
    }
    m_motion.paint(painter, m_cards);
    if (m_dragging) {
        const auto &cards = position.columns[m_pressed.column];
        const int count = int(cards.size()) - m_pressed.row;
        QPointF origin = dragOrigin(layout, count);
        for (int row = 0; row < count; ++row) {
            m_cards.paint(painter, QRectF(origin, layout.cardSize), cards[m_pressed.row + row], true);
            origin.ry() += layout.cardSize.height() * DragSpacing;
        }
    }
}

QPointF SpiderBoard::dragOrigin(const Layout &layout, int count) const
{
    const auto size = layout.cardSize;
    const qreal x = std::clamp(m_pointer.x() - size.width() / 2, 0.0, std::max(0.0, width() - size.width()));
    const qreal y = std::max(0.0, m_pointer.y() - size.height() * (1 + (count - 1) * DragSpacing) - 18);
    return {x, y};
}

SpiderBoard::Location SpiderBoard::locate(QPointF point) const
{
    const auto layout = layoutCards(m_game.position());
    for (int column = 0; column < Spider::ColumnCount; ++column) {
        if (!layout.targets[column].contains(point)) {
            continue;
        }
        const auto &rects = layout.cards[column];
        for (int row = int(rects.size()) - 1; row >= 0; --row) {
            // The full column width is available even over the narrow gap.
            if (point.y() >= rects[row].top() && point.y() <= rects[row].bottom()) {
                return {column, row};
            }
        }
        return {column, -1};
    }
    return {};
}

bool SpiderBoard::selectable(Location location) const
{
    return location.column >= 0 && location.row >= m_game.position().movableFrom(location.column)
        && location.row < m_game.position().columns[location.column].size();
}

void SpiderBoard::press(QPointF point)
{
    m_motion.clear();
    clearFeedback();
    m_hint.reset();
    m_pressed = locate(point);
    m_pressPoint = point;
    m_pointer = point;
    m_pressActive = true;
    update();
}

void SpiderBoard::move(QPointF point)
{
    if (!m_pressActive) {
        return;
    }
    m_pointer = point;
    if (!m_dragging && (point - m_pressPoint).manhattanLength() >= QGuiApplication::styleHints()->startDragDistance()) {
        m_dragging = selectable(m_pressed);
    }
    if (m_dragging) {
        update();
    }
}

void SpiderBoard::release(QPointF point)
{
    if (!m_pressActive) {
        return;
    }
    const auto from = m_pressed;
    const auto to = locate(point);
    const bool dragging = m_dragging;
    cancelPress();

    if (dragging) {
        requestMove(from, to.column);
    } else if (from == to && (point - m_pressPoint).manhattanLength() < QGuiApplication::styleHints()->startDragDistance()) {
        tap(to);
    }
    update();
}

void SpiderBoard::tap(Location location)
{
    if (location.row < 0 || !Spider::faceUp(m_game.position().columns[location.column][location.row]) || m_game.position().won()) {
        return;
    }

    const auto &position = m_game.position();
    const int blocker = position.sequenceBlocker(location.column, location.row);
    if (blocker >= 0) {
        m_blocker = {location.column, blocker};
    } else if (auto action = position.preferredMove(location.column, location.row)) {
        Q_EMIT moveRequested(*action, std::nullopt);
    } else {
        m_wiggle = location;
        m_wiggleAnimation.start();
    }
}

void SpiderBoard::clearFeedback()
{
    m_wiggleAnimation.stop();
    m_wiggleOffset = 0;
    m_wiggle = {};
    m_blocker = {};
}

void SpiderBoard::requestMove(Location from, int destination)
{
    const Spider::Move action{from.column, from.row, destination};
    const auto &position = m_game.position();
    const auto layout = layoutCards(position);
    const auto &cards = position.columns[from.column];
    QPointF origin = dragOrigin(layout, cards.size() - from.row);
    if (position.canApply(action)) {
        Q_EMIT moveRequested(action, origin);
        return;
    }
    if (destination >= 0 && destination != from.column) {
        Q_EMIT invalidDestination();
    }
    for (int row = from.row; row < cards.size(); ++row) {
        m_motion.add(cards[row], QRectF(origin, layout.cardSize), layout.cards[from.column][row], from.column, row);
        origin.ry() += layout.cardSize.height() * DragSpacing;
    }
    m_motion.start(150, true);
}

void SpiderBoard::cancelPress()
{
    m_pressed = {};
    m_pressActive = false;
    m_dragging = false;
    update();
}

void SpiderBoard::resetInteraction()
{
    cancelPress();
    m_motion.clear();
    clearFeedback();
    m_hint.reset();
}

QRectF SpiderBoard::stockOrigin(const Layout &layout) const
{
    const auto right = layout.targets.back().right();
    return QRectF(QPointF(right - layout.cardSize.width(), -layout.cardSize.height() / 2), layout.cardSize);
}

void SpiderBoard::animateMove(const Spider::Position &other, Spider::Move move, std::optional<QPointF> drop, bool reverse)
{
    m_motion.clear();
    const auto &before = reverse ? m_game.position() : other;
    const auto &after = reverse ? other : m_game.position();
    const auto source = layoutCards(before);
    const auto final = layoutCards(after);
    auto placement = before;
    if (move.isDeal()) {
        for (int column = 0; column < Spider::ColumnCount; ++column) {
            placement.columns[column].append(Spider::Card(before.stock[column] | 64));
        }
    } else {
        placement.columns[move.destination].append(before.columns[move.source].sliced(move.row));
    }
    const auto intermediate = layoutCards(placement);

    for (int column = 0; column < Spider::ColumnCount; ++column) {
        if (!move.isDeal() && column != move.destination) {
            continue;
        }
        const int first = int(before.columns[column].size());
        const int delay = move.isDeal() ? (reverse ? 9 - column : column) * 19 : 0;
        // Keep the rest of a completed run visible until its last card arrives.
        if (!reverse) {
            for (int row = after.columns[column].size(); row < first; ++row) {
                const auto &rect = source.cards[column][row];
                m_motion.add(before.columns[column][row], rect, rect, column, row, delay, true);
            }
        }
        for (int row = first; row < placement.columns[column].size(); ++row) {
            const bool collected = row >= after.columns[column].size();
            const int sourceRow = move.row + row - first;
            auto from = move.isDeal() ? stockOrigin(source) : source.cards[move.source][sourceRow];
            if (drop) {
                from.moveTopLeft(*drop + QPointF(0, (row - first) * source.cardSize.height() * DragSpacing));
            }
            const auto target = collected ? intermediate.cards[column][row] : final.cards[column][row];
            const auto card = placement.columns[column][row];
            if (reverse) {
                m_motion.add(card, target, from, move.source, sourceRow, delay, move.isDeal());
            } else {
                m_motion.add(card, from, target, column, row, delay, collected);
            }
        }
    }
    m_motion.start(drop ? 140 : move.isDeal() ? 250 : 215, drop.has_value());
}

void SpiderBoard::animateDeal()
{
    m_motion.clear();
    const auto &position = m_game.position();
    const auto layout = layoutCards(position);
    for (int row = 0; row < 6; ++row) {
        for (int column = 0; column < Spider::ColumnCount; ++column) {
            if (row < position.columns[column].size()) {
                m_motion.add(position.columns[column][row], stockOrigin(layout), layout.cards[column][row], column, row,
                             (row * Spider::ColumnCount + column) * 9);
            }
        }
    }
    m_motion.start(260);
}

void SpiderBoard::showHint(Spider::Move move)
{
    resetInteraction();
    m_hint = move;
}

bool SpiderBoard::event(QEvent *event)
{
    switch (event->type()) {
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd: {
        const auto &points = static_cast<QTouchEvent *>(event)->points();
        if (event->type() == QEvent::TouchBegin) {
            m_touchActive = points.size() == 1;
            if (m_touchActive) {
                press(points.front().position());
            }
        } else if (m_touchActive && points.size() == 1) {
            if (event->type() == QEvent::TouchEnd) {
                release(points.front().position());
                m_touchActive = false;
            } else {
                move(points.front().position());
            }
        } else {
            m_touchActive = false;
            cancelPress();
        }
        event->accept();
        return true;
    }
    case QEvent::WindowDeactivate:
    case QEvent::Hide:
    case QEvent::Resize:
        m_motion.clear();
        [[fallthrough]];
    case QEvent::TouchCancel:
    case QEvent::UngrabMouse:
        m_touchActive = false;
        cancelPress();
        break;
    default:
        break;
    }
    return QWidget::event(event);
}

void SpiderBoard::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        press(event->position());
    }
}

void SpiderBoard::mouseMoveEvent(QMouseEvent *event)
{
    move(event->position());
}

void SpiderBoard::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        release(event->position());
    }
}
}
