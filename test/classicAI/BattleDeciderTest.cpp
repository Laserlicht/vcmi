/*
 * BattleDeciderTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "TestBattle.h"

#include "core/BattleDecider.h"

#include <gtest/gtest.h>

namespace classicai::test
{

class HighRandom : public IRandom
{
public:
	int range(int, int high) override { return high; }
};

struct DeciderFixture : public ::testing::Test
{
	Battlefield field;
	TestRules rules{field};
	CombatModel model{field, rules};
	HighRandom random;
	BattleDecider decider{model, random};

	void add(Stack s, bool shooter = false)
	{
		if(shooter)
		{
			s.shooter = true;
			s.canShoot = true;
			s.rangedReady = true;
		}
		field.stacks.push_back(s);
	}
};

TEST_F(DeciderFixture, ShooterPicksTheMostValuableTarget)
{
	add(makeStack(ATTACKER, 0, 35, 10), true);
	add(makeStack(DEFENDER, 0, 49, 10));
	add(makeStack(DEFENDER, 1, 100, 10));
	field.stacks[2].fightValue = 500;

	const Decision decision = decider.decide(0);
	EXPECT_EQ(decision.kind, Decision::Kind::SHOOT);
	EXPECT_EQ(decision.target, 2);
}

TEST_F(DeciderFixture, ShooterPrefersAbleOverIncapacitated)
{
	add(makeStack(ATTACKER, 0, 35, 10), true);
	add(makeStack(DEFENDER, 0, 49, 10));
	add(makeStack(DEFENDER, 1, 100, 10));
	field.stacks[2].fightValue = 500;
	field.stacks[2].incapacitated = true;

	EXPECT_EQ(decider.decide(0).target, 1);
}

TEST_F(DeciderFixture, MeleeAttacksAReachableEnemy)
{
	add(makeStack(ATTACKER, 0, 35, 20));
	add(makeStack(DEFENDER, 0, 38, 5));

	const Decision decision = decider.decide(0);
	EXPECT_EQ(decision.kind, Decision::Kind::ATTACK);
	EXPECT_EQ(decision.target, 1);
	EXPECT_EQ(hexDistance(decision.hex, 38), 1);
}

TEST_F(DeciderFixture, MeleeAdvancesTowardsADistantEnemy)
{
	add(makeStack(ATTACKER, 0, 35, 20));
	add(makeStack(DEFENDER, 0, 49, 5));

	const Decision decision = decider.decide(0);
	ASSERT_EQ(decision.kind, Decision::Kind::MOVE);
	EXPECT_LT(hexDistance(decision.hex, 49), hexDistance(35, 49));
}

TEST_F(DeciderFixture, WayOfThirteenHexesHasThreeFreeSteps)
{
	// speed 5 and 13 hexes: 1 + 12 mod 5 = 3, further hexes only if not more dangerous
	add(makeStack(ATTACKER, 0, 5 * FIELD_COLUMNS + 1, 1));
	ThreatMap threat{};
	for(Hex h = 0; h < FIELD_SIZE; ++h)
		threat[h] = column(h) > 4 ? -1 : 0;

	const Decision decision = decider.advance(0, 5 * FIELD_COLUMNS + 14, &threat, false);
	ASSERT_EQ(decision.kind, Decision::Kind::MOVE);
	EXPECT_EQ(hexDistance(field.stacks[0].position, decision.hex), 3);
}

TEST_F(DeciderFixture, TentHealsTheMostWounded)
{
	add(makeStack(ATTACKER, 0, 35, 1));
	field.stacks[0].machine = Machine::FIRST_AID_TENT;
	add(makeStack(ATTACKER, 1, 52, 10));
	add(makeStack(ATTACKER, 2, 69, 10));
	field.stacks[1].topDamage = 3;
	field.stacks[2].topDamage = 3;

	EXPECT_EQ(decider.decide(0).target, 2);
}

TEST_F(DeciderFixture, CatapultAimsAtTheGateWithBallistics)
{
	add(makeStack(ATTACKER, 0, 35, 1));
	field.siege.active = true;
	field.siege.wall = {2, 2, 2, 2};
	field.siege.gate = 1;

	EXPECT_EQ(decider.catapult(0, true).wall, 4);
	EXPECT_LT(decider.catapult(0, false).wall, 4);
}

TEST_F(DeciderFixture, LookAheadStopsAtTheFirstEnemy)
{
	add(makeStack(ATTACKER, 0, 35, 10), true);
	add(makeStack(DEFENDER, 0, 49, 10), true);
	field.stacks[0].speed = 9;

	decider.lookAhead(ATTACKER, false);
	EXPECT_EQ(field.stacks[1].forecastDamage, 30);
	EXPECT_EQ(field.stacks[0].forecastDamage, 0);

	decider.lookAhead(ATTACKER, true);
	EXPECT_EQ(field.stacks[0].forecastDamage, 21);
}

TEST_F(DeciderFixture, EasyComputerNeverRetreats)
{
	add(makeStack(ATTACKER, 0, 35, 1));
	add(makeStack(DEFENDER, 0, 49, 100));
	RetreatInfo info;
	info.hasHero = true;
	info.townsWithTavern = 2;
	info.experience = 10000;
	info.gold = 100000;

	field.difficulty = Difficulty::EASY;
	EXPECT_FALSE(decider.shouldRetreat(ATTACKER, info));
	field.difficulty = Difficulty::HARD;
	EXPECT_TRUE(decider.shouldRetreat(ATTACKER, info));
}

}
