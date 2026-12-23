/* Copyright (C) 2023 Stephan Kulow <coolo@kde.org>
   SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "spidersearch.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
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

struct Column {
    uint64_t hash = 0;
    Byte cards[104]{};
    int count = 0;
    int chaos = 0;
    int sequence = 0;

    Byte top() const
    {
        return count ? cards[count - 1] : 0;
    }

    void append(Byte card)
    {
        hash = combine(hash, card);
        if (count && (top() & 64) && top() == card + 1) {
            ++sequence;
        } else {
            sequence = 1;
            ++chaos;
        }
        cards[count++] = card;
    }

    void truncate(int size)
    {
        count = chaos = sequence = 0;
        hash = 0;
        for (int i = 0; i < size; ++i) {
            append(cards[i] | (i + 1 == size ? 64 : 0));
        }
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
    Step move;
    uint16_t parent;
    Byte group;
    Byte off;
    Byte chaos;
    Byte ready;
    Byte empty;

    bool operator<(const Candidate &other) const
    {
        if (chaos != other.chaos) {
            return chaos < other.chaos;
        }
        if (ready != other.ready) {
            return ready > other.ready;
        }
        if (!chaos) {
            if (empty != other.empty) {
                return empty > other.empty;
            }
            if (off != other.off) {
                return off < other.off;
            }
        }
        return id < other.id;
    }
};

struct Board {
    Column columns[10];
    int row = 5;
    int off = 0;
    Step path[MaxDepth]{};

    // Search prunes some legal splits and moves to empty columns. Never
    // infer a dead end from the pruned move list alone.
    bool blocked() const
    {
        if (row < 5) {
            return false;
        }
        for (const auto &from : columns) {
            if (!from.count || from.sequence == 13) {
                return false;
            }
            for (int n = 1; n <= from.sequence; ++n) {
                for (const auto &to : columns) {
                    if (&from != &to && rank(to.top()) == rank(from.cards[from.count - n]) + 1) {
                        return false;
                    }
                }
            }
        }
        return true;
    }

    // Complete runs are explicit, forced moves in desktop demo mode.
    template<typename Emit>
    void moves(Emit emitMove) const
    {
        bool empty = false;
        for (int i = 0; i < 10; ++i) {
            if (columns[i].sequence >= 13) {
                emitMove(Step{Step::Collect, Byte(i), 0, Byte(columns[i].count - 13)});
                return;
            }
            empty |= !columns[i].count;
        }
        for (int i = 0; i < 10; ++i) {
            const auto &from = columns[i];
            for (int n = 1; n <= from.sequence; ++n) {
                int index = from.count - n;
                Byte card = from.cards[index];
                bool broken = n < from.sequence;
                bool usedEmpty = false;
                for (int j = 0; j < 10; ++j) {
                    if (i == j) {
                        continue;
                    }
                    const auto &to = columns[j];
                    if (to.count) {
                        if (rank(to.top()) != rank(card) + 1) {
                            continue;
                        }
                        if (broken && (to.top() != card + 1 || to.sequence + n <= from.sequence)) {
                            continue;
                        }
                    } else if (row == 5) {
                        if (usedEmpty || !index || broken) {
                            continue;
                        }
                        usedEmpty = true;
                    }
                    emitMove(Step{Step::Transfer, Byte(i), Byte(j), Byte(index)});
                }
            }
        }
        if (!empty && row < 5) {
            emitMove(Step{Step::Deal, Byte(row), 0, 0});
        }
    }

    void apply(Step move, const Stock &stock)
    {
        if (move.kind == Step::Deal) {
            const auto &cards = stock.position.stock[row++];
            for (int i = 0; i < 10; ++i) {
                columns[i].append(cards[i] | 64);
            }
        } else {
            auto &from = columns[move.from];
            if (move.kind == Step::Collect) {
                off += 13;
            } else {
                for (int i = move.index; i < from.count; ++i) {
                    columns[move.to].append(from.cards[i]);
                }
            }
            from.truncate(move.index);
        }
    }

    Candidate evaluate(int parent, Step step, const Stock &stock) const
    {
        uint64_t hash = 0;
        int playable = 0;
        int chaos = 0;
        int empty = 0;
        unsigned tops = 0, repeated = 0;
        for (const auto &column : columns) {
            hash = combine(hash, column.hash);
            playable += column.sequence;
            chaos += column.chaos;
            empty += !column.count;
            unsigned bit = 1u << rank(column.top());
            repeated |= tops & bit;
            tops |= bit;
        }
        for (int i = 0; i < 5; ++i) {
            hash = combine(hash, i < row ? 0 : stock.hashes[i]);
        }
        // Discount a King or a bottom card connectable to another
        // column. Exclude this column's top unless its rank occurs twice.
        for (const auto &column : columns) {
            if (column.count) {
                int bottom = rank(column.cards[0]);
                unsigned others = (tops ^ (1u << rank(column.top()))) | repeated;
                chaos -= bottom == 13 || (others & (1u << (bottom + 1)));
            }
        }
        return {int64_t(hash), step, uint16_t(parent), Byte(5 - row), Byte(off),
                Byte(std::max(0, chaos - empty)), Byte(playable + off + empty), Byte(empty)};
    }
};

using Candidates = std::pmr::vector<Candidate>;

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

Status attempt(const Position &position, int width, Budget &budget, Team &team, Result &result, const std::function<bool()> &stop)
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
    for (int i = 0; i < 10; ++i) {
        for (auto card : position.columns[i]) {
            initial.columns[i].append(card);
        }
    }

    std::pmr::vector<Batch> batches(&budget);
    std::pmr::vector<Partition> partitions(&budget);
    for (int i = 0; i < Shards; ++i) {
        partitions.emplace_back(budget);
    }
    std::pmr::vector<Candidates> groups(&budget);
    groups.resize(Groups);
    Candidates selected(&budget);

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
                const Board &parent = beam[i];
                Board child = parent;
                parent.moves([&](Step step) {
                    child.apply(step, stock);
                    auto candidate = child.evaluate(i, step, stock);
                    uint64_t mixed = uint64_t(candidate.id) * 0x9e3779b97f4a7c15ULL;
                    bins[mixed >> (64 - ShardBits)].push_back(candidate);
                    // Deal and collection are always last. Other children
                    // need only the two changed columns restored.
                    if (step.kind == Step::Transfer) {
                        child.columns[step.from] = parent.columns[step.from];
                        child.columns[step.to] = parent.columns[step.to];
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
            return depth == 1 && beam.front().blocked() ? Status::NoSolution : Status::Unknown;
        }
        std::sort(selected.begin(), selected.end());
        next.resize(selected.size());
        for (size_t i = 0; i < selected.size(); ++i) {
            const Candidate &candidate = selected[i];
            Board &child = next[i];
            child = beam[candidate.parent];
            child.apply(candidate.move, stock);
            child.path[depth - 1] = candidate.move;
            if (candidate.off == 104) {
                result.path.assign(child.path, child.path + depth);
                return Status::Won;
            }
        }
        beam.swap(next);
    }
    return Status::Unknown;
}
}

Result search(const Position &position, const Options &options, const std::function<bool()> &cancelled)
{
    Result result;
    if (!valid(position) || options.width < 1 || options.width > 2000 || options.workers < 0 || options.workers > 8
        || options.memoryMiB < 1 || options.memoryMiB > 1024 || options.milliseconds < 0
        || (options.retryWidth && (options.retryWidth <= options.width || options.retryWidth > 2000))) {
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
            result.status = attempt(position, options.width, budget, team, result, stop);
            if (result.status == Status::Unknown && options.retryWidth && !stop()) {
                ++result.attempts;
                result.status = attempt(position, options.retryWidth, budget, team, result, stop);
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
