// SPDX-License-Identifier: GPL-2.0-or-later
#include "klondikegame.h"
#include "shuffle.h"

#include <algorithm>

namespace Mobile::Klondike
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

Card expose(Card card)
{
    return makeCard(rank(card), suit(card));
}

}

Position Position::initial(int number)
{
    QList<Card> deck;
    for (int rank = 1; rank <= 13; ++rank) {
        for (auto suit : {Clubs, Diamonds, Hearts, Spades}) {
            deck.append(makeCard(rank, suit, false));
        }
    }
    auto cards = KpatShuffle::shuffled(deck, number);
    Position position;
    // Match the rank-major deck and triangular deal in desktop KPat.
    for (int round = 0; round < Columns; ++round) {
        for (int column = round; column < Columns; ++column) {
            const auto card = cards.takeLast();
            position.piles[column].append(column == round ? expose(card) : card);
        }
    }
    for (auto card : cards) {
        position.piles[Stock].append(card);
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
    if (row == 0 || pile == Stock || !faceUp(cards.back())) {
        return row;
    }
    --row;
    if (pile < Columns) {
        while (row > 0 && faceUp(cards[row - 1]) && buildsOn(cards[row], cards[row - 1])) {
            --row;
        }
    }
    return row;
}

bool Position::canApply(Move move) const
{
    if (move.from < 0 || move.from >= Piles || move.to < 0 || move.to >= Piles || move.from == move.to || won()) {
        return false;
    }
    const auto &from = piles[move.from];
    const auto &to = piles[move.to];
    if (move.from == Stock) {
        return move.row == -1 && move.to == Waste && (!from.isEmpty() || !to.isEmpty());
    }
    if (move.row < movableFrom(move.from) || move.row >= from.size()) {
        return false;
    }
    const auto card = from[move.row];
    if (move.to < Columns) {
        return to.isEmpty() ? rank(card) == 13 : faceUp(to.back()) && buildsOn(card, to.back());
    }
    if (move.to >= Foundation) {
        return move.row == from.size() - 1 && move.to == Foundation + suit(card) && rank(card) == to.size() + 1;
    }
    return false;
}

bool Position::apply(Move move)
{
    if (!canApply(move)) {
        return false;
    }
    auto &from = piles[move.from];
    auto &to = piles[move.to];
    if (move.from == Stock) {
        if (!from.isEmpty()) {
            to.append(expose(from.back()));
            from.chop(1);
        } else {
            for (auto it = to.rbegin(); it != to.rend(); ++it) {
                from.append(makeCard(rank(*it), suit(*it), false));
            }
            to.clear();
        }
    } else {
        to.append(from.sliced(move.row));
        from.truncate(move.row);
        if (move.from < Columns && !from.isEmpty()) {
            from.back() = expose(from.back());
        }
    }
    return true;
}

std::optional<Move> Position::preferredMove(int pile, int row) const
{
    if (pile < 0 || pile >= Piles || row < 0 || row >= piles[pile].size()) {
        return std::nullopt;
    }
    const Move foundation{pile, row, Foundation + suit(piles[pile][row])};
    if (canApply(foundation)) {
        return foundation;
    }
    std::optional<Move> empty;
    for (int column = 0; column < Columns; ++column) {
        const Move move{pile, row, column};
        if (canApply(move)) {
            if (!piles[column].isEmpty()) {
                return move;
            }
            if (!empty) {
                empty = move;
            }
        }
    }
    return empty;
}

// Every suggestion makes progress that no later suggestion reverses, so
// following hints cannot go in circles.
std::optional<Move> Position::hint() const
{
    const auto foundationMove = [this](int pile) -> std::optional<Move> {
        if (piles[pile].isEmpty()) {
            return std::nullopt;
        }
        const Move move{pile, int(piles[pile].size()) - 1, Foundation + suit(piles[pile].back())};
        return canApply(move) ? std::optional{move} : std::nullopt;
    };
    for (int pile = 0; pile <= Waste; ++pile) {
        if (pile != Stock) {
            if (const auto move = foundationMove(pile)) {
                return move;
            }
        }
    }

    // Reveal a card, or empty a column onto another one.
    for (int pile = 0; pile < Columns; ++pile) {
        const int row = movableFrom(pile);
        const auto move = preferredMove(pile, row);
        if (move && (row > 0 || !piles[move->to].isEmpty())) {
            return move;
        }
    }
    if (!piles[Waste].isEmpty()) {
        if (const auto move = preferredMove(Waste, int(piles[Waste].size()) - 1)) {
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

    // Draw only while some card in the stock or waste could be played.
    for (const int pile : {Stock, Waste}) {
        for (const auto card : piles[pile]) {
            Position drawn = *this;
            drawn.piles[Waste] = QByteArray(1, expose(card));
            if (drawn.preferredMove(Waste, 0)) {
                return Move{Stock, -1, Waste};
            }
        }
    }
    return std::nullopt;
}

}
