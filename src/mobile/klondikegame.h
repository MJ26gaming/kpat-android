// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "solitairecard.h"
#include "tableaugame.h"

#include <QByteArray>
#include <QList>
#include <array>
#include <optional>

class QJsonObject;

namespace Mobile::Klondike
{
constexpr int Columns = 7;
constexpr int Stock = Columns;
constexpr int Waste = Stock + 1;
constexpr int Foundation = Waste + 1;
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
