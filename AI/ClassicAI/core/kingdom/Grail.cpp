/*
 * Grail.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "Grail.h"

#include <algorithm>
#include <cstdlib>
#include <limits>

namespace classicai
{

namespace
{
constexpr int HALF_WIDTH = PUZZLE_WIDTH / 2;
constexpr int HALF_HEIGHT = PUZZLE_HEIGHT / 2;
constexpr int SEARCH = 2;
constexpr int ALLOWED_TIES = 2;

struct Offset
{
	int x;
	int y;
	uint64_t look;
};
}

std::optional<GrailSpot> guessGrail(const GrailMap & map, const GrailPicture & picture)
{
	// column order: the first of them sets the row above which the original never compares
	std::vector<Offset> known;
	for(int column = 0; column < PUZZLE_WIDTH; ++column)
		for(int row = 0; row < PUZZLE_HEIGHT; ++row)
			if(const auto & look = picture.tiles[row * PUZZLE_WIDTH + column])
				known.push_back({column - HALF_WIDTH, row - HALF_HEIGHT, *look});
	if(known.empty())
		return std::nullopt;

	int left = 0;
	int right = 0;
	int top = 0;
	int bottom = 0;
	for(const Offset & tile : known)
	{
		left = std::min(left, tile.x);
		right = std::max(right, tile.x);
		top = std::min(top, tile.y);
		bottom = std::max(bottom, tile.y);
	}

	int best = 0;
	int ties = 0;
	GrailSpot centre;
	for(int level = 0; level < map.levels; ++level)
		for(int y = -top; y < map.height - bottom; ++y)
			for(int x = -left; x < map.width - right; ++x)
			{
				int score = 0;
				for(const Offset & tile : known)
				{
					if(tile.y < known.front().y)
						continue;
					const GrailTile & present = map.at(x + tile.x, y + tile.y, level);
					if(!present.explored)
						continue;
					if(present.look != tile.look)
					{
						score = 0;
						break;
					}
					++score;
				}
				if(score == 0 || score < best)
					continue;
				++ties;
				if(score > best)
				{
					if(score > 2 * best)
						ties = 1;
					best = score;
					centre = {x, y, level};
				}
			}
	if(best == 0 || ties > ALLOWED_TIES)
		return std::nullopt;

	const auto shown = [&](int dx, int dy) { return picture.tiles[(dy + HALF_HEIGHT) * PUZZLE_WIDTH + dx + HALF_WIDTH].has_value(); };
	const auto diggable = [&](int x, int y)
	{
		return x >= 0 && y >= 0 && x < map.width && y < map.height && map.at(x, y, centre.level).diggable;
	};

	// the mark of the Grail is the middle of the picture
	if(shown(0, 0) && diggable(centre.x, centre.y))
		return centre;

	std::optional<GrailSpot> nearest;
	int distance = std::numeric_limits<int>::max();
	for(int dx = -SEARCH; dx <= SEARCH; ++dx)
		for(int dy = -SEARCH; dy <= SEARCH; ++dy)
		{
			const int away = std::abs(dx) + std::abs(dy);
			if(away < distance && !shown(dx, dy) && diggable(centre.x + dx, centre.y + dy))
			{
				distance = away;
				nearest = GrailSpot{centre.x + dx, centre.y + dy, centre.level};
			}
		}
	return nearest;
}

}
