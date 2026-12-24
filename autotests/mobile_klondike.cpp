// SPDX-License-Identifier: GPL-2.0-or-later
#include "klondikegame.h"

#include <QJsonObject>
#include <QSet>
#include <QTest>

using namespace Mobile;
using namespace Mobile::Klondike;

class KlondikeTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void numberedDeal();
    void tableauAndFoundations();
    void stockAndResume();
    void hints();
    void hintsNeverRepeat();
    void win();
};

void KlondikeTest::numberedDeal()
{
    // Independently transcribed from the desktop rank-major shuffle and deal.
    const std::array expected{"44", "2577", "0c027b", "152c3566", "1239060b76", "2732092a1741", "211d032d082945"};
    Game game(24);
    for (int column = 0; column < Columns; ++column) {
        QCOMPARE(game.position().piles[column].toHex(), QByteArray(expected[column]));
    }
    QCOMPARE(game.position().piles[Stock].size(), 24);
    QVERIFY(game.play({Stock, -1, Waste}));
    QCOMPARE(game.position().piles[Waste].toHex(), QByteArray("4a"));
}

void KlondikeTest::tableauAndFoundations()
{
    Position position;
    position.piles[0].append(makeCard(10, Clubs, false)).append(makeCard(7, Spades)).append(makeCard(6, Hearts));
    position.piles[1] = QByteArray(1, makeCard(8, Diamonds));
    position.piles[2] = QByteArray(1, makeCard(8, Clubs));
    QCOMPARE(position.movableFrom(0), 1);
    QVERIFY(!position.canApply({0, 0, 1}));
    QVERIFY(!position.canApply({0, 1, 2}));
    QVERIFY(!position.canApply({0, 1, 3}));
    QVERIFY(position.apply({0, 1, 1}));
    QVERIFY(faceUp(position.piles[0].back()));
    QCOMPARE(position.piles[1].size(), 3);
    position.piles[Waste].append(makeCard(13, Clubs)).append(makeCard(1, Hearts));
    QVERIFY(!position.canApply({Waste, 0, 3}));
    QVERIFY(!position.canApply({Waste, 1, Foundation + Spades}));
    QVERIFY(position.apply({Waste, 1, Foundation + Hearts}));
    QVERIFY(position.apply({Waste, 0, 3}));
    QVERIFY(!position.apply({Foundation + Hearts, 0, 1}));
}

void KlondikeTest::stockAndResume()
{
    Game game(24);
    const auto stock = game.position().piles[Stock];
    for (int draw = 0; draw < stock.size(); ++draw) {
        QVERIFY(game.play({Stock, -1, Waste}));
    }
    QVERIFY(game.position().piles[Stock].isEmpty());
    QVERIFY(game.play({Stock, -1, Waste}));
    QCOMPARE(game.position().piles[Stock], stock);
    QVERIFY(game.undo());
    auto loaded = Game::fromJson(game.toJson());
    QVERIFY(loaded && loaded->canRedo());
    QCOMPARE(loaded->position().piles[Waste].size(), stock.size());
    QVERIFY(loaded->redo());
    QCOMPARE(loaded->position().piles[Stock], stock);
    QVERIFY(loaded->play({Stock, -1, Waste}));
    QCOMPARE(loaded->position().piles[Waste].toHex(), QByteArray("4a"));
}

void KlondikeTest::hints()
{
    // The six could move sideways forever. The stock holds a playable card.
    Position position;
    position.piles[0].append(makeCard(7, Spades)).append(makeCard(6, Hearts));
    position.piles[1] = QByteArray(1, makeCard(7, Clubs));
    position.piles[Stock].append(makeCard(1, Clubs, false)).append(makeCard(9, Clubs, false));
    auto move = position.hint();
    QVERIFY(move);
    QCOMPARE(move->from, Stock);
    QVERIFY(position.apply(*move));
    move = position.hint();
    QVERIFY(move && move->from == Stock && position.apply(*move));
    move = position.hint();
    QVERIFY(move);
    QCOMPARE(move->to, Foundation + Clubs);
    QVERIFY(position.apply(*move));
    // Only the nine remains, and it has nowhere to go.
    QVERIFY(!position.hint());
}

void KlondikeTest::hintsNeverRepeat()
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

void KlondikeTest::win()
{
    Position position;
    for (auto suit : {Clubs, Diamonds, Hearts, Spades}) {
        for (int rank = 1; rank <= 13; ++rank) {
            position.piles[Foundation + suit].append(makeCard(rank, suit));
        }
    }
    position.piles[Waste].append(position.piles[Foundation + Spades].back());
    position.piles[Foundation + Spades].chop(1);
    QVERIFY(!position.won());
    QVERIFY(position.apply({Waste, 0, Foundation + Spades}));
    QVERIFY(position.won());
    QVERIFY(!position.canApply({Stock, -1, Waste}));
}

QTEST_GUILESS_MAIN(KlondikeTest)
#include "mobile_klondike.moc"
