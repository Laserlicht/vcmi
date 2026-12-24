/*
 * Hex.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <array>
#include <vector>

namespace classicai
{

/// Battlefield hex number: row * 17 + column
using Hex = int;

constexpr int FIELD_ROWS = 11;
constexpr int FIELD_COLUMNS = 17;
constexpr int FIELD_SIZE = FIELD_ROWS * FIELD_COLUMNS;
constexpr Hex NO_HEX = -1;

constexpr int ATTACKER = 0;
constexpr int DEFENDER = 1;

constexpr std::array<Hex, FIELD_ROWS> MOAT_HEXES = {11, 28, 44, 61, 77, 95, 111, 129, 146, 164, 181};
constexpr std::array<Hex, FIELD_ROWS> OUTER_MOAT_HEXES = {10, 27, 43, 60, 76, 94, 110, 128, 145, 163, 180};
constexpr std::array<Hex, FIELD_ROWS> WALL_HEXES = {12, 29, 45, 62, 78, 96, 112, 130, 147, 165, 182};
constexpr Hex GATE_HEX = 96;
constexpr Hex GATE_MOAT_HEX = 95;
constexpr Hex GATE_OUTER_MOAT_HEX = 94;

inline int column(Hex h) { return h % FIELD_COLUMNS; }
inline int row(Hex h) { return h / FIELD_COLUMNS; }
inline bool onField(Hex h) { return h >= 0 && h < FIELD_SIZE; }
/// Columns 0 and 16 are margins no stack may enter
inline bool playable(Hex h) { return onField(h) && column(h) > 0 && column(h) < FIELD_COLUMNS - 1; }
inline bool inCastle(Hex h) { return onField(h) && h >= WALL_HEXES[row(h)]; }

/// Directions 0..5 run clockwise from north-east: NE, E, SE, SW, W, NW
Hex neighbour(Hex h, int direction);
int hexDistance(Hex a, Hex b);

inline int facingStep(int side) { return side == ATTACKER ? 1 : -1; }
/// Front hex of a wide stack, NO_HEX if it leaves the board
Hex frontHex(Hex base, int side);

/// Contact hex in direction 0..5, or 0..7 for a wide stack; NO_HEX if it does not exist
Hex contactHex(Hex base, bool wide, int side, int direction);
/// Contact directions in clockwise order: 0..5, or 0, 1, 2, 7, 3, 4, 5, 6 for a wide stack
const std::vector<int> & contactRing(bool wide);

}
