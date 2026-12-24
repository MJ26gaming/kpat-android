// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "solitairecard.h"

#include <QByteArray>
#include <QList>
#include <array>
#include <optional>

class QJsonObject;

namespace Mobile::Spider
{
using Mobile::Card;
using Mobile::Suit;
using Mobile::Clubs;
using Mobile::Diamonds;
using Mobile::Hearts;
using Mobile::Spades;
using Mobile::faceUp;
using Mobile::makeCard;
using Mobile::rank;
using Mobile::suit;

constexpr int ColumnCount = 10;
constexpr int RunLength = 13;
constexpr int RunCount = 8;
constexpr int StockRows = 5;

struct Deal {
    int number = 1;
    int suits = 1;
    bool faceUp = false;
};

struct Move {
    int source = -1;
    int row = -1;
    int destination = -1;

    static Move dealRow()
    {
        return {};
    }

    bool operator==(const Move &other) const
    {
        return source == other.source && row == other.row && destination == other.destination;
    }

    bool isDeal() const
    {
        return source == -1;
    }
};

struct Position {
    std::array<QByteArray, ColumnCount> columns;
    QByteArray stock;
    QByteArray completed;

    bool won() const;
    bool canDeal() const;
    int movableFrom(int column) const;
    bool canApply(Move move) const;
    std::optional<Move> preferredMove(int source, int row) const;
    int sequenceBlocker(int column, int row) const;
    bool apply(Move move);
    QList<Move> legalMoves() const;

    bool operator==(const Position &other) const
    {
        return columns == other.columns && stock == other.stock && completed == other.completed;
    }
};

class Game
{
public:
    explicit Game(Deal deal = {});

    Deal deal() const;
    const Position &position() const;
    int moveCount() const;
    std::optional<Move> lastMove() const
    {
        return m_cursor ? std::optional{m_moves[m_cursor - 1]} : std::nullopt;
    }
    // The move that redo would make.
    std::optional<Move> undoneMove() const
    {
        return canRedo() ? std::optional{m_moves[m_cursor]} : std::nullopt;
    }
    bool canUndo() const;
    bool canRedo() const;

    void restart();
    bool play(Move move);
    bool undo();
    bool redo();

    QJsonObject toJson() const;
    static std::optional<Game> fromJson(const QJsonObject &json);

private:
    Deal m_deal;
    QList<Position> m_positions;
    QList<Move> m_moves;
    int m_cursor = 0;
};

// Suggests the avoided move only when there is no other useful one.
std::optional<Move> hint(const Position &position, std::optional<Move> avoid = {});
}
