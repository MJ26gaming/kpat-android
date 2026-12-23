# SPDX-License-Identifier: GPL-2.0-or-later
"""Build-time adapter for the original desktop search, without KDE scene dependencies."""
import subprocess
import sys

source = subprocess.check_output(
    ["git", "show", "77d82731:src/patsolve/spidersolver2.cpp"], text=True
)
def omit(start, end):
    global source
    i = source.index(start)
    source = source[:i] + source[source.index(end, i):]

omit('#include "spidersolver2.h"', '#include <algorithm>')
omit('    Card(KCard', '    inline bool is_faceup')
omit('    MOVE to_MOVE', '};')
omit('MOVE Move::to_MOVE', 'const int MAX_CARDS')
omit('    const Pile *translatePile', '    const Pile *createPile')
omit('void Deck::translate', 'MemoryManager *MemoryManager::m_self')
source = source[:source.index('const Pile *MemoryManager::translatePile')]
source = source.replace('void translate(const Spider *dealer)', 'void translate(const Position &position)')
source = source.replace('SolverInterface::ExitStatus', 'Status').replace('SolverInterface::SolutionExists', 'Status::Won')
source = source.replace('SolverInterface::MemoryLimitReached', 'Status::Limit').replace('SolverInterface::NoSolutionExists', 'Status::NoSolution')
source = source.replace('SolverInterface::UnableToDetermineSolvability', 'Status::Unknown')
source = source.replace('Q_ASSERT', 'assert')
source = source.replace('static volatile bool stop_exec = false;', '''
static int LEVEL_CAP;
static constexpr int AVG_OPTIONS = 50;
static Result stats;
''')
source = source.replace('while (!stop_exec) {', 'while (true) { stats.depth = depth;')
source = source.replace('unvisited[i].getMoves', '++stats.expanded; unvisited[i].getMoves')
source = source.replace('size_t deck_index =', '++stats.generated; size_t deck_index =')
source = source.replace('seen.insert(hash);', 'seen.insert(hash); ++stats.unique;')
# Optional control changes only pile interning, retaining deck hashes,
# scoring, ordering and the original serial algorithm.
if "--exact" in sys.argv:
    source = source.replace("std::unordered_map<uint64_t, Pile *>", "std::unordered_multimap<uint64_t, Pile *>")
    omit("    auto search = pilemap.find", "    Pile *p = new Pile;")
    source = source.replace("    Pile *p = new Pile;", """
    auto range = pilemap.equal_range(seed);
    for (auto it = range.first; it != range.second; ++it) {
        const auto *pile = it->second;
        if (pile->count == count && !memcmp(pile->cards, cards, count))
            return pile;
    }
    Pile *p = new Pile;""")
print('#include "spidersearch.h"\n#include <cassert>')
print(source)
print("""
void Deck::translate(const Position &position)
{
    makeEmpty();
    for (int i = 0; i < 5; ++i)
        for (auto c : position.stock[i])
            talon[i] = talon[i]->addCard(Card(c));
    for (int i = 0; i < 10; ++i)
        for (auto c : position.columns[i])
            play[i] = play[i]->addCard(Card(c));
    for (int i = 0; i < position.completed; ++i)
        off = off->addCard(Card(77));
}

Result search(const Position &position, const Options &options, const std::function<bool()> &)
{
    LEVEL_CAP = options.width;
    stats = {};
    MemoryManager manager;
    Deck deck;
    deck.translate(position);
    stats.status = deck.shortestPath();
    for (auto m : deck.getWinMoves())
        stats.path.push_back({m.off ? Step::Collect : m.talon ? Step::Deal : Step::Transfer, m.from, m.to, m.index});
    return stats;
}
}
""")
