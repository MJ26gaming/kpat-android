// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <algorithm>
#include <optional>

namespace Mobile
{
struct TableauMove {
    int from;
    int row;
    int to;
};

template<class Position>
class TableauGame
{
public:
    explicit TableauGame(int number = 1);

    int number() const { return m_number; }
    int moveCount() const { return m_cursor; }
    const Position &position() const { return m_states[m_cursor]; }
    bool canUndo() const { return m_cursor > 0; }
    bool canRedo() const { return m_cursor < m_moves.size(); }
    bool play(TableauMove move);
    bool undo();
    bool redo();
    QJsonObject toJson() const;
    static std::optional<TableauGame> fromJson(const QJsonObject &json);

private:
    int m_number;
    int m_cursor = 0;
    QList<TableauMove> m_moves;
    QList<Position> m_states;
};

template<class Position>
TableauGame<Position>::TableauGame(int number)
    : m_number(std::max(1, number))
    , m_states{Position::initial(m_number)}
{
}

template<class Position>
bool TableauGame<Position>::play(TableauMove move)
{
    Position next = position();
    if (!next.apply(move)) {
        return false;
    }
    m_moves.resize(m_cursor);
    m_states.resize(m_cursor + 1);
    m_moves.append(move);
    m_states.append(std::move(next));
    ++m_cursor;
    return true;
}

template<class Position>
bool TableauGame<Position>::undo()
{
    if (!canUndo()) {
        return false;
    }
    --m_cursor;
    return true;
}

template<class Position>
bool TableauGame<Position>::redo()
{
    if (!canRedo()) {
        return false;
    }
    ++m_cursor;
    return true;
}

template<class Position>
QJsonObject TableauGame<Position>::toJson() const
{
    QJsonArray moves;
    for (auto move : m_moves) {
        moves.append(QJsonArray{move.from, move.row, move.to});
    }
    return {{QStringLiteral("version"), 1}, {QStringLiteral("number"), m_number},
            {QStringLiteral("cursor"), m_cursor}, {QStringLiteral("moves"), moves}};
}

template<class Position>
std::optional<TableauGame<Position>> TableauGame<Position>::fromJson(const QJsonObject &json)
{
    const int number = json.value(QStringLiteral("number")).toInt();
    const int cursor = json.value(QStringLiteral("cursor")).toInt(-1);
    const auto moves = json.value(QStringLiteral("moves"));
    if (json.value(QStringLiteral("version")).toInt() != 1 || number < 1 || cursor < 0 || !moves.isArray()) {
        return std::nullopt;
    }
    const auto journal = moves.toArray();
    if (cursor > journal.size()) {
        return std::nullopt;
    }
    TableauGame game(number);
    for (const auto &value : journal) {
        const auto move = value.toArray();
        if (move.size() != 3 || !game.play({move[0].toInt(-2), move[1].toInt(-2), move[2].toInt(-2)})) {
            return std::nullopt;
        }
    }
    game.m_cursor = cursor;
    return game;
}
}
