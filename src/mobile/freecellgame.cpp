// SPDX-License-Identifier: GPL-2.0-or-later
#include "freecellgame.h"
#include "shuffle.h"

#include <algorithm>

namespace Mobile::Freecell
{
namespace
{
bool red(Card card)
{
    return suit(card) == Hearts || suit(card) == Diamonds;
}

bool buildsOn(Card card, Card higher)
{
    return rank(card) + 1 == rank(higher) && red(card) != red(higher);
}
}

Position Position::initial(int number)
{
    QList<Card> deck;
    for (int rank = 1; rank <= 13; ++rank) {
        for (auto suit : {Clubs, Diamonds, Hearts, Spades}) {
            deck.append(makeCard(rank, suit));
        }
    }

    Position position;
    auto shuffled = KpatShuffle::shuffled(deck, number);
    for (int index = 0; !shuffled.isEmpty(); ++index) {
        position.piles[index % Columns].append(shuffled.takeLast());
    }
    return position;
}

bool Position::won() const
{
    return std::all_of(piles.begin() + Foundation, piles.end(), [](const auto &pile) { return pile.size() == 13; });
}

int Position::movableFrom(int pile) const
{
    const auto &cards = piles[pile];
    int row = int(cards.size());
    if (row == 0 || pile >= Foundation) {
        return row;
    }
    --row;
    if (pile < Columns) {
        while (row > 0 && buildsOn(cards[row], cards[row - 1])) {
            --row;
        }
    }
    return row;
}

bool Position::canApply(Move move) const
{
    if (move.from < 0 || move.from >= Foundation || move.to < 0 || move.to >= Piles || move.from == move.to || won()) {
        return false;
    }
    const auto &from = piles[move.from];
    const auto &to = piles[move.to];
    if (move.row < movableFrom(move.from) || move.row >= from.size()) {
        return false;
    }

    const auto count = from.size() - move.row;
    const auto card = from[move.row];
    if (move.to < Columns) {
        if (!to.isEmpty() && !buildsOn(card, to.back())) {
            return false;
        }
        const auto empty = [](const QByteArray &pile) { return pile.isEmpty(); };
        const auto cells = std::count_if(piles.begin() + Reserve, piles.begin() + Foundation, empty);
        const auto columns = std::count_if(piles.begin(), piles.begin() + Columns, empty) - to.isEmpty();
        return count <= ((cells + 1) << columns);
    }
    if (move.to < Foundation) {
        return count == 1 && to.isEmpty();
    }
    return count == 1 && move.to == Foundation + suit(card) && rank(card) == to.size() + 1;
}

bool Position::apply(Move move)
{
    if (!canApply(move)) {
        return false;
    }
    auto &from = piles[move.from];
    piles[move.to].append(from.sliced(move.row));
    from.truncate(move.row);
    return true;
}

std::optional<Move> Position::preferredMove(int pile, int row) const
{
    if (pile < 0 || pile >= Foundation || row < 0 || row >= piles[pile].size()) {
        return std::nullopt;
    }

    const Move foundation{pile, row, Foundation + suit(piles[pile][row])};
    if (canApply(foundation)) {
        return foundation;
    }
    std::optional<Move> empty;
    for (int column = 0; column < Foundation; ++column) {
        const Move move{pile, row, column};
        if (!canApply(move)) {
            continue;
        }
        if (!piles[column].isEmpty()) {
            return move;
        }
        if (!empty) {
            empty = move;
        }
    }
    return empty;
}

std::optional<Move> Position::hint() const
{
    for (int pile = 0; pile < Foundation; ++pile) {
        for (int row = movableFrom(pile); row < piles[pile].size(); ++row) {
            if (auto move = preferredMove(pile, row)) {
                if (move->to >= Reserve || !piles[move->to].isEmpty() || pile >= Reserve || row > 0) {
                    return move;
                }
            }
        }
    }
    return std::nullopt;
}
}
