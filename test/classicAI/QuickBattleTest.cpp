/*
 * QuickBattleTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "../../lib/battle/QuickBattle.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace classicai::test
{

using namespace quickbattle;

static quickbattle::Stack quickStack(int slot, int count, int speed = 5, bool shooter = false)
{
	quickbattle::Stack s;
	s.slot = slot;
	s.creature = slot;
	s.count = count;
	s.originalCount = count;
	s.hitPoints = 10;
	s.fightRating = 100;
	s.aiValue = 100;
	s.speed = speed;
	s.shooter = shooter;
	return s;
}

static Battle plain(int attackers, int defenders)
{
	Battle battle;
	battle.sides[ATTACKER].stacks = {quickStack(0, attackers)};
	battle.sides[DEFENDER].stacks = {quickStack(0, defenders)};
	return battle;
}

TEST(ClassicAIQuickBattle, BandsFollowTheSpeed)
{
	Battle battle;
	battle.sides[ATTACKER].stacks = {quickStack(0, 1, 4), quickStack(1, 1, 7), quickStack(2, 1, 15), quickStack(3, 1, 6, true)};
	setUp(battle);

	EXPECT_EQ(battle.sides[ATTACKER].stacks[0].band, 4);
	EXPECT_EQ(battle.sides[ATTACKER].stacks[1].band, 3);
	EXPECT_EQ(battle.sides[ATTACKER].stacks[2].band, 1);
	EXPECT_EQ(battle.sides[ATTACKER].stacks[3].band, 0);
}

TEST(ClassicAIQuickBattle, WallsSlowTheAttacker)
{
	Battle battle = plain(10, 10);
	battle.sides[ATTACKER].stacks[0].speed = 15;
	battle.sides[ATTACKER].walls = Walls::CASTLE;
	setUp(battle);

	EXPECT_EQ(battle.sides[ATTACKER].stacks[0].band, 4);
}

TEST(ClassicAIQuickBattle, TheStrongerSideWinsAndAtMostOneSurvives)
{
	for(const auto & [attackers, defenders] : {std::pair{100, 10}, std::pair{10, 100}, std::pair{50, 50}})
	{
		Battle battle = plain(attackers, defenders);
		setUp(battle);
		resolve(battle);

		const bool attackerLeft = battle.sides[ATTACKER].stacks[0].count > 0;
		const bool defenderLeft = battle.sides[DEFENDER].stacks[0].count > 0;
		EXPECT_FALSE(attackerLeft && defenderLeft);
		EXPECT_EQ(attackerWins(battle), attackers > defenders) << attackers << ":" << defenders;
	}
}

TEST(ClassicAIQuickBattle, ADamageSpellChangesTheOutcome)
{
	Battle battle = plain(50, 55);
	setUp(battle);
	resolve(battle);
	ASSERT_FALSE(attackerWins(battle));

	Battle armed = plain(50, 55);
	Hero & hero = armed.sides[ATTACKER].hero;
	hero.present = true;
	hero.mana = 100;
	Spell bolt;
	bolt.kind = SpellKind::DAMAGE;
	bolt.base = 200;
	bolt.cost = 5;
	hero.spells = {bolt};
	setUp(armed);
	resolve(armed);

	EXPECT_TRUE(attackerWins(armed));
	EXPECT_LT(armed.sides[ATTACKER].hero.mana, 100);
}

TEST(ClassicAIQuickBattle, ValueOfABattle)
{
	ValueInput input;
	input.experienceRate = 1.0;

	EXPECT_EQ(battleValue(plain(10, 100), input), DEFEAT);

	// 10 enemies of 10 health give 100 experience; losses below a quarter of the army are forgiven
	EXPECT_EQ(battleValue(plain(1000, 10), input), 0);
	input.objectives = 5000000;
	EXPECT_EQ(battleValue(plain(1000, 10), input), 5000000);

	input.objectives = 0;
	input.experienceRate = 1000;
	EXPECT_GT(battleValue(plain(1000, 10), input), 0);
	input.hostility = 1.0;
	EXPECT_EQ(battleValue(plain(1000, 10), input) - 1000, battleValue(plain(1000, 10), ValueInput{1000, 1.0, 0, 0, {}}));
}

TEST(ClassicAIQuickBattle, ArmyIsSplitAndShootersSpread)
{
	Army army;
	army[0] = {1, 100, 100, 4, true};
	army[1] = {2, 10, 100, 6, false};
	ArrangeInput input;
	input.enemy[0] = {3, 10, 100, 5, false};

	const auto operations = arrangeArmy(army, input);
	ASSERT_FALSE(operations.empty());

	// shooters take every other slot, the walker fills the first free one
	EXPECT_TRUE(army[0].shooter);
	EXPECT_TRUE(army[2].shooter);
	EXPECT_FALSE(army[1].shooter);
	int creatures = 0;
	for(const auto & s : army)
		creatures += s.count;
	EXPECT_EQ(creatures, 110);
}

TEST(ClassicAIQuickBattle, ArrangingNeverEmptiesAnArmy)
{
	Army army;
	army[3] = {1, 5, 100, 4, false};
	army[5] = {1, 5, 100, 4, false};
	const auto operations = arrangeArmy(army, ArrangeInput{});

	EXPECT_EQ(army[0].creature, 1);
	EXPECT_EQ(army[0].count, 10);
	EXPECT_EQ(std::count_if(army.begin(), army.end(), [](const ArmyStack & s) { return s.creature >= 0; }), 1);
}

}
