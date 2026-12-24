// SPDX-License-Identifier: GPL-2.0-or-later
#include "cardstage.h"

#include <QHash>
#include <QPainter>
#include <QWidget>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace Mobile
{
namespace
{
constexpr int Face = 63; // Rank and suit without the side that is up.

// Whole display pixels keep the cards of a stack at a constant distance.
QPointF snapped(QPointF offset, qreal scale)
{
    return {std::round(offset.x() * scale) / scale, std::round(offset.y() * scale) / scale};
}

qreal distance(QPointF from, QPointF to)
{
    return std::hypot(to.x() - from.x(), to.y() - from.y());
}
}

CardStage::CardStage(QWidget *board)
    : m_board(board)
    , m_ticker([this](qreal elapsed) { advance(elapsed); })
{
}

QPointF CardStage::aligned(QPointF point) const
{
    return snapped(point, m_board->devicePixelRatioF());
}

void CardStage::place(const Scene &scene, QSizeF cardSize)
{
    m_size = cardSize;
    m_piles.clear();
    for (const auto &cards : scene) {
        QList<Sprite> pile;
        for (const auto &placed : cards) {
            Sprite sprite;
            sprite.card = placed.card;
            sprite.from = sprite.target = placed.point;
            sprite.shownUp = faceUp(placed.card);
            pile.append(sprite);
        }
        m_piles.append(pile);
    }
    finish();
}

void CardStage::change(const Scene &scene, const Change &change)
{
    ++m_group;
    const auto leaving = m_leaving;
    // The visible card at a spot, or one that was leaving from there.
    const auto find = [this, &leaving](Spot spot, Card card) -> std::optional<Sprite> {
        if (const auto *known = sprite(spot)) {
            auto copy = *known;
            copy.shadow = shadow(*known, isHeld(spot));
            copy.from = position(*known, isHeld(spot));
            return copy;
        }
        for (const auto &other : leaving) {
            if (other.key == spot && ((other.sprite.card ^ card) & Face) == 0) {
                auto copy = other.sprite;
                copy.from = position(other);
                copy.shadow = 0;
                return copy;
            }
        }
        return std::nullopt;
    };

    // One duration for the whole stack and for the columns that respace.
    qreal farthest = 0;
    for (const auto &arrival : change.arrivals) {
        if (arrival.travel <= 0) {
            const auto card = scene[arrival.to.pile][arrival.to.row];
            const auto source = find(arrival.from, card.card);
            farthest = std::max(farthest, distance(source ? source->from : arrival.origin, card.point));
        }
    }
    for (const auto &departure : change.departures) {
        if (const auto source = find(departure.from, departure.card)) {
            farthest = std::max(farthest, distance(source->from, departure.via));
        }
    }
    const qreal together = Style::travelTime(change.travel, farthest);

    QList<int> collecting;
    qreal arrived = 0;
    QList<Leaving> departing;
    for (const auto &departure : change.departures) {
        Leaving next;
        auto source = find(departure.from, departure.card);
        if (source && isHidden(*source)) {
            continue;
        }
        if (source) {
            next.sprite = *source;
            const bool moves = distance(source->from, departure.via) > .01;
            next.sprite.start = m_now;
            next.sprite.travel = moves ? together : 0;
        } else if (departure.origin) {
            next.sprite.from = *departure.origin;
            next.sprite.start = m_now + departure.originDelay;
            next.sprite.travel = Style::DealTravel;
            next.sprite.waiting = true;
        } else {
            continue;
        }
        next.sprite.card = departure.card;
        next.sprite.target = departure.via;
        next.sprite.group = m_group;
        next.sprite.raised = true;
        next.key = departure.key;
        next.out = departure.out;
        next.travel = departure.travel;
        next.start = departure.delay;
        arrived = std::max(arrived, next.sprite.start + next.sprite.travel);
        departing.append(next);
        if (!collecting.contains(departure.key.pile)) {
            collecting.append(departure.key.pile);
        }
    }
    for (auto &next : departing) {
        // A run is collected as soon as its last card has landed.
        next.start += std::max(arrived, m_now);
    }

    QHash<int, Arrival> arrivals;
    const auto key = [](Spot spot) { return spot.pile * 256 + spot.row; };
    for (const auto &arrival : change.arrivals) {
        arrivals.insert(key(arrival.to), arrival);
    }

    QList<QList<Sprite>> next;
    QList<Spot> claimed;
    for (int pile = 0; pile < scene.size(); ++pile) {
        QList<Sprite> cards;
        for (int row = 0; row < scene[pile].size(); ++row) {
            const auto &placed = scene[pile][row];
            const Spot spot{pile, row};
            const bool up = faceUp(placed.card);
            Sprite card;
            const auto it = arrivals.constFind(key(spot));
            if (it != arrivals.cend()) {
                const auto source = find(it->from, placed.card);
                const bool visible = source && !isHidden(*source);
                if (visible) {
                    card = *source;
                    claimed.append(it->from);
                } else {
                    card.from = it->origin;
                    card.waiting = true;
                    card.shownUp = up && !it->dealt;
                    card.flipTime = 0;
                }
                card.waiting = card.waiting && !visible;
                card.target = placed.point;
                card.start = m_now + it->delay;
                card.travel = it->travel > 0 ? it->travel : together;
                card.raised = true;
                card.group = m_group;
                if (!visible && it->dealt && up) {
                    card.flipStart = card.start + card.travel * Style::DealFlipStart;
                    card.flipTime = card.travel * (1 - Style::DealFlipStart);
                } else if (visible && faceUp(source->card) != up) {
                    flip(card, up, it->delay, Style::Flip);
                }
            } else if (const auto *known = sprite(spot)) {
                card = *known;
                if (faceUp(known->card) != up) {
                    const qreal delay = !up ? 0 : collecting.contains(pile) ? arrived - m_now + Style::RevealDelay : Style::RevealDelay;
                    flip(card, up, std::max<qreal>(0, delay), Style::Flip);
                }
                if (isHeld(spot) || distance(known->target, placed.point) > .01) {
                    if (isHidden(*known)) {
                        card.target = placed.point;
                    } else {
                        card.from = position(*known, isHeld(spot));
                        card.target = placed.point;
                        card.start = m_now;
                        card.travel = together;
                    }
                }
            } else {
                card.from = card.target = placed.point;
                card.shownUp = up;
            }
            card.card = placed.card;
            cards.append(card);
        }
        next.append(cards);
    }

    if (change.reverse) {
        m_leaving.clear();
    } else {
        m_leaving.removeIf([&claimed](const Leaving &other) { return claimed.contains(other.key); });
    }
    m_leaving.append(departing);
    m_piles = std::move(next);
    m_held = {};
    m_dragOffset = {};
    m_shaken = {};
    m_dimmed = {};
    restart();
    m_board->update();
}

CardStage::Change CardStage::difference(const Scene &scene) const
{
    QHash<int, Spot> known;
    for (int pile = 0; pile < m_piles.size(); ++pile) {
        for (int row = 0; row < m_piles[pile].size(); ++row) {
            known.insert(m_piles[pile][row].card & Face, {pile, row});
        }
    }
    Change change;
    for (int pile = 0; pile < scene.size(); ++pile) {
        for (int row = 0; row < scene[pile].size(); ++row) {
            const auto from = known.value(scene[pile][row].card & Face, {pile, row});
            if (from != Spot{pile, row}) {
                change.arrivals.append({{pile, row}, from, scene[pile][row].point});
            }
        }
    }
    return change;
}

void CardStage::finish()
{
    for (auto &pile : m_piles) {
        for (auto &sprite : pile) {
            sprite.from = sprite.target;
            sprite.travel = 0;
            sprite.start = m_now;
            sprite.raised = sprite.waiting = false;
            sprite.shadow = 0;
            sprite.shownUp = faceUp(sprite.card);
            sprite.flipTime = 0;
        }
    }
    m_leaving.clear();
    m_held = {};
    m_dragOffset = {};
    m_lift = 0;
    m_shaken = {};
    m_painted = {};
    m_ticker.stop();
    m_board->update();
}

bool CardStage::isMoving() const
{
    return m_ticker.isActive();
}

void CardStage::hold(Spot spot)
{
    if (!sprite(spot)) {
        return;
    }
    auto &pile = m_piles[spot.pile];
    for (int row = spot.row; row < pile.size(); ++row) {
        // Catch cards that are still moving where they are.
        pile[row].from = position(pile[row]);
        pile[row].waiting = false;
    }
    m_held = spot;
    m_dragOffset = {};
    m_lift = 0;
    restart();
    m_board->update();
}

void CardStage::drag(QPointF offset)
{
    if (isHolding() && offset != m_dragOffset) {
        m_dragOffset = offset;
        m_board->update();
    }
}

void CardStage::release()
{
    if (!isHolding()) {
        return;
    }
    ++m_group;
    auto &pile = m_piles[m_held.pile];
    const auto &first = pile[m_held.row];
    const qreal travel = Style::travelTime(Style::Return, distance(position(first, true), first.target));
    for (int row = m_held.row; row < pile.size(); ++row) {
        auto &card = pile[row];
        card.from = position(card, true);
        card.start = m_now;
        card.travel = distance(card.from, card.target) > .01 ? travel : 0;
        card.shadow = m_lift;
        card.raised = true;
        card.group = m_group;
    }
    m_held = {};
    m_dragOffset = {};
    restart();
    m_board->update();
}

QRectF CardStage::heldRect() const
{
    if (!isHolding()) {
        return {};
    }
    const auto &pile = m_piles[m_held.pile];
    return QRectF(position(pile[m_held.row], true), m_size) | QRectF(position(pile.back(), true), m_size);
}

void CardStage::shake(Spot spot)
{
    m_shaken = spot;
    m_shakeStart = m_now;
    restart();
}

void CardStage::setDimmed(Spot spot)
{
    if (m_dimmed != spot) {
        m_dimmed = spot;
        m_board->update();
    }
}

QRectF CardStage::restingRect(Spot spot) const
{
    if (!sprite(spot)) {
        return {};
    }
    const auto &pile = m_piles[spot.pile];
    return QRectF(pile[spot.row].target, m_size) | QRectF(pile.back().target, m_size);
}

std::optional<QPointF> CardStage::visiblePoint(Spot spot) const
{
    const auto *card = sprite(spot);
    return card && !isHidden(*card) ? std::optional{position(*card, isHeld(spot))} : std::nullopt;
}

int CardStage::visibleCount() const
{
    int count = 0;
    for (const auto &pile : m_piles) {
        count += int(std::count_if(pile.cbegin(), pile.cend(), [this](const Sprite &card) { return !isHidden(card); }));
    }
    return count + int(std::count_if(m_leaving.cbegin(), m_leaving.cend(), [this](const Leaving &card) { return !isHidden(card.sprite); }));
}

const CardStage::Sprite *CardStage::sprite(Spot spot) const
{
    return spot.pile >= 0 && spot.pile < m_piles.size() && spot.row >= 0 && spot.row < m_piles[spot.pile].size()
        ? &m_piles[spot.pile][spot.row] : nullptr;
}

qreal CardStage::progress(const Sprite &sprite) const
{
    return sprite.travel > 0 ? std::clamp<qreal>((m_now - sprite.start) / sprite.travel, 0, 1) : 1;
}

QPointF CardStage::position(const Sprite &sprite, bool held) const
{
    if (held) {
        return sprite.from + m_dragOffset;
    }
    return sprite.target + (sprite.from - sprite.target) * (1 - Style::decelerate(progress(sprite)));
}

QPointF CardStage::position(const Leaving &leaving) const
{
    if (m_now <= leaving.start) {
        return position(leaving.sprite);
    }
    const qreal t = std::min<qreal>(1, (m_now - leaving.start) / leaving.travel);
    // Runs gather speed gently, since they start from rest.
    const qreal eased = t * t * (3 - 2 * t);
    return leaving.sprite.target + (leaving.out - leaving.sprite.target) * eased;
}

qreal CardStage::shadow(const Sprite &sprite, bool held) const
{
    if (held) {
        return m_lift;
    }
    const qreal t = progress(sprite);
    return sprite.raised && t < 1 ? std::max(sprite.shadow * (1 - t), .8 * std::sin(M_PI * t)) : 0;
}

void CardStage::flip(Sprite &sprite, bool up, qreal delay, qreal duration)
{
    // Continue from the side that is visible.
    if (sprite.flipTime <= 0 || m_now >= sprite.flipStart + sprite.flipTime / 2) {
        sprite.shownUp = faceUp(sprite.card);
    }
    sprite.flipStart = m_now + delay;
    sprite.flipTime = sprite.shownUp == up ? 0 : duration;
}

void CardStage::restart()
{
    // The next frame must also clear the places that the cards leave.
    m_painted = QRectF(m_board->rect());
    m_ticker.start();
}

void CardStage::advance(qreal elapsed)
{
    m_now += elapsed;
    QRectF bounds;
    bool active = false;
    const qreal before = m_now - elapsed;
    const auto include = [&](QPointF point) { bounds |= QRectF(point, m_size); };
    for (int pile = 0; pile < m_piles.size(); ++pile) {
        for (int row = 0; row < m_piles[pile].size(); ++row) {
            const auto &card = m_piles[pile][row];
            const qreal end = std::max(card.travel > 0 ? card.start + card.travel : before, card.flipTime > 0 ? card.flipStart + card.flipTime : before);
            const bool held = isHeld({pile, row}) && m_lift < 1;
            const bool shaken = m_shaken.pile == pile && row >= m_shaken.row;
            if (end > before || held || shaken) {
                active = true;
                if (!isHidden(card)) {
                    include(position(card, isHeld({pile, row})));
                }
            }
        }
    }
    for (const auto &card : std::as_const(m_leaving)) {
        active = true;
        if (!isHidden(card.sprite)) {
            include(position(card));
        }
    }
    m_leaving.removeIf([this](const Leaving &card) { return m_now >= card.start + card.travel; });
    if (isHolding()) {
        m_lift = std::min<qreal>(1, m_lift + elapsed / Style::Lift);
    }
    if (m_shaken.pile >= 0 && m_now >= m_shakeStart + Style::Shake) {
        m_shaken = {};
    }
    const qreal margin = Style::ShadowBlur + Style::ShadowDrop + 2;
    if (!bounds.isNull()) {
        bounds.adjust(-margin, -margin, margin, margin);
    }
    m_board->update((bounds | m_painted).toAlignedRect());
    m_painted = bounds;
    if (!active) {
        m_ticker.stop();
    }
}

void CardStage::draw(QPainter &painter, const Sprite &sprite, QPointF point, bool dimmed)
{
    const QRectF rect(point, m_size);
    const qreal t = sprite.flipTime > 0 ? std::clamp<qreal>((m_now - sprite.flipStart) / sprite.flipTime, 0, 1) : 1;
    if (t >= 1) {
        m_cards.paint(painter, rect, sprite.card, dimmed);
        return;
    }
    const bool up = t < .5 ? sprite.shownUp : faceUp(sprite.card);
    const auto card = up ? Card(sprite.card | 64) : Card(sprite.card & Face);
    if (t <= 0) {
        m_cards.paint(painter, rect, card, dimmed);
        return;
    }
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.translate(rect.center().x(), 0);
    painter.scale(std::max(.02, std::abs(std::cos(M_PI * t))), 1);
    painter.translate(-rect.center().x(), 0);
    m_cards.paint(painter, rect, card, dimmed);
    painter.restore();
}

void CardStage::paint(QPainter &painter, const std::function<void(QPainter &)> &between)
{
    const qreal scale = painter.device()->devicePixelRatioF();
    const QRectF clip = painter.clipBoundingRect();
    const auto visible = [&](QPointF point) {
        return clip.isEmpty() || clip.intersects(QRectF(point, m_size).adjusted(-2, -2, 2, 2));
    };
    struct Raised {
        const Sprite *sprite;
        QPointF point;
        qreal shadow;
        qreal order;
        int group;
    };
    QList<Raised> raised;
    for (int pile = 0; pile < m_piles.size(); ++pile) {
        const auto &cards = m_piles[pile];
        bool above = false;
        for (int row = 0; row < cards.size(); ++row) {
            const auto &card = cards[row];
            if (isHidden(card)) {
                // Later cards of this pile are waiting as well, or on their way.
                above = true;
                continue;
            }
            const bool held = isHeld({pile, row});
            const bool moving = progress(card) < 1;
            above = above || held || (card.raised && moving);
            auto point = card.target + snapped(position(card, held) - card.target, scale);
            if (m_shaken.pile == pile && row >= m_shaken.row) {
                const qreal t = std::clamp<qreal>((m_now - m_shakeStart) / Style::Shake, 0, 1);
                point.rx() += Style::ShakeDistance * std::sin(t * 5 * M_PI) * (1 - t);
            }
            if (above) {
                const qreal order = held ? 1e18 : card.raised && moving ? card.start : m_now;
                raised.append({&card, point, shadow(card, held), order, held ? -1 : card.group});
                continue;
            }
            // Only the top card shows where a pile lies on one spot.
            const bool covered = row + 1 < cards.size() && !moving && cards[row + 1].target == card.target
                && progress(cards[row + 1]) >= 1 && !isHeld({pile, row + 1});
            if (!covered && visible(point)) {
                draw(painter, card, point, m_dimmed.pile == pile && row >= m_dimmed.row);
            }
        }
    }
    for (const auto &leaving : std::as_const(m_leaving)) {
        if (isHidden(leaving.sprite)) {
            continue;
        }
        const qreal t = std::clamp<qreal>((m_now - leaving.start) / leaving.travel, 0, 1);
        painter.setOpacity(std::min<qreal>(1, (1 - t) / (1 - Style::CollectFadeStart)));
        draw(painter, leaving.sprite, leaving.sprite.target + snapped(position(leaving) - leaving.sprite.target, scale), false);
        painter.setOpacity(1);
    }

    if (between) {
        between(painter);
    }
    std::stable_sort(raised.begin(), raised.end(), [](const Raised &a, const Raised &b) { return a.order < b.order; });
    for (int i = 0; i < raised.size(); ++i) {
        const auto &card = raised[i];
        if (card.shadow > 0 && (i == 0 || raised[i - 1].group != card.group)) {
            // One shadow for the stack.
            QRectF stack(card.point, m_size);
            for (int j = i + 1; j < raised.size() && raised[j].group == card.group; ++j) {
                stack |= QRectF(raised[j].point, m_size);
            }
            if (stack.width() < m_size.width() * 1.5) {
                m_cards.paintShadow(painter, stack, m_size, card.shadow);
            }
        }
        draw(painter, *card.sprite, card.point, false);
    }
}
}
