/*
 * CombatPathTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "core/CombatPath.h"

#include <gtest/gtest.h>

namespace classicai::test
{

TEST(ClassicAIHex, DirectionsStartNorthEast)
{
	// row 0 is shifted to the right
	const Hex even = 2 * FIELD_COLUMNS + 5;
	EXPECT_EQ(neighbour(even, 0), FIELD_COLUMNS + 6);
	EXPECT_EQ(neighbour(even, 1), even + 1);
	EXPECT_EQ(neighbour(even, 5), FIELD_COLUMNS + 5);

	const Hex odd = FIELD_COLUMNS + 5;
	EXPECT_EQ(neighbour(odd, 0), 5);
	EXPECT_EQ(neighbour(odd, 5), 4);
}

TEST(ClassicAIHex, NeighboursAreAtDistanceOne)
{
	for(Hex h = 0; h < FIELD_SIZE; ++h)
		for(int direction = 0; direction < 6; ++direction)
			if(const Hex n = neighbour(h, direction); n != NO_HEX)
			{
				EXPECT_EQ(hexDistance(h, n), 1) << h << " " << direction;
				EXPECT_EQ(hexDistance(n, h), 1) << h << " " << direction;
			}
}

TEST(ClassicAIHex, WideStackHasEightContactHexes)
{
	const Hex base = 5 * FIELD_COLUMNS + 5;
	for(const int side : {ATTACKER, DEFENDER})
	{
		std::bitset<FIELD_SIZE> seen;
		for(const int direction : contactRing(true))
		{
			const Hex h = contactHex(base, true, side, direction);
			ASSERT_NE(h, NO_HEX);
			EXPECT_NE(h, base);
			EXPECT_NE(h, frontHex(base, side));
			seen.set(h);
		}
		EXPECT_EQ(seen.count(), 8U);
	}
}

TEST(ClassicAICombatPath, CostIsDistanceOnOpenField)
{
	PathRequest request;
	request.start = 5 * FIELD_COLUMNS + 2;
	request.speed = 5;
	CombatPath path;
	path.search(request);

	for(Hex h = 0; h < FIELD_SIZE; ++h)
		if(playable(h))
		{
			ASSERT_TRUE(path.visited.test(h));
			EXPECT_EQ(path.cost[h], hexDistance(request.start, h));
		}
}

TEST(ClassicAICombatPath, MoatUsesUpTheTurn)
{
	PathRequest request;
	request.start = 5 * FIELD_COLUMNS + 2;
	request.speed = 5;
	const Hex moat = request.start + 2;
	request.slowing.set(moat);
	CombatPath path;
	path.search(request);

	EXPECT_EQ(path.cost[moat], 5);
}

TEST(ClassicAICombatPath, AdjacentEnemyCostsNothing)
{
	PathRequest request;
	request.start = 5 * FIELD_COLUMNS + 2;
	request.speed = 5;
	const Hex enemy = request.start + 1;
	request.blocked.set(enemy);
	request.enemyAt[enemy] = 1;
	CombatPath path;
	path.search(request);

	EXPECT_EQ(path.enemyCost(enemy, NO_HEX), 0);
}

// a flyer crossing an enemy overwrites the mark with its own path cost
TEST(ClassicAICombatPath, FlyerOverwritesEnemyMark)
{
	const auto costOfEnemy = [](Hex enemy)
	{
		PathRequest request;
		request.start = 5 * FIELD_COLUMNS + 2;
		request.speed = 9;
		request.flyer = true;
		request.blocked.set(enemy);
		request.enemyAt[enemy] = 1;
		CombatPath path;
		path.search(request);
		EXPECT_FALSE(path.canStop(enemy));
		return path.enemyCost(enemy, NO_HEX);
	};

	const Hex start = 5 * FIELD_COLUMNS + 2;
	// straight line: a single hex of cost 2 touches the enemy
	EXPECT_EQ(costOfEnemy(start + 3), 3);
	// off the line two hexes of cost 2 touch it, the second one restores the mark
	EXPECT_EQ(costOfEnemy(neighbour(neighbour(neighbour(start, 1), 1), 2)), 2);
}

TEST(ClassicAICombatPath, BoundStackStaysInPlace)
{
	PathRequest request;
	request.start = 40;
	request.speed = 5;
	request.limit = 0;
	CombatPath path;
	path.search(request);

	EXPECT_EQ(path.visited.count(), 1U);
}

}
