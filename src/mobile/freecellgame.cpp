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
    // Moving between free cells gains nothing.
    const int end = pile < Columns ? Foundation : Columns;
    for (int column = 0; column < end; ++column) {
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

// Every suggestion makes progress that no later suggestion reverses, so
// following hints cannot go in circles.
std::optional<Move> Position::hint() const
{
    for (int pile = 0; pile < Foundation; ++pile) {
        if (!piles[pile].isEmpty()) {
            const Move move{pile, int(piles[pile].size()) - 1, Foundation + suit(piles[pile].back())};
            if (canApply(move)) {
                return move;
            }
        }
    }

    // Join a whole sequence, or a card from a cell, onto another column.
    const auto toColumn = [this](int pile, int row, bool empty) -> std::optional<Move> {
        for (int column = 0; column < Columns; ++column) {
            const Move move{pile, row, column};
            if (piles[column].isEmpty() == empty && canApply(move)) {
                return move;
            }
        }
        return std::nullopt;
    };
    for (int pile = 0; pile < Foundation; ++pile) {
        if (const auto move = toColumn(pile, movableFrom(pile), false)) {
            return move;
        }
    }

    // Split a sequence when that frees a card for its foundation.
    for (int pile = 0; pile < Columns; ++pile) {
        for (int row = movableFrom(pile) + 1; row < piles[pile].size(); ++row) {
            const auto freed = piles[pile][row - 1];
            if (rank(freed) == piles[Foundation + suit(freed)].size() + 1) {
                if (const auto move = preferredMove(pile, row)) {
                    return move;
                }
            }
        }
    }

    // Spend an empty column, then a free cell, where it digs toward the
    // nearest card that its foundation needs next.
    std::optional<Move> best;
    int bestCost = 0;
    for (int pile = 0; pile < Columns; ++pile) {
        const auto &cards = piles[pile];
        const int row = movableFrom(pile);
        if (cards.isEmpty() || row == 0) {
            continue;
        }
        auto move = toColumn(pile, row, true);
        const bool usesCell = !move;
        for (int cell = Reserve; !move && cell < Foundation; ++cell) {
            if (canApply({pile, row, cell})) {
                move = Move{pile, row, cell};
            }
        }
        if (!move) {
            continue;
        }
        int depth = 100;
        for (int index = 0; index < cards.size(); ++index) {
            if (rank(cards[index]) == piles[Foundation + suit(cards[index])].size() + 1) {
                depth = int(cards.size()) - index;
            }
        }
        const int cost = depth * 2 + usesCell;
        if (!best || cost < bestCost) {
            best = move;
            bestCost = cost;
        }
    }
    if (best) {
        return best;
    }
    for (int cell = Reserve; cell < Foundation; ++cell) {
        if (const auto move = toColumn(cell, 0, true)) {
            return move;
        }
    }
    return std::nullopt;
}
}
