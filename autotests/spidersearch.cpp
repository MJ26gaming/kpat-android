// SPDX-License-Identifier: GPL-2.0-or-later
#include "patsolve/spidersearch.h"
#include "shuffle.h"

#include <QTest>
#include <atomic>
#include <future>

using namespace spidersolver2;

namespace
{
Position deal(int number, int suits)
{
    QList<unsigned char> cards;
    for (int copy = 0; copy < 2; ++copy) {
        for (int rank = 1; rank <= 13; ++rank) {
            for (int suit = 0; suit < 4; ++suit) {
                cards.append(rank | ((suits == 1 ? 3 : suit) << 4));
            }
        }
    }
    cards = KpatShuffle::shuffled(cards, number);
    Position position;
    for (int i = 0; i < 54; ++i) {
        position.columns[i % 10].push_back(cards.takeLast() | (i >= 44 ? 64 : 0));
    }
    for (auto &row : position.stock) {
        for (int i = 0; i < 10; ++i) {
            row.insert(row.begin(), cards.takeLast());
        }
    }
    return position;
}
}

class SpiderSearchTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void endgame()
    {
        Position position;
        position.completed = 7;
        for (int rank = 13; rank >= 2; --rank) {
            position.columns[0].push_back(64 + rank);
        }
        position.columns[1] = {65};
        const auto result = search(position);
        QCOMPARE(result.status, Status::Won);
        QCOMPARE(result.path.size(), size_t(2));
        QCOMPARE(result.path[0].kind, Step::Transfer);
        QCOMPARE(result.path[0].from, 1);
        QCOMPARE(result.path[0].to, 0);
        QCOMPARE(result.path[1].kind, Step::Collect);
        QCOMPARE(result.path[1].from, 0);
        position.columns = {};
        position.completed = 8;
        QCOMPARE(search(position).status, Status::Won);
    }

    void blocked()
    {
        Position position;
        // All tops are Kings or Aces. No empty space or stock.
        for (int copy = 0; copy < 8; ++copy) {
            for (int rank = 2; rank <= 12; ++rank) {
                position.columns[copy].push_back(rank);
            }
            position.columns[copy].push_back(77);
            position.columns[8 + copy % 2].push_back(65);
        }
        QCOMPARE(search(position).status, Status::NoSolution);

        // Only legal transfer is a split that fails the enlargement rule.
        position.columns[0].back() = 66;
        position.columns[0].push_back(65);
        position.columns[1].back() = 66;
        position.columns[8].pop_back();
        for (int i = 8; i < 10; ++i) {
            position.columns[i].back() = 77;
        }
        QCOMPARE(search(position).status, Status::Unknown);
    }

    void deterministic()
    {
        // Original hash-only pile interning confuses a hidden 9,K with
        // a hidden 8 and exposed Q of Spades on this deal.
        const auto position = deal(1, 1);
        Options options;
        options.workers = 1;
        const auto expected = search(position, options);
        QCOMPARE(expected.status, Status::Won);
        QCOMPARE(expected.generated, uint64_t(1110432));
        QCOMPARE(expected.unique, uint64_t(890074));
        for (int workers : {0, 2, 4, 6, 8, 4}) {
            options.workers = workers;
            const auto result = search(position, options);
            QCOMPARE(result.status, expected.status);
            QCOMPARE(result.generated, expected.generated);
            QCOMPARE(result.unique, expected.unique);
            QCOMPARE(result.expanded, expected.expanded);
            QCOMPARE(result.path.size(), expected.path.size());
            for (size_t i = 0; i < result.path.size(); ++i) {
                QCOMPARE(result.path[i].kind, expected.path[i].kind);
                QCOMPARE(result.path[i].from, expected.path[i].from);
                QCOMPARE(result.path[i].to, expected.path[i].to);
                QCOMPARE(result.path[i].index, expected.path[i].index);
            }
        }
    }

    void limits()
    {
        const auto position = deal(8, 4);
        Options options;
        options.workers = 4;
        QCOMPARE(search(position, options).status, Status::Unknown);
        options.retryWidth = 300;
        auto result = search(position, options);
        QCOMPARE(result.status, Status::Won);
        QCOMPARE(result.attempts, 2);
        options.memoryMiB = 1;
        QCOMPARE(search(position, options).status, Status::Limit);
        options.memoryMiB = 192;
        options.milliseconds = 1;
        QCOMPARE(search(position, options).status, Status::Limit);
        options.milliseconds = 0;
        options.width = 2001;
        QCOMPARE(search(position, options).status, Status::Limit);
    }

    void cancellation()
    {
        // Simulate an owner cancelling and joining before replacing the
        // snapshot. An unrelated search must not see any of these stops.
        const auto position = deal(1, 1);
        auto other = std::async(std::launch::async, [&] { return search(position); });
        for (int i = 0; i < 20; ++i) {
            std::atomic<bool> cancel{false};
            std::promise<void> started;
            auto ready = started.get_future();
            auto running = std::async(std::launch::async, [&] {
                int polls = 0;
                return search(position, {}, [&] {
                    if (++polls == 15) {
                        started.set_value();
                    }
                    return cancel.load();
                });
            });
            const auto status = ready.wait_for(std::chrono::seconds(5));
            cancel = true;
            cancel = true;
            QCOMPARE(status, std::future_status::ready);
            const auto result = running.get();
            QCOMPARE(result.status, Status::Cancelled);
            QVERIFY(result.path.empty());
        }
        QCOMPARE(other.get().status, Status::Won);
    }
};

QTEST_GUILESS_MAIN(SpiderSearchTest)
#include "spidersearch.moc"
