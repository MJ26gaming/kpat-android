/* Copyright (C) 2023 Stephan Kulow <coolo@kde.org>
   SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "spidersolver2.h"
#include "../spider.h"

#include <algorithm>

namespace spidersolver2
{
SpiderSolver2::SpiderSolver2(Spider *dealer)
    : m_dealer(dealer)
{
}

SolverInterface::ExitStatus SpiderSolver2::patsolve(int max_positions)
{
    m_winMoves.clear();
    if (max_positions > 0) {
        // Rely on brute force hints.
        return UnableToDetermineSolvability;
    }
    if (!m_ready) {
        return MemoryLimitReached;
    }
    Options options;
    // Zero selects the automatic policy. Leave the desktop default
    // independent of the mobile application and benchmark.
    options.workers = qEnvironmentVariableIntValue("KPAT_SPIDER_WORKERS");
    options.retryWidth = qEnvironmentVariableIntValue("KPAT_SPIDER_RETRY_WIDTH");
    bool ok = false;
    int width = qEnvironmentVariableIntValue("KPAT_SPIDER_WIDTH", &ok);
    if (ok) {
        options.width = width;
    }
    try {
        const auto result = search(m_position, options, [this] { return m_cancelled.load(std::memory_order_relaxed); });
        switch (result.status) {
        case Status::Cancelled:
            return SearchAborted;
        case Status::Limit:
            return MemoryLimitReached;
        case Status::Unknown:
            return UnableToDetermineSolvability;
        case Status::NoSolution:
            return NoSolutionExists;
        case Status::Won:
            for (auto step : result.path) {
                MOVE move;
                move.from = step.kind == Step::Deal ? 11 : step.from;
                move.to = step.to;
                move.card_index = step.index;
                move.totype = step.kind == Step::Collect ? O_Type : W_Type;
                move.pri = step.kind == Step::Collect ? 127 : 0;
                m_winMoves.append(move);
            }
            return SolutionExists;
        }
    } catch (const std::bad_alloc &) {
        m_winMoves.clear();
        return MemoryLimitReached;
    }
    return UnableToDetermineSolvability;
}

void SpiderSolver2::translate_layout()
{
    // The scene joins the preceding search before taking a new snapshot.
    // Reset here so a cancellation between start() and run() is retained.
    m_cancelled = false;
    m_ready = false;
    m_position = {};
    auto copy = [](const KCardPile *pile, Position::Cards &cards) {
        for (auto *card : pile->cards()) {
            cards.push_back(card->rank() | (card->suit() << 4) | (card->isFaceUp() ? 64 : 0));
        }
    };
    try {
        for (int i = 0; i < 5; ++i) {
            auto &row = m_position.stock[i];
            copy(m_dealer->getRedeal(i), row);
            std::reverse(row.begin(), row.end());
        }
        for (int i = 0; i < 10; ++i) {
            copy(m_dealer->getStack(i), m_position.columns[i]);
        }
        for (int i = 0; i < 8; ++i) {
            m_position.completed += !m_dealer->getLeg(i)->isEmpty();
        }
        m_ready = true;
    } catch (const std::bad_alloc &) {
        // Report allocation failure through patsolve().
    }
}

MoveHint SpiderSolver2::translateMove(const MOVE &m)
{
    const PatPile *frompile = nullptr;
    if (m.from < 10)
        frompile = m_dealer->getStack(m.from);
    else
        return MoveHint();

    KCard *card = frompile->at(m.card_index);
    Q_ASSERT(card);
    Q_ASSERT(m.to < 10);
    if (m.totype == W_Type)
        return MoveHint(card, m_dealer->getStack(m.to), m.pri);

    // auto move to the off
    return MoveHint();
}

void SpiderSolver2::stopExecution()
{
    m_cancelled = true;
}
}
