/*
 * SpellTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "TestBattle.h"

#include "core/Spells.h"
#include "core/SpellWorth.h"

#include <gtest/gtest.h>

namespace classicai::test
{

class PlainSpellRules : public ISpellRules
{
public:
	double work(const SpellData &, int) const override { return 1.0; }
	int spellDamage(const SpellData &, int, int amount) const override { return amount; }
	bool hasEffect(const SpellData &, int) const override { return false; }
	int morale(int) const override { return 0; }
	int luck(int) const override { return 0; }
	bool immuneToMorale(int) const override { return false; }
};

class TopRandom : public IRandom
{
public:
	int range(int, int high) override { return high; }
};

struct SpellFixture : public ::testing::Test
{
	Battlefield field;
	TestRules rules{field};
	CombatModel model{field, rules};
	TopRandom random;
	BattleDecider decider{model, random};
	PlainSpellRules spellRules;
	SpellSelector selector{decider, model, random, spellRules};
	HeroCaster caster;
	HeroCaster enemy;

	void SetUp() override
	{
		field.stacks = {makeStack(ATTACKER, 0, 35, 20), makeStack(DEFENDER, 0, 38, 10), makeStack(DEFENDER, 1, 150, 10)};
		field.stacks[2].fightValue = 500;
		caster.mana = 100;
		enemy.side = DEFENDER;
	}

	static SpellData damage(int id, int amount, int cost)
	{
		SpellData spell;
		spell.id = id;
		spell.type = SpellType::DAMAGE_SINGLE;
		spell.alignment = -1;
		spell.base = amount;
		spell.cost = cost;
		spell.damageSpell = true;
		return spell;
	}
};

TEST_F(SpellFixture, DamageSpellHitsTheMostValuableStack)
{
	// strong enough not to be in kills-only mode
	field.stacks[0].count = 100;
	caster.spells = {damage(15, 30, 5)};
	const SpellChoice choice = selector.select(caster, enemy, 0, false);

	EXPECT_EQ(choice.spell, 15);
	EXPECT_EQ(choice.target, 2);
}

// a parting shot counts bodies only, so the first of equally large losses stays
TEST_F(SpellFixture, PartingShotIgnoresCreatureQuality)
{
	caster.spells = {damage(15, 30, 5)};
	const SpellChoice choice = selector.select(caster, enemy, 0, true);

	EXPECT_EQ(choice.target, 1);
	EXPECT_TRUE(choice.castNow);
}

TEST_F(SpellFixture, ScarceManaLowersTheScore)
{
	caster.spells = {damage(15, 30, 5)};
	const int plenty = selector.select(caster, enemy, 0, true).score;
	caster.mana = 10;
	const int scarce = selector.select(caster, enemy, 0, true).score;

	// factor 5/2 from seven casts on, sqrt(2) for two
	EXPECT_NEAR(static_cast<double>(scarce) / plenty, std::sqrt(2.0) / 2.5, 0.01);
}

TEST_F(SpellFixture, AreaSpellSparesOwnTroops)
{
	SpellData fireball = damage(21, 30, 15);
	fireball.type = SpellType::DAMAGE_AREA;
	fireball.radius = 1;
	caster.spells = {fireball};

	field.stacks[2].position = 36; // next to the own stack
	const SpellChoice choice = selector.select(caster, enemy, 0, false);

	ASSERT_EQ(choice.spell, 21);
	EXPECT_GT(hexDistance(choice.hex, 35), 1);
}

TEST(ClassicAISpellWorth, DamageCurveLimitsByManaAndPower)
{
	SpellWorthInput in;
	in.spellClass = SpellClass::DAMAGE;
	in.aiValue = 100;
	in.power = 10;
	in.army = 10000;
	in.casts = 1;
	// ratio d = 10 * 1000 / 10000 = 1, one cast is the limit: 0.83
	EXPECT_EQ(plainSpellWorth(in, nullptr, 0), 8300);

	in.casts = 13;
	// row 2: 1 * 0.987 + 0.842
	EXPECT_EQ(plainSpellWorth(in, nullptr, 0), 18290);
}

}
