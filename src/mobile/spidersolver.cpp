// SPDX-License-Identifier: GPL-2.0-or-later
#include "spidersolver.h"
#include "spiderposition.h"

#include <QElapsedTimer>
#include <QSet>
#include <algorithm>
#include <iterator>
#include <vector>

namespace Mobile::Spider
{
namespace
{
QByteArray positionKey(const Position &position)
{
    auto columns = position.columns;
    // With stock remaining, swapping columns changes which cards will be dealt onto them.
    if (position.stock.isEmpty()) {
        std::sort(columns.begin(), columns.end());
    }
    QByteArray key;
    key.reserve(106);
    key.append(char(position.stock.size()));
    for (const auto &column : columns) {
        key.append(char(column.size()));
        key.append(column);
    }
    return key;
}

int score(const Position &position)
{
    int value = int(position.completed.size()) * 14;
    for (int i = 0; i < ColumnCount; ++i) {
        const auto &column = position.columns[i];
        if (column.isEmpty()) {
            value += 18;
            continue;
        }
        if (rank(column.front()) != RunLength) {
            value -= 8;
        }
        for (int row = 0; row < column.size(); ++row) {
            const auto card = column[row];
            if (!faceUp(card)) {
                value -= 17;
            }
            if (row > 0) {
                const auto previous = column[row - 1];
                if (rank(previous) != rank(card) + 1 || suit(previous) != suit(card)) {
                    value -= 16;
                }
            }
        }
        value += int(column.size()) - position.movableFrom(i);
    }
    return value;
}

struct Candidate {
    Position position;
    QList<Move> path;
    int score;
};
}

std::optional<QList<Move>> solve(const Position &start, const std::function<bool()> &canceled, bool deep, std::optional<Move> avoid) try
{
    constexpr int beamWidth = 42;
    constexpr int maxDepth = 200;
    constexpr int maxExpanded = 45000;
    if (start.won()) {
        return QList<Move>{};
    }

    QElapsedTimer timer;
    timer.start();
    spidersolver2::Options options;
    options.workers = 1;
    options.narrowWidths = {20, 40, 75};
    options.memoryMiB = 96;
    options.milliseconds = 4000;
    options.retryWidth = deep ? 300 : 0;
    if (avoid) {
        using spidersolver2::Step;
        options.avoid = avoid->isDeal() ? Step{Step::Deal, 0, 0, 0}
                                        : Step{Step::Transfer, uchar(avoid->source), uchar(avoid->destination), uchar(avoid->row)};
    }
    const auto result = spidersolver2::search(solverPosition(start), options, canceled);
    if (result.status == spidersolver2::Status::Won) {
        Position replay = start;
        QList<Move> path;
        for (auto step : result.path) {
            if (step.kind == spidersolver2::Step::Collect) {
                continue; // Position::apply already collected this run.
            }
            const auto move = step.kind == spidersolver2::Step::Deal ? Move::dealRow() : Move{step.from, step.index, step.to};
            if (!replay.apply(move)) {
                return std::nullopt;
            }
            path.append(move);
        }
        if (replay.won()) {
            return path;
        }
        return std::nullopt;
    }
    if (!deep || avoid || result.status != spidersolver2::Status::Unknown) {
        return std::nullopt;
    }

    // Only an explicit request spends the remaining time trying the
    // mobile heuristic, which groups positions by empty columns too.
    QSet<QByteArray> expanded;
    std::vector<Candidate> beam{{start, {}, score(start)}};
    for (int depth = 0; depth < maxDepth && !beam.empty(); ++depth) {
        constexpr int emptyBuckets = 3;
        std::array<std::vector<Candidate>, emptyBuckets * (StockRows + 1)> next;
        QSet<QByteArray> siblings;
        for (const auto &candidate : beam) {
            if ((canceled && canceled()) || timer.hasExpired(4000) || expanded.size() >= maxExpanded) {
                return std::nullopt;
            }
            expanded.insert(positionKey(candidate.position));
            for (const auto move : candidate.position.legalMoves()) {
                Position position = candidate.position;
                position.apply(move);
                auto key = positionKey(position);
                if (expanded.contains(key) || siblings.contains(key)) {
                    continue;
                }
                siblings.insert(std::move(key));
                auto path = candidate.path;
                path.append(move);
                if (position.won()) {
                    return path;
                }
                const int value = score(position);
                const auto dealsLeft = position.stock.size() / ColumnCount;
                const auto empty = std::count_if(position.columns.begin(), position.columns.end(), [](const auto &column) { return column.isEmpty(); });
                const int lane = int(dealsLeft) * emptyBuckets + (dealsLeft ? std::min(int(empty), emptyBuckets - 1) : 0);
                next[lane].push_back({std::move(position), std::move(path), value});
            }
        }
        // Keep room for paths that deal at different points and for paths that can fill empty columns.
        beam.clear();
        for (auto &bucket : next) {
            const auto kept = std::min(bucket.size(), std::size_t(beamWidth));
            std::partial_sort(bucket.begin(), bucket.begin() + kept, bucket.end(), [](const auto &left, const auto &right) {
                return left.score > right.score;
            });
            std::move(bucket.begin(), bucket.begin() + kept, std::back_inserter(beam));
        }
    }
    return std::nullopt;
}
catch (const std::bad_alloc &)
{
    return std::nullopt;
}
}
