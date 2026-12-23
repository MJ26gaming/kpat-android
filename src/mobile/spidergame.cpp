// SPDX-License-Identifier: GPL-2.0-or-later
// Spider deal compatibility follows src/spider.cpp and src/dealer.cpp.
// See those files and PORTING.md for upstream attribution and notices.
#include "spidergame.h"
#include "shuffle.h"

#include <QJsonArray>
#include <QJsonObject>
#include <algorithm>
#include <limits>

namespace Mobile::Spider
{
namespace
{
constexpr std::array<std::array<Suit, 4>, 4> SuitOrder{{
    {Spades, Spades, Spades, Spades},
    {Hearts, Spades, Hearts, Spades},
    {Clubs, Spades, Hearts, Spades},
    {Clubs, Diamonds, Hearts, Spades},
}};

bool follows(Card lower, Card higher)
{
    return faceUp(lower) && faceUp(higher) && suit(lower) == suit(higher) && rank(lower) + 1 == rank(higher);
}

void revealTop(QByteArray &column)
{
    if (!column.isEmpty()) {
        column.back() |= 64;
    }
}

void collectRuns(Position &position, int index)
{
    auto &column = position.columns[index];
    while (column.size() >= RunLength && rank(column.back()) == 1 && position.movableFrom(index) <= column.size() - RunLength) {
        position.completed.append(char(suit(column.back())));
        column.chop(RunLength);
        revealTop(column);
    }
}

Position initialPosition(Deal deal)
{
    // Keep the rank-major deck and the stock pop order used by desktop KPat.
    QList<Card> ordered;
    for (int copy = 0; copy < 2; ++copy) {
        for (int rank = 1; rank <= RunLength; ++rank) {
            for (const auto suit : SuitOrder[deal.suits - 1]) {
                ordered.append(makeCard(rank, suit, false));
            }
        }
    }
    auto shuffled = KpatShuffle::shuffled(ordered, deal.number);
    Position position;
    for (int i = 0; i < 54; ++i) {
        const Card card = shuffled.takeLast();
        position.columns[i % ColumnCount].append(makeCard(rank(card), suit(card), deal.faceUp || i >= 44));
    }
    for (int i = 0; i < StockRows * ColumnCount; i += ColumnCount) {
        QByteArray row;
        for (int column = 0; column < ColumnCount; ++column) {
            row.prepend(shuffled.takeLast());
        }
        position.stock.append(row);
    }
    return position;
}
}

bool Position::won() const
{
    return completed.size() == RunCount;
}

bool Position::canDeal() const
{
    return stock.size() >= ColumnCount
        && std::none_of(columns.begin(), columns.end(), [](const auto &column) { return column.isEmpty(); });
}

int Position::movableFrom(int column) const
{
    const auto &cards = columns[column];
    int row = int(cards.size());
    if (!cards.isEmpty() && faceUp(cards.back())) {
        --row;
        while (row > 0 && follows(cards[row], cards[row - 1])) {
            --row;
        }
    }
    return row;
}

bool Position::canApply(Move move) const
{
    if (won()) {
        return false;
    }
    if (move.isDeal()) {
        return move.row == -1 && move.destination == -1 && canDeal();
    }
    if (move.source < 0 || move.source >= ColumnCount || move.destination < 0 || move.destination >= ColumnCount || move.source == move.destination) {
        return false;
    }
    const auto &from = columns[move.source];
    const auto &to = columns[move.destination];
    return move.row >= movableFrom(move.source) && move.row < from.size()
        && (to.isEmpty() || (faceUp(to.back()) && rank(to.back()) == rank(from[move.row]) + 1));
}

std::optional<Move> Position::preferredMove(int source, int row) const
{
    std::optional<Move> best;
    int bestPriority = 0;
    for (int destination = 0; destination < ColumnCount; ++destination) {
        const Move move{source, row, destination};
        if (!canApply(move)) {
            continue;
        }
        const auto &target = columns[destination];
        const int priority = target.isEmpty() ? 1 : (suit(target.back()) == suit(columns[source][row]) ? 3 : 2);
        if (priority > bestPriority) {
            best = move;
            bestPriority = priority;
        }
    }
    return best;
}

int Position::sequenceBlocker(int column, int row) const
{
    const auto &cards = columns[column];
    for (int above = row + 1; above < cards.size(); ++above) {
        if (!follows(cards[above], cards[above - 1])) {
            return above;
        }
    }
    return -1;
}

bool Position::apply(Move move)
{
    if (!canApply(move)) {
        return false;
    }
    if (move.isDeal()) {
        for (int column = 0; column < ColumnCount; ++column) {
            columns[column].append(Card(stock[column] | 64));
            collectRuns(*this, column);
        }
        stock.remove(0, ColumnCount);
    } else {
        auto &from = columns[move.source];
        columns[move.destination].append(from.sliced(move.row));
        from.truncate(move.row);
        revealTop(from);
        collectRuns(*this, move.source);
        collectRuns(*this, move.destination);
    }
    return true;
}

QList<Move> Position::legalMoves() const
{
    QList<Move> moves;
    for (int source = 0; source < ColumnCount; ++source) {
        for (int row = movableFrom(source); row < columns[source].size(); ++row) {
            for (int destination = 0; destination < ColumnCount; ++destination) {
                const Move move{source, row, destination};
                if (canApply(move)) {
                    moves.append(move);
                }
            }
        }
    }
    if (canApply(Move::dealRow())) {
        moves.append(Move::dealRow());
    }
    return moves;
}

Game::Game(Deal deal)
    : m_deal{std::max(1, deal.number), std::clamp(deal.suits, 1, 4), deal.faceUp}
{
    restart();
}

Deal Game::deal() const
{
    return m_deal;
}

const Position &Game::position() const
{
    return m_positions[m_cursor];
}

int Game::moveCount() const
{
    return m_cursor;
}

bool Game::canUndo() const
{
    return m_cursor > 0;
}

bool Game::canRedo() const
{
    return m_cursor < m_moves.size();
}

void Game::restart()
{
    m_moves.clear();
    m_positions = {initialPosition(m_deal)};
    m_cursor = 0;
}

bool Game::play(Move move)
{
    Position next = position();
    if (!next.apply(move)) {
        return false;
    }
    m_moves.resize(m_cursor);
    m_positions.resize(m_cursor + 1);
    m_moves.append(move);
    m_positions.append(std::move(next));
    ++m_cursor;
    return true;
}

bool Game::undo()
{
    if (!canUndo()) {
        return false;
    }
    --m_cursor;
    return true;
}

bool Game::redo()
{
    if (!canRedo()) {
        return false;
    }
    ++m_cursor;
    return true;
}

QJsonObject Game::toJson() const
{
    QJsonArray moves;
    for (const auto move : m_moves) {
        moves.append(QJsonArray{move.source, move.row, move.destination});
    }
    return {
        {QStringLiteral("number"), m_deal.number},
        {QStringLiteral("suits"), m_deal.suits},
        {QStringLiteral("faceUp"), m_deal.faceUp},
        {QStringLiteral("cursor"), m_cursor},
        {QStringLiteral("moves"), moves},
    };
}

std::optional<Game> Game::fromJson(const QJsonObject &json)
{
    const int number = json.value(QStringLiteral("number")).toInt();
    const int suits = json.value(QStringLiteral("suits")).toInt();
    const auto faceUp = json.value(QStringLiteral("faceUp"));
    const auto moves = json.value(QStringLiteral("moves"));
    const int cursor = json.value(QStringLiteral("cursor")).toInt(-1);
    if (number < 1 || suits < 1 || suits > 4 || !faceUp.isBool() || !moves.isArray() || cursor < 0) {
        return std::nullopt;
    }
    const auto journal = moves.toArray();
    if (cursor > journal.size()) {
        return std::nullopt;
    }

    Game game({number, suits, faceUp.toBool()});
    for (const auto &value : journal) {
        const auto move = value.toArray();
        if (move.size() != 3 || !game.play({move[0].toInt(-2), move[1].toInt(-2), move[2].toInt(-2)})) {
            return std::nullopt;
        }
    }
    game.m_cursor = cursor;
    return game;
}

std::optional<Move> hint(const Position &position)
{
    std::optional<Move> best;
    int bestScore = std::numeric_limits<int>::min();
    for (const auto move : position.legalMoves()) {
        int score = -10;
        if (!move.isDeal()) {
            const auto &from = position.columns[move.source];
            const auto &to = position.columns[move.destination];
            if (to.isEmpty() && move.row == 0) {
                continue;
            }
            const bool joins = !to.isEmpty() && follows(from[move.row], to.back());
            const bool exposes = move.row > 0 && !faceUp(from[move.row - 1]);
            const bool breaks = move.row > position.movableFrom(move.source);
            score = (joins ? 12 : 0) + (exposes ? 20 : 0) + (move.row == 0 ? 9 : 0) - (breaks ? 16 : 0) - (to.isEmpty() ? 6 : 0);
            if (joins && from.size() - move.row + to.size() - position.movableFrom(move.destination) == RunLength) {
                score += 50;
            }
        }
        if (score > bestScore) {
            best = move;
            bestScore = score;
        }
    }
    return best;
}
}
