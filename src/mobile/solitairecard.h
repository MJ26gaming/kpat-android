// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace Mobile
{
using Card = char;
enum Suit { Clubs, Diamonds, Hearts, Spades };
constexpr int rank(Card card)
{
    return card & 15;
}

constexpr Suit suit(Card card)
{
    return Suit((card >> 4) & 3);
}

constexpr bool faceUp(Card card)
{
    return card & 64;
}

constexpr Card makeCard(int rank, Suit suit, bool up = true)
{
    return char(rank | (suit << 4) | (up ? 64 : 0));
}
}
