// SPDX-License-Identifier: GPL-2.0-or-later
#include "spiderboard.h"

#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QStyleHints>
#include <QTouchEvent>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace Mobile
{
namespace
{
constexpr qreal Gap = 2;
constexpr qreal Margin = 3;
constexpr int FooterSpacing = 4;
}

SpiderBoard::SpiderBoard(const Spider::Game &game, QLabel *completed, QPushButton *stock, QWidget *parent)
    : QWidget(parent)
    , m_game(game)
    , m_completed(completed)
    , m_stock(stock)
    , m_hintTicker([this](qreal elapsed) {
        m_hintElapsed += elapsed;
        if (m_hintElapsed > Style::Pulses * Style::PulsePeriod + Style::PulsePeriod + Style::PulseOffset) {
            m_hintTicker.stop();
        }
        update();
    })
{
    setObjectName(QStringLiteral("spiderBoard"));
    setAttribute(Qt::WA_AcceptTouchEvents);
    setAccessibleName(tr("Spider tableau"));
    setAttribute(Qt::WA_OpaquePaintEvent);

    // These are children of the board so that cards pass beneath them.
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addStretch(1);
    auto *footer = new QHBoxLayout;
    footer->setContentsMargins(6, 0, 6, 0);
    m_completed->setAttribute(Qt::WA_TransparentForMouseEvents);
    footer->addWidget(m_completed, 1);
    footer->addWidget(m_stock);
    layout->addLayout(footer);
    setMinimumHeight(120 + FooterSpacing + m_stock->minimumHeight());
}

qreal SpiderBoard::tableauHeight() const
{
    return height() - FooterSpacing - std::max(m_stock->sizeHint().height(), m_stock->minimumHeight());
}

SpiderBoard::Layout SpiderBoard::layoutCards(const Spider::Position &position) const
{
    Layout layout;
    const qreal space = tableauHeight();
    const qreal total = std::max(qreal(Spider::ColumnCount * 4), std::min(qreal(width()) - 2 * Margin, space * 2.55));
    const qreal stride = total / Spider::ColumnCount;
    const qreal left = (width() - total) / 2;
    const qreal cardWidth = stride - Gap;
    const qreal cardHeight = cardWidth * 1.44;
    layout.cardSize = {cardWidth, cardHeight};

    for (int column = 0; column < Spider::ColumnCount; ++column) {
        const auto &cards = position.columns[column];
        const qreal columnLeft = left + column * stride;
        layout.targets[column] = {columnLeft, 0, stride, qreal(height())};
        qreal down = 0;
        qreal up = 0;
        for (int row = 0; row + 1 < cards.size(); ++row) {
            (Spider::faceUp(cards[row]) ? up : down) += 1;
        }
        // Face-down cards give way first, so that ranks stay readable.
        const qreal available = std::max<qreal>(0, space - 2 * Margin - cardHeight) / cardHeight;
        const qreal downStrip = down > 0 ? std::clamp((available - up * Style::FaceUpStrip) / down, Style::TightFaceDownStrip, Style::FaceDownStrip) : 0;
        const qreal spread = down * downStrip + up * Style::FaceUpStrip;
        const qreal step = spread > available ? cardHeight * available / spread : cardHeight;
        QPointF point(columnLeft + Gap / 2, Margin);
        QList<CardStage::Placed> pile;
        for (auto card : cards) {
            pile.append({card, m_stage.aligned(point)});
            point.ry() += step * (Spider::faceUp(card) ? Style::FaceUpStrip : downStrip);
        }
        layout.cards.append(pile);
    }
    return layout;
}

QPointF SpiderBoard::centeredOn(const QWidget *widget) const
{
    const auto size = m_layout.cardSize;
    const auto center = QRectF(widget->geometry()).center();
    // The label is wide. Runs collect at its beginning, next to the count.
    const qreal x = widget == m_completed ? widget->x() + size.width() : center.x();
    return {x - size.width() / 2, center.y() - size.height() / 2};
}

void SpiderBoard::relayout()
{
    cancelPress();
    const auto previous = m_layout.cardSize;
    m_layout = layoutCards(m_game.position());
    if (m_stage.isMoving() && previous == m_layout.cardSize) {
        m_stage.change(m_layout.cards, {});
    } else {
        m_stage.place(m_layout.cards, m_layout.cardSize);
    }
}

QRectF SpiderBoard::cardRect(int column, int row) const
{
    return QRectF(m_layout.cards[column][row].point, m_layout.cardSize);
}

void SpiderBoard::paintEvent(QPaintEvent *event)
{
    QPainter painter(this);
    painter.setClipRect(event->rect());
    painter.fillRect(event->rect(), Style::Felt);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(Style::Slot, 1));
    for (const auto &target : m_layout.targets) {
        painter.drawRoundedRect(QRectF(m_stage.aligned({target.left() + Gap / 2, Margin}), m_layout.cardSize), 3, 3);
    }
    if (m_dragging) {
        // Beneath the dragged cards, but above the stationary ones.
        m_stage.paint(painter, [this](QPainter &under) {
            for (int column = 0; column < Spider::ColumnCount; ++column) {
                if (m_legal[column]) {
                    const int last = int(m_layout.cards[column].size()) - 1;
                    const auto rect = last < 0 ? QRectF(m_stage.aligned({m_layout.targets[column].left() + Gap / 2, Margin}), m_layout.cardSize)
                                               : cardRect(column, last);
                    under.setOpacity(column == m_dropColumn ? 1 : .38);
                    paintHighlight(under, rect, Style::Destination, column == m_dropColumn ? .8 : 0);
                }
            }
            under.setOpacity(1);
        });
    } else {
        m_stage.paint(painter);
    }
    paintHint(painter);
}

