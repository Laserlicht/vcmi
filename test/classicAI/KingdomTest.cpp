/*
 * KingdomTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "core/kingdom/Army.h"
#include "core/kingdom/Economy.h"
#include "core/kingdom/Grail.h"
#include "core/kingdom/SkillValue.h"
#include "core/kingdom/Targeting.h"

#include <gtest/gtest.h>

namespace classicai::test
{

TEST(ClassicAIEconomy, ScarcityRaisesPrices)
{
	const Resources supply = {10, 10, 10, 10, 10, 10, 10};
	const Resources demand = {0, 5, 20, 100, 10, 0, 10};
	const Prices prices = resourcePrices(supply, demand, 3);

	EXPECT_DOUBLE_EQ(prices.price[0], 250 * 0.2);
	EXPECT_DOUBLE_EQ(prices.price[1], 500 * (5 + 5 * 0.2) / 10);
	EXPECT_DOUBLE_EQ(prices.price[2], 250 * 2.0);
	EXPECT_DOUBLE_EQ(prices.price[3], 500 * 5.0); // never above 1 / efficiency
}

TEST(ClassicAIEconomy, TradeSellsOnlySpareResources)
{
	TradeInput in;
	in.cost = {10, 0, 0, 0, 0, 0, 0};
	in.stock = {0, 0, 0, 0, 0, 0, 100000};
	in.supply = in.stock;
	in.markets = 5;
	in.rate = [](int, int, int) { return std::make_pair(1000, 1); };
	const auto trades = planTrade(in);

	ASSERT_EQ(trades.size(), 1U);
	EXPECT_EQ(trades[0].give, GOLD);
	EXPECT_EQ(trades[0].get, 0);
	EXPECT_EQ(trades[0].amount, 10000);
}

TEST(ClassicAIEconomy, ReserveNeedsTwoWaitingStacks)
{
	EXPECT_EQ(townReserve({{10, 100, {0, 0, 0, 0, 0, 0, 100}}}), Resources{});
	const Resources reserve = townReserve({{10, 100, {0, 0, 0, 0, 0, 0, 100}}, {1, 5000, {1, 0, 0, 0, 0, 0, 2000}}, {1, 10, {}}});
	EXPECT_EQ(reserve[GOLD], 3000);
	EXPECT_EQ(reserve[0], 1);
}

TEST(ClassicAIEconomy, GiftsKeepTheOwnStock)
{
	GiftInput in;
	in.supply = in.stock = {0, 0, 0, 0, 0, 0, 30000};
	in.allyDemand = {0, 0, 0, 0, 0, 0, 50000};
	EXPECT_EQ(giftTo(in)[GOLD], 15000);
}

namespace
{
ArmyCreature troop(int id, int count, int aiValue, int faction = 0, int speed = 5, bool shooter = false)
{
	ArmyCreature c;
	c.id = id;
	c.count = count;
	c.aiValue = aiValue;
	c.faction = faction;
	c.speed = speed;
	c.shooter = shooter;
	return c;
}
}

TEST(ClassicAIArmy, SeventhSlotStaysFreeForTheNeighbour)
{
	ArmySlots army;
	for(int i = 0; i < 6; ++i)
		army[i] = troop(i + 1, 10, 100 + i);
	ArmyContext context;
	context.hasNeighbour = true;

	const AddValue added = addValue(army, troop(20, 10, 500), context, false);
	EXPECT_EQ(added.slot, 0);
	EXPECT_EQ(added.value, 5000 - 1000);

	context.hasNeighbour = false;
	EXPECT_EQ(addValue(army, troop(20, 10, 500), context, false).slot, 6);
}

TEST(ClassicAIArmy, SlowCreaturesCostMobility)
{
	ArmySlots army;
	army[0] = troop(1, 10, 100, 0, 6);
	ArmyContext context;
	context.landMovement = {1500, 1500, 1500, 1500, 1560, 1630, 1700};

	// 1500 movement units: (1000 + 500) * 1560 / 1700 - 1500 = -123
	EXPECT_EQ(addValue(army, troop(2, 1, 100, 0, 4), context, false).value, 100 - 123);
}

TEST(ClassicAIArmy, TroopsGoOnlyToTheStrongerHeroAndNeverEmptyAnArmy)
{
	ArmySlots army;
	army[0] = troop(1, 5, 100);
	ArmySlots neighbour;
	neighbour[0] = troop(2, 10, 100);
	ArmyContext context;
	context.hasNeighbour = true;

	EXPECT_EQ(swapTroops(army, neighbour, context, 0).value, 0);

	const SwapResult result = swapTroops(army, neighbour, context, 40);
	EXPECT_EQ(troopWorth(army), 500 + 900);
	EXPECT_EQ(troopWorth(neighbour), 100);
	EXPECT_EQ(result.growth, 900);
}

TEST(ClassicAITargeting, InfluenceOfOnePrize)
{
	// figure 28: value 1000, a diagonal step on grass is near. The figure rounds, the rule truncates
	EXPECT_EQ(influenceShare(1000, 100, 141), 1000);
	EXPECT_EQ(influenceShare(1000, 200, 141), 835);
	EXPECT_EQ(influenceShare(1000, 241, 141), 750);
	EXPECT_EQ(influenceShare(1000, 500, 141), 455);
}

TEST(ClassicAITargeting, ScorePerHundredMovementPoints)
{
	// figure 29
	for(const auto & [cost, score] : {std::pair{100, 3000}, {200, 1500}, {500, 600}, {1000, 300}, {1500, 200}})
		EXPECT_EQ(targetScore(3000, cost), score);
}

TEST(ClassicAITargeting, NetValueFavoursTheCurrentTarget)
{
	NetInput in;
	in.influence = 1000;
	EXPECT_EQ(netValue(in, 80), 800);
	in.currentTarget = true;
	EXPECT_EQ(netValue(in, 80), 1520);
	in = NetInput{};
	in.influence = -1000;
	EXPECT_EQ(netValue(in, 80), -1250);
}

TEST(ClassicAITargeting, NearTargetsFirstThenScore)
{
	TargetCandidate holder{10, 500, 2000, false, false};
	TargetCandidate near{10, 1, 100, true, false};
	EXPECT_TRUE(challengerWins(holder, near));
	EXPECT_FALSE(challengerWins(near, holder));
	TargetCandidate nothing{0, 400, 100, true, false};
	EXPECT_FALSE(challengerWins(holder, nothing));
}

TEST(ClassicAISkills, ValuesForAnArmyOfNineThousand)
{
	// figure 34: W = 10000, no magic
	SkillHero hero;
	hero.army = 9000;
	EXPECT_EQ(skillValue(Skill::BALLISTICS, hero), 1250);
	EXPECT_EQ(skillValue(Skill::LOGISTICS, hero), 1000);
	EXPECT_EQ(skillValue(Skill::OFFENSE, hero), 700);
	EXPECT_EQ(skillValue(Skill::SCOUTING, hero), 500);
	EXPECT_EQ(skillValue(Skill::RESISTANCE, hero), 250);
	EXPECT_EQ(skillValue(Skill::LEADERSHIP, hero), 200);
	EXPECT_EQ(skillValue(Skill::DIPLOMACY, hero), 100);
}

TEST(ClassicAISkills, ANewSkillMustBeWorthASlot)
{
	SkillHero hero;
	hero.army = 9000;
	hero.learnable.fill(true);
	for(int i = 0; i < 7; ++i)
		hero.level[static_cast<int>(Skill::SCOUTING) + i] = 1;
	hero.level[static_cast<int>(Skill::SCOUTING)] = 1;

	EXPECT_TRUE(wantsSkill(Skill::BALLISTICS, hero));
	EXPECT_FALSE(wantsSkill(Skill::DIPLOMACY, hero));
}

namespace
{
/// A 40x40 map whose every tile looks different, so a picture fits one place only
GrailMap distinctMap()
{
	GrailMap map;
	map.width = 40;
	map.height = 40;
	for(int i = 0; i < 1600; ++i)
		map.tiles.push_back({static_cast<uint64_t>(i + 1), true, true});
	return map;
}

GrailPicture pictureAt(const GrailMap & map, int x, int y)
{
	GrailPicture picture;
	for(int row = 0; row < PUZZLE_HEIGHT; ++row)
		for(int column = 0; column < PUZZLE_WIDTH; ++column)
			picture.tiles[row * PUZZLE_WIDTH + column] = map.at(x + column - PUZZLE_WIDTH / 2, y + row - PUZZLE_HEIGHT / 2, 0).look;
	return picture;
}
}

TEST(ClassicAIGrail, FindsTheUncoveredCentre)
{
	const GrailMap map = distinctMap();
	const auto guess = guessGrail(map, pictureAt(map, 20, 20));
	ASSERT_TRUE(guess);
	EXPECT_EQ(guess->x, 20);
	EXPECT_EQ(guess->y, 20);
}

TEST(ClassicAIGrail, CoveredCentreGuessesTheNearestCoveredTile)
{
	const GrailMap map = distinctMap();
	GrailPicture picture = pictureAt(map, 20, 20);
	picture.tiles[(PUZZLE_HEIGHT / 2) * PUZZLE_WIDTH + PUZZLE_WIDTH / 2].reset();
	const auto guess = guessGrail(map, picture);
	ASSERT_TRUE(guess);
	EXPECT_EQ(guess->x, 20);
	EXPECT_EQ(guess->y, 20);
}

TEST(ClassicAIGrail, NothingExploredOrTooManyPlacesGivesNoGuess)
{
	GrailMap map = distinctMap();
	const GrailPicture picture = pictureAt(map, 20, 20);
	for(auto & tile : map.tiles)
		tile.explored = false;
	EXPECT_FALSE(guessGrail(map, picture));

	GrailMap uniform = distinctMap();
	for(auto & tile : uniform.tiles)
		tile.look = 1;
	EXPECT_FALSE(guessGrail(uniform, pictureAt(uniform, 20, 20)));
}

}
