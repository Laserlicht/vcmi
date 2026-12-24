/*
 * CombatPath.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "Hex.h"

#include <bitset>

namespace classicai
{

struct PathRequest
{
	Hex start = NO_HEX;
	int side = ATTACKER; ///< facing of a wide mover
	bool wide = false;
	bool flyer = false;
	bool ignoresSlowing = false; ///< flyers, Devils, Arch Devils
	bool forbidSlowing = false; ///< computer stacks in town battles
	int speed = 0;
	int limit = 127;

	std::bitset<FIELD_SIZE> blocked; ///< obstacles, bodies of other stacks, walls
	std::bitset<FIELD_SIZE> slowing; ///< moat and visible quicksand
	std::array<int, FIELD_SIZE> enemyAt; ///< stack index of an enemy on the hex, -1 if none

	PathRequest() { enemyAt.fill(-1); }
};

/// Uniform cost search over the six neighbours
class CombatPath
{
public:
	static constexpr int QUEUE_CAPACITY = 500;

	std::bitset<FIELD_SIZE> visited;
	std::array<int, FIELD_SIZE> cost{}; ///< one number per hex: path cost or enemy mark
	std::bitset<FIELD_SIZE> numbered;
	std::array<int, FIELD_SIZE> flight{};
	std::array<Hex, FIELD_SIZE> previous{};

	void search(const PathRequest & request);

	/// Visited hex where the mover may end a move
	bool canStop(Hex h) const { return onField(h) && visited.test(h) && flight[h] == 0; }
	/// Cost at which the enemy occupying any of these hexes is reached, -1 if not reached
	int enemyCost(Hex base, Hex front) const;
	/// Path from the start, excluding the start itself
	std::vector<Hex> pathTo(Hex destination) const;

private:
	Hex origin = NO_HEX;
};

}
