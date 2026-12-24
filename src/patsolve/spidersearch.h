// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace spidersolver2
{
// Bottom to top. Stock rows are indexed by original deal number, in play
// order within each row. Bits 0-3 rank, 4-5 suit, 6 face up.
struct Position {
    using Cards = std::vector<unsigned char>;
    std::array<Cards, 10> columns;
    std::array<Cards, 5> stock;
    int completed = 0;
};

struct Step {
    enum Kind : unsigned char { Transfer, Deal, Collect };
    Kind kind;
    unsigned char from;
    unsigned char to;
    unsigned char index;
};

enum class Status { Won, NoSolution, Unknown, Cancelled, Limit };

struct Options {
    int width = 150;
    // Smaller widths to try first, in ascending order. Most wins need far
    // fewer boards, but each width that fails adds to the total time.
    std::vector<int> narrowWidths;
    int workers = 0;
    int milliseconds = 0;
    int memoryMiB = 192;
    int retryWidth = 0;
    // Look for a win that does not start with this move.
    std::optional<Step> avoid;
};

struct Result {
    Status status = Status::Unknown;
    std::vector<Step> path;
    int workers = 1;
    int depth = 0;
    int attempts = 1;
    uint64_t generated = 0;
    uint64_t unique = 0;
    uint64_t expanded = 0;
};

Result search(const Position &position, const Options &options = {}, const std::function<bool()> &cancelled = {});
}
