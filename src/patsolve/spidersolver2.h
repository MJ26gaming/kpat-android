/* Copyright (C) 2023 Stephan Kulow <coolo@kde.org>
  SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef SPIDERSOLVER2_H
#define SPIDERSOLVER2_H

#include "solverinterface.h"
#include "spidersearch.h"
#include <atomic>

class Spider;

namespace spidersolver2
{
class SpiderSolver2 : public SolverInterface
{
public:
    SpiderSolver2(Spider *dealer);
    ExitStatus patsolve(int max_positions = -1) override;
    void translate_layout() override;
    MoveHint translateMove(const MOVE &m) override;

    void stopExecution() override;
    QList<MOVE> firstMoves() const override
    {
        return m_firstMoves;
    }
    QList<MOVE> winMoves() const override
    {
        return m_winMoves;
    }

private:
    Spider *m_dealer;
    Position m_position;
    std::atomic<bool> m_cancelled{false};
    bool m_ready = false;
    QList<MOVE> m_firstMoves;
    QList<MOVE> m_winMoves;
};
}

#endif