void SpiderBoard::paintHint(QPainter &painter)
{
    if (!m_hint || m_hint->isDeal()) {
        return;
    }
    paintHighlight(painter, m_stage.restingRect({m_hint->source, m_hint->row}), Style::Source, Style::pulse(m_hintElapsed));
    const int column = m_hint->destination;
    const int last = int(m_layout.cards[column].size()) - 1;
    const auto rect = last < 0 ? QRectF(m_stage.aligned({m_layout.targets[column].left() + Gap / 2, Margin}), m_layout.cardSize)
                               : cardRect(column, last);
    paintHighlight(painter, rect, Style::Destination, Style::pulse(m_hintElapsed - Style::PulseOffset));
}

Spot SpiderBoard::locate(QPointF point) const
{
    for (int column = 0; column < Spider::ColumnCount; ++column) {
        if (!m_layout.targets[column].contains(point)) {
            continue;
        }
        for (int row = int(m_layout.cards[column].size()) - 1; row >= 0; --row) {
            // The full column width is available even over the narrow gap.
            const auto rect = cardRect(column, row);
            if (point.y() >= rect.top() && point.y() <= rect.bottom()) {
                return {column, row};
            }
        }
        return {column, -1};
    }
    return {};
}

bool SpiderBoard::selectable(Spot spot) const
{
    return spot.pile >= 0 && spot.row >= m_game.position().movableFrom(spot.pile)
        && spot.row < m_game.position().columns[spot.pile].size();
}

int SpiderBoard::dropColumn(QPointF point) const
{
    const int column = locate(point).pile;
    if (column >= 0 && m_legal[column]) {
        return column;
    }
    // The finger may hold the stack near its edge.
    const auto held = m_stage.heldRect();
    const int covered = locate({held.center().x(), point.y()}).pile;
    return covered >= 0 && m_legal[covered] ? covered : column;
}

void SpiderBoard::press(QPointF point)
{
    Q_EMIT touched();
    clearHint();
    m_stage.setDimmed({});
    m_pressed = locate(point);
    m_pressPoint = point;
    m_pointer = point;
    m_pressActive = true;
    m_dropped = false;
    if (selectable(m_pressed)) {
        m_stage.hold(m_pressed);
    }
}

void SpiderBoard::move(QPointF point)
{
    if (!m_pressActive) {
        return;
    }
    m_pointer = point;
    // The cards follow from the first movement on, but it may still be a tap.
    m_stage.drag(point - m_pressPoint);
    if (!m_dragging && m_stage.isHolding()
        && (point - m_pressPoint).manhattanLength() >= QGuiApplication::styleHints()->startDragDistance()) {
        m_dragging = true;
        for (int column = 0; column < Spider::ColumnCount; ++column) {
            m_legal[column] = m_game.position().canApply({m_pressed.pile, m_pressed.row, column});
        }
    }
    if (m_dragging) {
        m_dropColumn = dropColumn(point);
    }
}

void SpiderBoard::release(QPointF point)
{
    if (!m_pressActive) {
        return;
    }
    move(point);
    const auto from = m_pressed;
    const int destination = m_dropColumn;
    const bool dragging = m_dragging;
    const bool tapped = !dragging && (point - m_pressPoint).manhattanLength() < QGuiApplication::styleHints()->startDragDistance();
    // The cards start back to their place, unless a move sends them on.
    cancelPress();

    if (dragging) {
        const Spider::Move action{from.pile, from.row, destination};
        if (m_game.position().canApply(action)) {
            m_dropped = true;
            Q_EMIT moveRequested(action);
        } else if (destination >= 0 && destination != from.pile) {
            Q_EMIT invalidDestination();
        }
    } else if (tapped) {
        tap(from);
    }
}

void SpiderBoard::tap(Spot spot)
{
    const auto &position = m_game.position();
    if (spot.row < 0 || !Spider::faceUp(position.columns[spot.pile][spot.row]) || position.won()) {
        return;
    }

    const int blocker = position.sequenceBlocker(spot.pile, spot.row);
    if (blocker >= 0) {
        m_stage.setDimmed({spot.pile, blocker});
    } else if (auto action = position.preferredMove(spot.pile, spot.row)) {
        Q_EMIT moveRequested(*action);
    } else {
        m_stage.shake(spot);
    }
}

