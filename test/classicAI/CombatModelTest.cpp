/*
 * CombatModelTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "TestBattle.h"

#include <gtest/gtest.h>

namespace classicai::test
{

TEST(ClassicAICombatModel, CloneHasOneHitPoint)
{
	Stack s = makeStack(ATTACKER, 0, 35, 20);
	s.clone = true;
	EXPECT_EQ(CombatModel::hits(s), 1);
}

TEST(ClassicAICombatModel, LossCreditsWoundsOnlyOnAKill)
{
	Battlefield field;
	field.stacks = {makeStack(ATTACKER, 0, 35, 10)};
	field.stacks[0].topDamage = 6;
	TestRules rules(field);
	CombatModel model(field, rules);
	const Context ctx = model.context(ATTACKER);

	EXPECT_EQ(model.lossValue(ctx, field.stacks[0], false, 3, false), 30);
	EXPECT_EQ(model.lossValue(ctx, field.stacks[0], false, 4, false), 100);
}

TEST(ClassicAICombatModel, HorizonFollowsStrengthRatio)
{
	const std::vector<std::pair<int, int>> cases = {{50, 1}, {30, 1}, {26, 1}, {19, 2}, {15, 3}, {14, 4}, {12, 5}, {115, 6}, {10, 7}};
	for(const auto & [strong, rounds] : cases)
	{
		const int weak = strong > 100 ? 100 : 10;
		Battlefield field;
		field.stacks = {makeStack(ATTACKER, 0, 35, strong), makeStack(DEFENDER, 0, 49, weak)};
		TestRules rules(field);
		EXPECT_EQ(CombatModel(field, rules).context(ATTACKER).roundsAhead, rounds) << strong << ":" << weak;
	}
}

TEST(ClassicAICombatModel, AttackEffectIncludesRetaliation)
{
	Battlefield field;
	field.stacks = {makeStack(ATTACKER, 0, 35, 10), makeStack(DEFENDER, 0, 36, 10)};
	TestRules rules(field);
	CombatModel model(field, rules);
	const Context ctx = model.context(ATTACKER);

	// 30 damage destroys 3 creatures, the other 7 strike back for 21
	EXPECT_EQ(model.attackEffect(ctx, 0, 1, false, 0), 300 - 210);

	field.stacks[1].retaliations = 0;
	EXPECT_EQ(model.attackEffect(ctx, 0, 1, false, 0), 300);
}

TEST(ClassicAICombatModel, TargetIsReachedSoonestThenMostValuable)
{
	Battlefield field;
	field.stacks = {makeStack(ATTACKER, 0, 35, 10), makeStack(DEFENDER, 0, 49, 10), makeStack(DEFENDER, 1, 38, 10)};
	TestRules rules(field);
	CombatModel model(field, rules);
	model.assignTargets(ATTACKER, -1, false, model.context(ATTACKER));

	EXPECT_EQ(field.targets[0].target, 2);
	EXPECT_EQ(field.targets[0].distance, 2);
}

TEST(ClassicAICombatModel, MoveOrderAlternatesEqualSpeeds)
{
	Battlefield field;
	field.stacks = {
		makeStack(ATTACKER, 0, 1, 1), makeStack(ATTACKER, 1, 18, 1),
		makeStack(DEFENDER, 0, 15, 1), makeStack(DEFENDER, 1, 32, 1)
	};
	TestRules rules(field);
	EXPECT_EQ(CombatModel(field, rules).moveOrder(0), (std::vector<int>{0, 2, 1, 3}));
}

TEST(ClassicAICombatModel, MoraleKeepsCrossingQuirk)
{
	EXPECT_DOUBLE_EQ(moraleGain(0, 1), 0.0173);
	EXPECT_DOUBLE_EQ(moraleGain(3, 1), 0);
	EXPECT_DOUBLE_EQ(moraleGain(0, -1), -0.0833);
	EXPECT_DOUBLE_EQ(moraleGain(-2, 1), -2 * -0.0833 + -1 * 0.0173);
}

}
