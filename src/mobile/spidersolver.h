// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "spidergame.h"
#include <functional>

namespace Mobile::Spider
{
// Returns a verified winning path when found within the search limits.
// The path does not start with the avoided move, if one is given.
// An empty optional leaves solvability undetermined.
std::optional<QList<Move>> solve(const Position &start, const std::function<bool()> &canceled = {}, bool deep = false,
                                 std::optional<Move> avoid = {});
}
