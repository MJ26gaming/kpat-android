// SPDX-License-Identifier: GPL-2.0-or-later
#include "spidergame.h"
#include "spidersolver.h"
#include "spiderposition.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QTest>
#include <numeric>

using namespace Mobile::Spider;

namespace
{
QByteArray run(int high, int low, Suit suit = Spades)
{
    QByteArray cards;
    for (int rank = high; rank >= low; --rank) {
        cards.append(makeCard(rank, suit));
    }
    return cards;
}
}

class MobileSpiderTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void automaticDestination();
    void numberedDeal();
    void stockAndHistory();
    void legalMovesAndReveals();
    void completionAndWin();
    void saveAndResume();
    void solver();
    void searchCounts();
    void avoidUndoneMove();
    void hintsNeverRepeat();
    void legalPlayConservesCards();
};

void MobileSpiderTest::automaticDestination()
{
    Position position;
    position.columns[0] = run(7, 6);
    position.columns[2] = run(8, 8, Hearts);
    position.columns[5] = run(8, 8);
    position.columns[7] = run(8, 8);
    QCOMPARE(position.preferredMove(0, 0)->destination, 5);
    position.columns[5].clear();
    QCOMPARE(position.preferredMove(0, 0)->destination, 7);
    position.columns[7].clear();
    QCOMPARE(position.preferredMove(0, 0)->destination, 2);
    position.columns[2].clear();
    QCOMPARE(position.preferredMove(0, 0)->destination, 1);

    position.columns[0].append(makeCard(5, Hearts));
    QCOMPARE(position.sequenceBlocker(0, 0), 2);
    QVERIFY(!position.preferredMove(0, 0));
    QCOMPARE(position.sequenceBlocker(0, 2), -1);

    for (int column = 1; column < ColumnCount; ++column) {
        position.columns[column] = run(11, 11);
    }
    QVERIFY(!position.preferredMove(0, 2));
}

void MobileSpiderTest::numberedDeal()
{
    for (int suits = 1; suits <= 4; ++suits) {
        const Game closed({24, suits, false});
        const Game open({24, suits, true});
        std::array<int, 4> counts{};
        const auto &position = closed.position();
        QCOMPARE(position.stock.size(), 50);
        QCOMPARE(position.stock, open.position().stock);
        for (const auto card : position.stock) {
            ++counts[suit(card)];
        }
        for (int column = 0; column < ColumnCount; ++column) {
            const auto &cards = position.columns[column];
            QCOMPARE(cards.size(), column < 4 ? 6 : 5);
            for (int row = 0; row < cards.size(); ++row) {
                const auto card = cards[row];
                ++counts[suit(card)];
                QCOMPARE(faceUp(card), row == cards.size() - 1);
                QCOMPARE(open.position().columns[column][row], Card(card | 64));
            }
        }
        QCOMPARE(std::count_if(counts.begin(), counts.end(), [](int count) { return count > 0; }), suits);
        QCOMPARE(std::accumulate(counts.begin(), counts.end(), 0), 104);
    }
    // Seed 24, four suits, reference from the desktop rank-major deck and redeal order.
    const Game game({24, 4, false});
    QCOMPARE(game.position().columns[0].toHex(), QByteArray("043c0a113c4c"));
    QCOMPARE(game.position().stock.first(10).toHex(), QByteArray("1a2d3131343224131916"));
}

void MobileSpiderTest::stockAndHistory()
{
    Game game({24, 1, false});
    const auto original = game.position();
    const auto firstRow = original.stock.first(10);
    QVERIFY(game.play(Move::dealRow()));
    const auto dealt = game.position();
    QCOMPARE(dealt.stock.size(), 40);
    for (int column = 0; column < ColumnCount; ++column) {
        QCOMPARE(dealt.columns[column].back(), Card(firstRow[column] | 64));
    }
    QCOMPARE(game.moveCount(), 1);
    QVERIFY(game.undo());
    QVERIFY(game.position() == original);
    QVERIFY(game.redo());
    QVERIFY(game.position() == dealt);
    QVERIFY(game.undo());
    const auto actions = original.legalMoves();
    QVERIFY(!actions.first().isDeal());
    QVERIFY(game.play(actions.first()));
    QVERIFY(!game.canRedo());
    game.restart();
    QVERIFY(game.position() == original);
    QCOMPARE(game.moveCount(), 0);

    Position emptyColumn = original;
    emptyColumn.columns[0].clear();
    QVERIFY(!emptyColumn.canDeal());
    QVERIFY(!emptyColumn.apply(Move::dealRow()));
}

