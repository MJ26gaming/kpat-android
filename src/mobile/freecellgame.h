// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "solitairecard.h"
#include "tableaugame.h"

#include <QByteArray>
#include <array>

namespace Mobile::Freecell
{
constexpr int Columns = 8;
constexpr int Reserve = Columns;
constexpr int Foundation = Reserve + 4;
constexpr int Piles = Foundation + 4;
using Move = TableauMove;

struct Position {
    std::array<QByteArray, Piles> piles;

    static Position initial(int number);
    bool won() const;
    int movableFrom(int pile) const;
    bool canApply(Move move) const;
    bool apply(Move move);
    std::optional<Move> preferredMove(int pile, int row) const;
    std::optional<Move> hint() const;
};

using Game = TableauGame<Position>;
}
