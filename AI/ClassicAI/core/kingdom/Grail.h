/*
 * Grail.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace classicai
{

constexpr int PUZZLE_WIDTH = 19;
constexpr int PUZZLE_HEIGHT = 17;

/// What the puzzle map and the adventure map show of one tile
struct GrailTile
{
	uint64_t look = 0; ///< terrain, road, river, scenery and whether it can be dug
	bool diggable = false;
	bool explored = false;
};

struct GrailMap
{
	int width = 0;
	int height = 0;
	int levels = 1;
	std::vector<GrailTile> tiles; ///< ordered by level, row, column

	const GrailTile & at(int x, int y, int level) const { return tiles.at((static_cast<size_t>(level) * height + y) * width + x); }
};

/// The 19x17 tiles around the Grail, row by row; a tile under a remaining puzzle piece is unknown
struct GrailPicture
{
	std::array<std::optional<uint64_t>, PUZZLE_WIDTH * PUZZLE_HEIGHT> tiles;
};

struct GrailSpot
{
	int x = 0;
	int y = 0;
	int level = 0;
};

/// Where a computer player digs after comparing the puzzle with the explored map (specification 10.7)
std::optional<GrailSpot> guessGrail(const GrailMap & map, const GrailPicture & picture);

}
