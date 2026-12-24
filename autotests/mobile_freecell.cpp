// SPDX-License-Identifier: GPL-2.0-or-later
#include "freecellgame.h"

#include <QSet>
#include <QTest>

using namespace Mobile;
using namespace Mobile::Freecell;

class FreecellTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void numberedDeal();
    void sequenceLimit();
    void cellsAndFoundations();
    void hints();
    void hintsNeverRepeat();
    void resume();
    void win();
};

void FreecellTest::numberedDeal()
{
    // Published layout of Microsoft deal 1, which desktop KPat shares.
    const QList<QByteArray> rows{"JD 2D 9H JC 5D 7H 7C 5H", "KD KC 9S 5S AD QC KH 3H", "2S KS 9D QD JS AS AH 3C", "4C 5C TS QH 4H AC 4D 7S",
                                 "3S TD 4S TH 8H 2C JH 7D", "6D 8S 8D QS 6C 3D 8C TC", "6S 9C 2H 6H"};
    const auto position = Position::initial(1);
    for (int row = 0; row < rows.size(); ++row) {
        const auto cards = rows[row].split(' ');
        for (int column = 0; column < cards.size(); ++column) {
            const auto suit = Suit(QByteArray("CDHS").indexOf(cards[column][1]));
            const int rank = int(QByteArray("?A23456789TJQK").indexOf(cards[column][0]));
            QCOMPARE(position.piles[column].at(row), makeCard(rank, suit));
        }
    }
    QCOMPARE(position.piles[0].size(), 7);
    QCOMPARE(position.piles[7].size(), 6);
}

void FreecellTest::sequenceLimit()
{
    Position position;
    for (int column = 0; column < Columns; ++column) {
        position.piles[column] = QByteArray(1, makeCard(13, Clubs));
    }
    // Six alternating cards, and a red nine that accepts them.
    position.piles[0].clear();
    for (int rank = 8; rank >= 3; --rank) {
        position.piles[0].append(makeCard(rank, rank % 2 ? Hearts : Spades));
    }
    position.piles[1] = QByteArray(1, makeCard(9, Diamonds));
    QCOMPARE(position.movableFrom(0), 0);
    QVERIFY(!position.canApply({0, 0, 1})); // Four cells carry five cards.

    position.piles[2].clear();
    QVERIFY(position.canApply({0, 0, 1})); // An empty column doubles that.
    QVERIFY(!position.canApply({0, 0, 2})); // It does not count as its own destination.
    QVERIFY(position.canApply({0, 1, 2}));

    for (int cell = 0; cell < 3; ++cell) {
        position.piles[Reserve + cell] = QByteArray(1, makeCard(12, Clubs));
    }
    QVERIFY(!position.canApply({0, 0, 1})); // (1 + 1) * 2 cards.
    QVERIFY(position.canApply({0, 4, 2}));
    QVERIFY(!position.canApply({0, 3, 2}));
}

void FreecellTest::cellsAndFoundations()
{
    Position position;
    for (int column = 0; column < Columns; ++column) {
        position.piles[column] = QByteArray(1, makeCard(13, Clubs));
    }
    position.piles[0].append(makeCard(1, Hearts)).append(makeCard(5, Clubs));
    QVERIFY(position.apply({0, 2, Reserve}));
    QVERIFY(!position.canApply({1, 0, Reserve}));
    // A tap must not shuffle a card between cells.
    QVERIFY(!position.preferredMove(Reserve, 0));
    QVERIFY(!position.canApply({0, 1, Foundation + Spades}));
    const auto tap = position.preferredMove(0, 1);
    QVERIFY(tap && tap->to == Foundation + Hearts);
    QVERIFY(position.apply(*tap));
    QVERIFY(!position.canApply({Foundation + Hearts, 0, 1}));
}

void FreecellTest::hints()
{
    Position position;
    for (int column = 0; column < Columns; ++column) {
        position.piles[column].append(makeCard(13, Clubs)).append(makeCard(9, Clubs));
    }
    // Uncover the ace instead of spending a cell elsewhere.
    position.piles[4].append(makeCard(1, Hearts)).append(makeCard(5, Clubs));
    auto move = position.hint();
    QVERIFY(move);
    QCOMPARE(move->from, 4);
    QVERIFY(move->to >= Reserve && move->to < Foundation);
    QVERIFY(position.apply(*move));
    move = position.hint();
    QVERIFY(move);
    QCOMPARE(move->from, 4);
    QCOMPARE(move->to, Foundation + Hearts);
}

void FreecellTest::hintsNeverRepeat()
{
    for (int number = 1; number <= 200; ++number) {
        Game game(number);
        QSet<QByteArray> seen;
        while (const auto move = game.position().hint()) {
            const auto key = QByteArrayList(game.position().piles.begin(), game.position().piles.end()).join('\0');
            QVERIFY2(!seen.contains(key), qPrintable(QStringLiteral("deal %1").arg(number)));
            seen.insert(key);
            QVERIFY(game.play(*move));
        }
    }
}

void FreecellTest::resume()
{
    Game game(1);
    QVERIFY(game.play({0, 6, Reserve}));
    QVERIFY(game.play({1, 6, Reserve + 1}));
    const auto latest = game.position().piles;
    QVERIFY(game.undo());
    auto loaded = Game::fromJson(game.toJson());
    QVERIFY(loaded);
    QCOMPARE(loaded->position().piles, game.position().piles);
    QVERIFY(loaded->redo());
    QCOMPARE(loaded->position().piles, latest);
}

void FreecellTest::win()
{
    Position position;
    for (auto suit : {Clubs, Diamonds, Hearts, Spades}) {
        for (int rank = 1; rank <= 13; ++rank) {
            position.piles[Foundation + suit].append(makeCard(rank, suit));
        }
    }
    position.piles[Reserve].append(position.piles[Foundation + Spades].back());
    position.piles[Foundation + Spades].chop(1);
    QVERIFY(!position.won());
    const auto move = position.hint();
    QVERIFY(move && position.apply(*move));
    QVERIFY(position.won());
    QVERIFY(!position.hint());
}

QTEST_GUILESS_MAIN(FreecellTest)
#include "mobile_freecell.moc"
