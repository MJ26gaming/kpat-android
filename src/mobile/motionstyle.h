// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QColor>
#include <algorithm>

// Every animation, spacing and highlight parameter of the card boards.
// Times are in milliseconds, distances in device-independent pixels.
namespace Mobile::Style
{
// A move takes longer the further it goes, up to FarDistance.
struct Travel {
    qreal shortest;
    qreal longest;
};
constexpr qreal FarDistance = 350;
constexpr Travel Move{130, 210};
constexpr Travel Drop{100, 150}; // Release of a dragged stack.
constexpr Travel Return{130, 170}; // Release where it cannot go.
constexpr Travel Undo{140, 190};

constexpr qreal Flip = 140;
constexpr qreal RevealDelay = 45; // Let the covering card start to leave.

constexpr qreal DealTravel = 290;
constexpr qreal DealStagger = 45; // Ten cards take about 700 ms.
constexpr qreal NewDealTravel = 240;
constexpr qreal NewDealStagger = 11; // 54 cards take about 820 ms.
constexpr qreal UndoDealStagger = 12;
constexpr qreal DealFlipStart = .5; // Fraction of the travel.

constexpr qreal CollectTravel = 270;
constexpr qreal CollectStagger = 9; // Thirteen cards take about 380 ms.
constexpr qreal CollectFadeStart = .7;

constexpr qreal Shake = 260;
constexpr qreal ShakeDistance = 4;

// After a stall, continue from where the cards were seen last.
constexpr qreal LongestFrame = 50;

constexpr qreal PulsePeriod = 640;
constexpr qreal PulseOffset = 240; // The destination follows the source.
constexpr int Pulses = 2;

// Exposed part of a covered card, as a fraction of the card height.
constexpr qreal FaceUpStrip = .44;
constexpr qreal FaceDownStrip = .15;
constexpr qreal TightFaceDownStrip = .08; // Long columns give this up first.

constexpr qreal Lift = 90; // Until a touched stack has its full shadow.
constexpr qreal ShadowBlur = 7;
constexpr qreal ShadowDrop = 3;
constexpr qreal ShadowOpacity = .34;

inline const QColor Felt("#145139");
inline const QColor Slot("#5f8d76");
inline const QColor Source("#f7b733");
inline const QColor Destination("#8fe3ff");

// Leaves at once and slows down smoothly into its destination.
constexpr qreal decelerate(qreal t)
{
    const qreal left = 1 - t;
    return 1 - left * left * left;
}

constexpr qreal travelTime(Travel travel, qreal distance)
{
    return travel.shortest + (travel.longest - travel.shortest) * std::min<qreal>(1, distance / FarDistance);
}

// Strength of a highlight that pulses a few times and then stays lit.
qreal pulse(qreal elapsed);
}
