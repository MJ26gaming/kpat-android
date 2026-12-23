// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "spidergame.h"
#include "../patsolve/spidersearch.h"

namespace Mobile::Spider
{
inline spidersolver2::Position solverPosition(const Position &board)
{
    spidersolver2::Position position;
    position.completed = board.completed.size();
    for (int i = 0; i < ColumnCount; ++i) {
        const auto &cards = board.columns[i];
        position.columns[i].assign(cards.begin(), cards.end());
    }
    const int first = StockRows - (board.stock.size() + ColumnCount - 1) / ColumnCount;
    if (first < 0) {
        return {};
    }
    for (int i = 0; i < board.stock.size(); ++i) {
        position.stock[first + i / ColumnCount].push_back(board.stock[i]);
    }
    return position;
}
}
