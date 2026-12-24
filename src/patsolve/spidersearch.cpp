/* Copyright (C) 2023 Stephan Kulow <coolo@kde.org>
   SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "spidersearch.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <exception>
#include <memory_resource>
#include <mutex>
#include <system_error>
#include <thread>

namespace spidersolver2
{
namespace
{
using Clock = std::chrono::steady_clock;
using Byte = unsigned char;
constexpr int MaxDepth = 229;
constexpr int BatchSize = 32;
constexpr int ShardBits = 4;
constexpr int Shards = 1 << ShardBits;
constexpr int Groups = 6;

// Charge capacity, including both allocations while growing a vector.
// Only allocation and deallocation touch this counter.
class Budget final : public std::pmr::memory_resource
{
public:
    explicit Budget(int mib)
        : remaining(size_t(mib) << 20)
    {
    }

private:
    std::atomic<size_t> remaining;

    void *do_allocate(size_t bytes, size_t alignment) override
    {
        size_t available = remaining.load();
        do {
            if (available < bytes) {
                throw std::bad_alloc();
            }
        } while (!remaining.compare_exchange_weak(available, available - bytes));
        return std::pmr::new_delete_resource()->allocate(bytes, alignment);
    }

    void do_deallocate(void *ptr, size_t bytes, size_t alignment) override
    {
        std::pmr::new_delete_resource()->deallocate(ptr, bytes, alignment);
        remaining += bytes;
    }

    bool do_is_equal(const std::pmr::memory_resource &other) const noexcept override
    {
        return this == &other;
    }
};

// One team per search. The caller also takes batches. A phase ends only
// after every helper stops referring to its captures, even on failure.
class Team
{
public:
    explicit Team(int count)
    {
        try {
            threads.reserve(count - 1);
            for (int i = 1; i < count; ++i) {
                threads.emplace_back([this] {
                    std::unique_lock lock(mutex);
                    int last = 0;
                    for (;;) {
                        start.wait(lock, [&] { return generation != last; });
                        if (stopping) {
                            return;
                        }
                        last = generation;
                        lock.unlock();
                        work();
                        lock.lock();
                        if (--pending == 0) {
                            done.notify_one();
                        }
                    }
                });
            }
        } catch (...) {
            join();
            throw;
        }
    }

    ~Team()
    {
        join();
    }

    template<typename Function>
    void run(int count, Function fn)
    {
        if (threads.empty() || count == 1) {
            for (int i = 0; i < count; ++i) {
                fn(i);
            }
            return;
        }
        {
            std::lock_guard lock(mutex);
            job = fn;
            next = 0;
            end = count;
            pending = threads.size();
            ++generation;
        }
        start.notify_all();
        work();
        std::unique_lock lock(mutex);
        done.wait(lock, [&] { return pending == 0; });
        job = {};
        if (failure) {
            std::rethrow_exception(failure);
        }
    }

private:
    void work()
    {
        try {
            for (;;) {
                int i = next.fetch_add(1, std::memory_order_relaxed);
                if (i >= end) {
                    return;
                }
                job(i);
            }
        } catch (...) {
            next = end;
            std::lock_guard lock(mutex);
            failure = std::current_exception();
        }
    }

    void join()
    {
        {
            std::lock_guard lock(mutex);
            stopping = true;
            ++generation;
        }
        start.notify_all();
        for (auto &thread : threads) {
            thread.join();
        }
    }

    std::vector<std::thread> threads;
    std::mutex mutex;
    std::condition_variable start, done;
    int generation = 0;
    int pending = 0;
    bool stopping = false;
    std::atomic<int> next{0};
    int end = 0;
    std::function<void(int)> job;
    std::exception_ptr failure;
};

// Preserve the original pile and deck hashes, including the signed
// tie-breaker. A hash match can prune a board, never substitute its cards.
uint64_t combine(uint64_t seed, uint64_t value)
{
    return seed ^ (value + 0x9e3779b9 + (seed << 6) + (seed >> 2));
}

int rank(Byte card)
{
    return card & 15;
}

// Summary of one column. Rescanning its cards gives the same values.
struct Pile {
    uint64_t hash = 0;
    Byte count = 0;
    Byte chaos = 0;
    Byte sequence = 0;
    Byte top = 0;
    Byte bottom = 0;

    void append(Byte card)
    {
        const bool joined = (top & 64) && top == card + 1;
        hash = combine(hash, card);
        sequence = joined ? sequence + 1 : 1;
        chaos += !joined;
        bottom = count ? bottom : card;
        top = card;
        ++count;
    }
};

struct Stock {
    const Position &position;
    uint64_t hashes[5]{};

    explicit Stock(const Position &start)
        : position(start)
    {
        for (int i = 0; i < 5; ++i) {
            for (auto card : start.stock[i]) {
                hashes[i] = combine(hashes[i], card);
            }
        }
    }
};

struct Candidate {
    int64_t id;
    uint32_t order; // Lower is better. See Expansion::evaluate().
    Step move;
    uint16_t parent;
    Byte group;
    Byte off;

    // Branches on these comparisons would be unpredictable.
    bool operator<(const Candidate &other) const
    {
        return (order < other.order) | ((order == other.order) & (id < other.id));
    }
};

// The columns share one array, bottom to top, to keep copies small.
struct Board {
    Pile piles[10];
    Byte cards[104]{};
    Byte start[11]{};
    Byte row = 5;
    Byte off = 0;

    const Byte *column(int i) const
    {
        return cards + start[i];
    }

    // Replace this board with the result of a move on another one.
    void assign(const Board &from, Step move, const Stock &stock)
    {
        std::copy(std::begin(from.piles), std::end(from.piles), piles);
        row = from.row + (move.kind == Step::Deal);
        off = from.off + (move.kind == Step::Collect ? 13 : 0);
        int size = 0;
        auto put = [&](const Byte *first, int count) {
            std::memcpy(cards + size, first, count);
            size += count;
        };
        for (int i = 0; i < 10; ++i) {
            start[i] = size;
            const int count = from.piles[i].count;
            if (move.kind == Step::Deal) {
                put(from.column(i), count);
                cards[size] = stock.position.stock[from.row][i] | 64;
                piles[i].append(cards[size++]);
            } else if (i == move.from) {
                put(from.column(i), move.index);
                if (move.index) {
                    cards[size - 1] |= 64;
                }
                piles[i] = {};
                for (int k = start[i]; k < size; ++k) {
                    piles[i].append(cards[k]);
                }
            } else {
                put(from.column(i), count);
                if (move.kind == Step::Transfer && i == move.to) {
                    const int moved = size;
                    put(from.column(move.from) + move.index, from.piles[move.from].count - move.index);
                    for (int k = moved; k < size; ++k) {
                        piles[i].append(cards[k]);
                    }
                }
            }
        }
        start[10] = size;
    }

    // Search prunes some legal splits and moves to empty columns. Never
    // infer a dead end from the pruned move list alone.
    bool blocked() const
    {
        if (row < 5) {
            return false;
        }
        for (int i = 0; i < 10; ++i) {
            const auto &from = piles[i];
            if (!from.count || from.sequence == 13) {
                return false;
            }
            for (int n = 1; n <= from.sequence; ++n) {
                for (int j = 0; j < 10; ++j) {
                    if (i != j && rank(piles[j].top) == rank(column(i)[from.count - n]) + 1) {
                        return false;
                    }
                }
            }
        }
        return true;
    }
};

// Scores the children of one board without building them. Work that they
// share is done once, and each child updates only the columns it changes.
class Expansion
{
public:
    Expansion(const Board &from, int index, const Stock &undealt)
        : board(from)
        , stock(undealt)
        , parent(index)
    {
        for (int i = 0; i < 10; ++i) {
            const auto &pile = piles[i] = board.piles[i];
            hashes[i + 1] = combine(hashes[i], pile.hash);
            topped[rank(pile.top)] |= 1u << i;
            totals.add(pile);
        }
    }

    // Identity of the board itself, as its parent would have scored it.
    uint64_t id() const
    {
        return uint64_t(evaluate(Step{}, 0, totals, board.row, board.off).id);
    }

    template<typename Emit>
    void run(Emit emitChild)
    {
        // Complete runs are explicit, forced moves in desktop demo mode.
        for (int i = 0; i < 10; ++i) {
            if (piles[i].sequence >= 13) {
                Pile cuts[14];
                shorten(i, 13, 13, cuts);
                auto sums = totals;
                sums.remove(piles[i]);
                sums.add(cuts[13]);
                const Step step{Step::Collect, Byte(i), 0, Byte(piles[i].count - 13)};
                piles[i] = cuts[13];
                emitChild(evaluate(step, i, sums, board.row, board.off + 13));
                return;
            }
        }

        const unsigned empty = topped[0];
        Pile cuts[14];
        for (int i = 0; i < 10; ++i) {
            const Pile from = piles[i];
            const Byte *cards = board.column(i);
            bool ready = false;
            for (int n = 1; n <= from.sequence; ++n) {
                const int index = from.count - n;
                const Byte card = cards[index];
                const bool broken = n < from.sequence;
                unsigned targets = topped[rank(card) + 1] & ~(1u << i);
                if (board.row < 5) {
                    targets |= empty;
                } else if (index && !broken) {
                    targets |= empty & (~empty + 1); // Any one of them will do.
                }
                for (int j = 0; targets >> j; ++j) {
                    if (!(targets >> j & 1)) {
                        continue;
                    }
                    const Pile to = piles[j];
                    if (broken && to.count && (to.top != card + 1 || to.sequence + n <= from.sequence)) {
                        continue;
                    }
                    if (!ready) {
                        shorten(i, 1, from.sequence, cuts);
                        ready = true;
                    }
                    piles[i] = cuts[n];
                    for (int k = index; k < from.count; ++k) {
                        piles[j].append(cards[k]);
                    }
                    auto sums = totals;
                    sums.remove(from);
                    sums.remove(to);
                    sums.add(piles[i]);
                    sums.add(piles[j]);
                    emitChild(evaluate(Step{Step::Transfer, Byte(i), Byte(j), Byte(index)}, std::min(i, j), sums, board.row, board.off));
                    piles[j] = to;
                }
                piles[i] = from;
            }
        }

        // Dealing changes every column, so it comes last.
        if (!empty && board.row < 5) {
            Totals sums;
            for (int i = 0; i < 10; ++i) {
                piles[i].append(stock.position.stock[board.row][i] | 64);
                sums.add(piles[i]);
            }
            emitChild(evaluate(Step{Step::Deal, board.row, 0, 0}, 0, sums, board.row + 1, board.off));
        }
    }

private:
    struct Totals {
        uint64_t tops = 0; // Four bits per rank count the columns it tops.
        int playable = 0;
        int chaos = 0;
        int empty = 0;

        void add(const Pile &pile)
        {
            tops += uint64_t(1) << (4 * rank(pile.top));
            playable += pile.sequence;
            chaos += pile.chaos;
            empty += !pile.count;
        }

        void remove(const Pile &pile)
        {
            tops -= uint64_t(1) << (4 * rank(pile.top));
            playable -= pile.sequence;
            chaos -= pile.chaos;
            empty -= !pile.count;
        }
    };

    const Board &board;
    const Stock &stock;
    const int parent;
    Pile piles[10];
    uint64_t hashes[11]{}; // Combined hash of the columns before each one.
    unsigned topped[16]{}; // Columns by the rank of their top card.
    Totals totals;

    // Set cuts[n] to a column without its last n cards, for each n in range.
    void shorten(int i, int least, int most, Pile *cuts) const
    {
        const Byte *cards = board.column(i);
        const int count = board.piles[i].count;
        Pile pile;
        if (count == most) {
            cuts[most] = pile;
        }
        for (int size = 1; size <= count - least; ++size) {
            if (size >= count - most) {
                auto &cut = cuts[count - size];
                cut = pile;
                cut.append(cards[size - 1] | 64);
            }
            pile.append(cards[size - 1]);
        }
    }

    // Columns before the first changed one keep their combined hash.
    Candidate evaluate(Step step, int first, const Totals &sums, int row, int off) const
    {
        uint64_t hash = hashes[first];
        for (int i = first; i < 10; ++i) {
            hash = combine(hash, piles[i].hash);
        }
        for (int i = 0; i < 5; ++i) {
            hash = combine(hash, i < row ? 0 : stock.hashes[i]);
        }
        // Discount a King or a bottom card connectable to another column.
        int chaos = sums.chaos - sums.empty;
        for (const auto &pile : piles) {
            const int above = rank(pile.bottom) + 1;
            const int others = int(sums.tops >> (4 * above) & 15) - (rank(pile.top) == above);
            chaos -= pile.count && (above == 14 || others > 0);
        }
        // Prefer low chaos, then more ready cards. Between boards without
        // chaos prefer more empty columns, then fewer collected cards.
        const uint32_t disorder = Byte(std::max(0, chaos));
        const uint32_t ready = Byte(sums.playable + off + sums.empty);
        const uint32_t order = disorder << 24 | (255 - ready) << 16 | (disorder ? 0 : (255 - sums.empty) << 8 | off);
        return {int64_t(hash), order, step, uint16_t(parent), Byte(5 - row), Byte(off)};
    }
};

using Candidates = std::pmr::vector<Candidate>;

int shard(uint64_t id)
{
    return int((id * 0x9e3779b97f4a7c15ULL) >> (64 - ShardBits));
}

// Linear probing keeps the global visited set at eight bytes per slot.
// Multiplication distributes the low-entropy bits of the original key.
class Seen
{
public:
    explicit Seen(Budget &budget)
        : keys(&budget)
    {
    }

    bool insert(uint64_t id)
    {
        if (!id) {
            bool first = !hasZero;
            hasZero = true;
            return first;
        }
        if (used * 4 >= keys.size() * 3) {
            Table larger(std::max<size_t>(256, keys.size() * 2), 0, keys.get_allocator());
            for (auto key : keys) {
                if (key) {
                    put(larger, key);
                }
            }
            keys.swap(larger);
        }
        if (!put(keys, id)) {
            return false;
        }
        ++used;
        return true;
    }

private:
    using Table = std::pmr::vector<uint64_t>;
    Table keys;
    size_t used = 0;
    bool hasZero = false;

    static bool put(Table &table, uint64_t key)
    {
        size_t mask = table.size() - 1;
        size_t pos = ((key ^ (key >> 32)) * 0x9e3779b97f4a7c15ULL) & mask;
        while (table[pos]) {
            if (table[pos] == key) {
                return false;
            }
            pos = (pos + 1) & mask;
        }
        table[pos] = key;
        return true;
    }
};

struct Batch {
    std::pmr::vector<Candidates> bins;

    explicit Batch(Budget &budget)
        : bins(&budget)
    {
        bins.resize(Shards);
    }
};

struct Partition {
    Seen seen;
    std::pmr::vector<Candidates> groups;

    explicit Partition(Budget &budget)
        : seen(budget)
        , groups(&budget)
    {
        groups.resize(Groups);
    }
};

bool valid(const Position &position)
{
    if (position.completed < 0 || position.completed > 8) {
        return false;
    }
    auto validCards = [](const auto &cards) {
        return cards.size() <= 104 && std::all_of(cards.begin(), cards.end(), [](Byte c) {
            return c < 128 && rank(c) >= 1 && rank(c) <= 13;
        });
    };
    size_t total = position.completed * 13;
    for (const auto &cards : position.columns) {
        if (!validCards(cards) || (!cards.empty() && !(cards.back() & 64))) {
            return false;
        }
        total += cards.size();
    }
    bool started = false;
    for (const auto &cards : position.stock) {
        started |= !cards.empty();
        if (started && (cards.size() != 10 || !validCards(cards))) {
            return false;
        }
        total += cards.size();
    }
    return total == 104;
}

Status attempt(const Position &position, int width, const std::optional<Step> &avoid, Budget &budget, Team &team, Result &result, const std::function<bool()> &stop)
{
    Stock stock(position);
    std::pmr::vector<Board> beam(&budget), next(&budget);
    beam.resize(1);
    auto &initial = beam.front();
    initial.off = 13 * position.completed;
    for (int i = 0; i < 5; ++i) {
        if (!position.stock[i].empty()) {
            initial.row = i;
            break;
        }
    }
    int size = 0;
    for (int i = 0; i < 10; ++i) {
        initial.start[i] = size;
        for (auto card : position.columns[i]) {
            initial.piles[i].append(card);
            initial.cards[size++] = card;
        }
    }
    initial.start[10] = size;

    // The moves that led to each retained board, by depth.
    struct Link {
        Step move;
        uint16_t parent;
    };
    std::pmr::vector<std::pmr::vector<Link>> history(&budget);

    const auto avoided = [&avoid](Step step) {
        return avoid && step.kind == avoid->kind
            && (step.kind == Step::Deal || (step.from == avoid->from && step.to == avoid->to && step.index == avoid->index));
    };

    std::pmr::vector<Batch> batches(&budget);
    std::pmr::vector<Partition> partitions(&budget);
    for (int i = 0; i < Shards; ++i) {
        partitions.emplace_back(budget);
    }
    std::pmr::vector<Candidates> groups(&budget);
    groups.resize(Groups);
    Candidates selected(&budget);
    if (avoid) {
        // Do not return to the start and make the avoided move from there.
        const auto id = Expansion(initial, 0, stock).id();
        partitions[shard(id)].seen.insert(id);
    }

    for (int depth = 1; depth <= MaxDepth; ++depth) {
        if (stop()) {
            return Status::Cancelled;
        }
        int count = (int(beam.size()) + BatchSize - 1) / BatchSize;
        while (int(batches.size()) < count) {
            batches.emplace_back(budget);
        }
        team.run(count, [&](int b) {
            auto &bins = batches[b].bins;
            for (auto &bin : bins) {
                bin.clear();
            }
            int end = std::min(int(beam.size()), (b + 1) * BatchSize);
            for (int i = b * BatchSize; i < end; ++i) {
                Expansion(beam[i], i, stock).run([&](const Candidate &candidate) {
                    if (depth > 1 || !avoided(candidate.move)) {
                        bins[shard(candidate.id)].push_back(candidate);
                    }
                });
            }
        });
        if (stop()) {
            return Status::Cancelled;
        }
        // Each partition has one writer. Visiting batches in input order
        // gives a duplicate to the same parent at every worker count.
        team.run(Shards, [&](int s) {
            auto &partition = partitions[s];
            for (auto &group : partition.groups) {
                group.clear();
            }
            for (int b = 0; b < count; ++b) {
                for (const auto &candidate : batches[b].bins[s]) {
                    if (partition.seen.insert(candidate.id)) {
                        partition.groups[candidate.group].push_back(candidate);
                    }
                }
            }
        });
        if (stop()) {
            return Status::Cancelled;
        }
        team.run(Groups, [&](int g) {
            auto &group = groups[g];
            group.clear();
            for (const auto &partition : partitions) {
                const auto &part = partition.groups[g];
                group.insert(group.end(), part.begin(), part.end());
            }
            // A winning board has zero chaos and maximal readiness
            // (104 collected plus ten empty columns), so survives selection.
            if (int(group.size()) > width) {
                std::nth_element(group.begin(), group.begin() + width, group.end());
            }
        });
        // Count completed expansion phases only, including on cancellation.
        result.depth = depth;
        result.expanded += beam.size();
        for (int b = 0; b < count; ++b) {
            for (const auto &bin : batches[b].bins) {
                result.generated += bin.size();
            }
        }
        selected.clear();
        for (const auto &group : groups) {
            result.unique += group.size();
        }
        for (auto &group : groups) {
            selected.insert(selected.end(), group.begin(), group.begin() + std::min(width, int(group.size())));
        }
        if (selected.empty()) {
            return depth == 1 && !avoid && beam.front().blocked() ? Status::NoSolution : Status::Unknown;
        }
        std::sort(selected.begin(), selected.end());
        next.resize(selected.size());
        auto &links = history.emplace_back(selected.size());
        for (size_t i = 0; i < selected.size(); ++i) {
            const Candidate &candidate = selected[i];
            links[i] = {candidate.move, candidate.parent};
            if (candidate.off == 104) {
                result.path.resize(depth);
                for (int step = depth - 1, at = int(i); step >= 0; --step) {
                    result.path[step] = history[step][at].move;
                    at = history[step][at].parent;
                }
                return Status::Won;
            }
            next[i].assign(beam[candidate.parent], candidate.move, stock);
        }
        beam.swap(next);
    }
    return Status::Unknown;
}
}

Result search(const Position &position, const Options &options, const std::function<bool()> &cancelled)
{
    Result result;
    std::vector<int> widths = options.narrowWidths;
    widths.push_back(options.width);
    if (options.retryWidth) {
        widths.push_back(options.retryWidth);
    }
    const bool ascending = std::adjacent_find(widths.begin(), widths.end(), std::greater_equal<int>()) == widths.end();
    if (!valid(position) || !ascending || widths.front() < 1 || widths.back() > 2000 || options.workers < 0 || options.workers > 8
        || options.memoryMiB < 1 || options.memoryMiB > 1024 || options.milliseconds < 0) {
        result.status = Status::Limit;
        return result;
    }
    const auto start = Clock::now();
    bool aborted = false;
    auto stop = [&] {
        aborted = aborted || (cancelled && cancelled());
        return aborted || (options.milliseconds && Clock::now() - start >= std::chrono::milliseconds(options.milliseconds));
    };
    result.workers = options.workers ? options.workers : std::clamp(int(std::thread::hardware_concurrency()) - 1, 1, 4);
    try {
        if (stop()) {
            result.status = Status::Cancelled;
        } else if (position.completed == 8) {
            result.status = Status::Won;
        } else {
            Budget budget(options.memoryMiB);
            Team team(result.workers);
            result.attempts = 0;
            for (const int width : widths) {
                ++result.attempts;
                result.status = attempt(position, width, options.avoid, budget, team, result, stop);
                if (result.status != Status::Unknown || stop()) {
                    break;
                }
            }
        }
    } catch (const std::bad_alloc &) {
        result.status = Status::Limit;
    } catch (const std::system_error &) {
        result.status = Status::Limit;
    }
    if (stop()) {
        result.status = aborted ? Status::Cancelled : Status::Limit;
        result.path.clear();
    }
    return result;
}
}