void MobileSpiderTest::legalMovesAndReveals()
{
    Position position;
    position.columns[0] = QByteArray(1, makeCard(9, Clubs, false)) + run(7, 5);
    position.columns[1] = QByteArray(1, makeCard(8, Hearts));
    position.columns[2] = QByteArray(1, makeCard(7, Diamonds));
    position.columns[3] = run(3, 2, Clubs) + run(1, 1, Hearts);
    QVERIFY(!position.canApply({0, 0, 1}));
    QVERIFY(!position.canApply({0, 1, 2}));
    QVERIFY(!position.canApply({3, 0, 4}));
    QVERIFY(!position.canApply({-2, 0, 2}));
    QVERIFY(!position.canApply({0, 100, 1}));
    QVERIFY(!position.canApply({0, 1, 10}));
    QVERIFY(position.canApply({0, 2, 4}));
    QVERIFY(position.apply({0, 1, 1}));
    QCOMPARE(position.columns[0].back(), makeCard(9, Clubs));
    QCOMPARE(position.columns[1].sliced(1), run(7, 5));
    QCOMPARE(position.movableFrom(1), 1);
}

void MobileSpiderTest::completionAndWin()
{
    Position position;
    position.columns[0] = run(13, 2, Clubs);
    position.columns[1] = run(1, 1, Clubs);
    position.completed = QByteArray(7, char(Spades));
    QVERIFY(position.apply({1, 0, 0}));
    QVERIFY(position.won());
    QVERIFY(position.columns[0].isEmpty());
    QVERIFY(position.columns[1].isEmpty());
    QCOMPARE(position.completed.back(), char(Clubs));

    Position onDeal;
    for (auto &column : onDeal.columns) {
        column = run(13, 13, Hearts);
    }
    onDeal.columns[0] = QByteArray(1, makeCard(9, Diamonds, false)) + run(13, 2, Clubs);
    onDeal.stock = QByteArray(10, makeCard(1, Clubs, false));
    QVERIFY(onDeal.apply(Move::dealRow()));
    QCOMPARE(onDeal.completed.size(), 1);
    QCOMPARE(onDeal.columns[0], QByteArray(1, makeCard(9, Diamonds)));

    Position twice;
    twice.columns[0] = run(13, 1) + run(13, 2);
    twice.columns[1] = run(1, 1);
    QVERIFY(twice.apply({1, 0, 0}));
    QCOMPARE(twice.completed.size(), 2);
    QVERIFY(twice.columns[0].isEmpty());
}

void MobileSpiderTest::saveAndResume()
{
    Game game({1234, 3, true});
    QVERIFY(game.play(Move::dealRow()));
    QVERIFY(game.play(Move::dealRow()));
    const auto afterSecond = game.position();
    QVERIFY(game.undo());
    auto resumed = Game::fromJson(game.toJson());
    QVERIFY(resumed);
    QCOMPARE(resumed->deal().number, 1234);
    QCOMPARE(resumed->deal().suits, 3);
    QVERIFY(resumed->deal().faceUp);
    QCOMPARE(resumed->moveCount(), 1);
    QVERIFY(resumed->position() == game.position());
    QVERIFY(resumed->redo());
    QVERIFY(resumed->position() == afterSecond);

    auto broken = game.toJson();
    broken.insert(QStringLiteral("moves"), QJsonArray{QJsonArray{0, -1, 3}});
    QVERIFY(!Game::fromJson(broken));
    broken = game.toJson();
    broken.insert(QStringLiteral("cursor"), 9);
    QVERIFY(!Game::fromJson(broken));
}