void SpiderBoard::cancelPress()
{
    m_pressed = {};
    m_pressActive = false;
    m_dragging = false;
    m_dropColumn = -1;
    m_stage.release();
    update();
}

void SpiderBoard::resetInteraction()
{
    cancelPress();
    m_stage.setDimmed({});
    clearHint();
}

void SpiderBoard::animateMove(const Spider::Position &before, Spider::Move move, Direction direction)
{
    const bool undo = direction == Direction::Undo;
    // The game's positions on both sides of the move, in playing order.
    const auto &earlier = undo ? m_game.position() : before;
    const auto &later = undo ? before : m_game.position();
    m_layout = layoutCards(m_game.position());
    const auto stock = centeredOn(m_stock);
    const auto runs = centeredOn(m_completed);

    CardStage::Change change;
    change.reverse = direction != Direction::Play;
    change.travel = m_dropped ? Style::Drop : change.reverse ? Style::Undo : Style::Move;
    m_dropped = false;

    // Where everything lies before a complete run is taken away.
    auto placement = earlier;
    if (move.isDeal()) {
        for (int column = 0; column < Spider::ColumnCount; ++column) {
            placement.columns[column].append(Spider::Card(earlier.stock[column] | 64));
        }
    } else {
        placement.columns[move.destination].append(earlier.columns[move.source].sliced(move.row));
    }
    const auto intermediate = layoutCards(placement);

    for (int column = 0; column < Spider::ColumnCount; ++column) {
        if (!move.isDeal() && column != move.destination) {
            continue;
        }
        const int first = int(earlier.columns[column].size());
        const int remaining = int(later.columns[column].size());
        const int count = int(placement.columns[column].size());
        const qreal dealDelay = undo ? (Spider::ColumnCount - 1 - column) * Style::UndoDealStagger : column * Style::DealStagger;
        for (int row = std::min(first, remaining); row < count; ++row) {
            const Spot spot{column, row};
            const auto card = placement.columns[column][row];
            const bool collected = row >= remaining;
            const bool moved = row >= first;
            const Spot origin = moved && !move.isDeal() ? Spot{move.source, move.row + row - first} : spot;
            if (undo) {
                const qreal delay = (row - remaining) * Style::CollectStagger;
                if (moved && move.isDeal()) {
                    change.departures.append({spot, spot, card, m_stage.visiblePoint(spot).value_or(stock), stock, dealDelay, Style::DealTravel, {}, 0});
                } else if (collected) {
                    change.arrivals.append({origin, spot, runs, delay, Style::CollectTravel});
                } else if (moved) {
                    change.arrivals.append({origin, spot, runs});
                }
            } else if (collected) {
                // The ace lies on top and leaves first.
                CardStage::Departure departure{origin, spot, card, intermediate.cards[column][row].point, runs,
                                               (count - 1 - row) * Style::CollectStagger, Style::CollectTravel, {}, 0};
                if (moved && move.isDeal()) {
                    departure.origin = stock;
                    departure.originDelay = dealDelay;
                }
                change.departures.append(departure);
            } else if (move.isDeal()) {
                change.arrivals.append({spot, spot, stock, dealDelay, Style::DealTravel, true});
            } else {
                change.arrivals.append({spot, origin, runs});
            }
        }
    }
    m_stage.change(m_layout.cards, change);
}

void SpiderBoard::animateDeal()
{
    m_layout = layoutCards(m_game.position());
    CardStage::Change change;
    change.reverse = true;
    const auto stock = centeredOn(m_stock);
    int order = 0;
    for (int row = 0; row < 6; ++row) {
        for (int column = 0; column < Spider::ColumnCount; ++column) {
            if (row < m_layout.cards[column].size()) {
                change.arrivals.append({{column, row}, {}, stock, order++ * Style::NewDealStagger, Style::NewDealTravel, true});
            }
        }
    }
    m_stage.change(m_layout.cards, change);
}

void SpiderBoard::showHint(Spider::Move move)
{
    resetInteraction();
    m_hint = move;
    m_hintElapsed = 0;
    if (!move.isDeal()) {
        m_hintTicker.start();
    }
    update();
}

void SpiderBoard::clearHint()
{
    if (m_hint) {
        m_hint.reset();
        m_hintTicker.stop();
        update();
    }
}

bool SpiderBoard::event(QEvent *event)
{
    switch (event->type()) {
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd: {
        const auto &points = static_cast<QTouchEvent *>(event)->points();
        if (event->type() == QEvent::TouchBegin) {
            const auto *control = childAt(points.front().position().toPoint());
            if (control && !control->testAttribute(Qt::WA_TransparentForMouseEvents)) {
                // Let the stock button have it as a mouse event.
                event->ignore();
                return false;
            }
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
    case QEvent::Resize:
        relayout();
        break;
    case QEvent::WindowDeactivate:
    case QEvent::Hide:
        cancelPress();
        m_stage.finish();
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