void MobileSpiderTest::solver()
{
    Position position;
    position.columns[0] = run(13, 4);
    position.columns[1] = run(3, 2);
    position.columns[2] = run(1, 1);
    position.completed = QByteArray(7, char(Spades));
    QVERIFY(!solve(position, [] { return true; }));
    const auto suggested = hint(position);
    QVERIFY(suggested && position.canApply(*suggested));
    const auto path = solve(position);
    QVERIFY(path);
    QCOMPARE(path->size(), 2);
    for (const auto move : *path) {
        QVERIFY(position.apply(move));
    }
    QVERIFY(position.won());
}

void MobileSpiderTest::avoidUndoneMove()
{
    const auto start = Game({24, 1, false}).position();
    const auto usual = solve(start);
    QVERIFY(usual);
    const auto other = solve(start, {}, false, usual->front());
    QVERIFY(other);
    QVERIFY(!(other->front() == usual->front()));
    auto position = start;
    for (const auto move : *other) {
        QVERIFY(position.apply(move));
        QVERIFY(!(position == start));
    }
    QVERIFY(position.won());

    const auto suggested = hint(start);
    QVERIFY(suggested);
    const auto alternative = hint(start, suggested);
    QVERIFY(alternative && start.canApply(*alternative));
    QVERIFY(!(*alternative == *suggested));

    // Only the ace completes this run.
    Position endgame;
    endgame.completed = QByteArray(7, char(Spades));
    for (int rank = 13; rank > 1; --rank) {
        endgame.columns[0].append(makeCard(rank, Spades));
    }
    endgame.columns[1].append(makeCard(1, Spades));
    const Move last{1, 0, 0};
    QVERIFY(solve(endgame));
    QVERIFY(!solve(endgame, {}, false, last));
    const auto needed = hint(endgame, last);
    QVERIFY(needed && *needed == last);
}

void MobileSpiderTest::searchCounts()
{
    // Speedups must not change which positions the search visits. Update
    // these only for an intended change to ranking, pruning or hashing.
    const auto result = spidersolver2::search(solverPosition(Game({1, 1, false}).position()), {});
    QCOMPARE(result.status, spidersolver2::Status::Won);
    QCOMPARE(result.path.size(), size_t(99));
    QCOMPARE(result.generated, uint64_t(1110432));
    QCOMPARE(result.unique, uint64_t(890074));
    QCOMPARE(result.expanded, uint64_t(71804));
}

void MobileSpiderTest::hintsNeverRepeat()
{
    for (int suits = 1; suits <= 4; ++suits) {
        for (int number = 1; number <= 100; ++number) {
            Game game({number, suits, false});
            QSet<QByteArray> seen;
            while (const auto move = hint(game.position())) {
                const auto &position = game.position();
                const auto key = QByteArrayList(position.columns.begin(), position.columns.end()).join('\0') + '\0' + position.stock;
                QVERIFY2(!seen.contains(key), qPrintable(QStringLiteral("deal %1, %2 suits").arg(number).arg(suits)));
                seen.insert(key);
                QVERIFY(game.play(*move));
            }
            // Hints must not give up while cards remain to be dealt.
            QVERIFY(game.position().won() || game.position().stock.isEmpty());
        }
    }
}

void MobileSpiderTest::legalPlayConservesCards()
{
    for (int suits = 1; suits <= 4; ++suits) {
        for (int seed = 1; seed <= 32; ++seed) {
            Game game({seed, suits, seed % 2 != 0});
            for (int turn = 0; turn < 60; ++turn) {
                const auto &position = game.position();
                const auto moves = position.legalMoves();
                if (moves.isEmpty()) {
                    break;
                }
                const auto move = moves[(turn * 11 + seed) % moves.size()];
                QVERIFY(game.play(move));
                const auto &next = game.position();
                int total = int(next.stock.size() + next.completed.size() * RunLength);
                for (const auto &column : next.columns) {
                    total += int(column.size());
                    QVERIFY(column.isEmpty() || faceUp(column.back()));
                }
                QCOMPARE(total, 104);
            }
            auto resumed = Game::fromJson(game.toJson());
            QVERIFY(resumed && resumed->position() == game.position());
        }
    }
}

QTEST_GUILESS_MAIN(MobileSpiderTest)
#include "mobile_spider.moc"
