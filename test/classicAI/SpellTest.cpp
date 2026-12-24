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

#include "core/ArtifactValue.h"
#include "core/CreatureSpells.h"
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
	std::vector<SpellData> activeEffects(int stack) const override
	{
		return stack < static_cast<int>(effects.size()) ? effects[stack] : std::vector<SpellData>{};
	}
	std::vector<Hex> teleportHexes(const SpellData &, int) const override { return destinations; }

	std::vector<std::vector<SpellData>> effects;
	std::vector<Hex> destinations;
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
	const std::function<bool()> stay = [] { return false; };
	const std::function<bool()> flee = [] { return true; };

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
	const SpellChoice choice = selector.select(caster, enemy, 0, stay);

	EXPECT_EQ(choice.spell, 15);
	EXPECT_EQ(choice.target, 2);
}

// a parting shot counts bodies only, so the first of equally large losses stays
TEST_F(SpellFixture, PartingShotIgnoresCreatureQuality)
{
	caster.spells = {damage(15, 30, 5)};
	const SpellChoice choice = selector.select(caster, enemy, 0, flee);

	EXPECT_EQ(choice.target, 1);
	EXPECT_TRUE(choice.castNow);
}

TEST_F(SpellFixture, ScarceManaLowersTheScore)
{
	caster.spells = {damage(15, 30, 5)};
	const int plenty = selector.select(caster, enemy, 0, flee).score;
	caster.mana = 10;
	const int scarce = selector.select(caster, enemy, 0, flee).score;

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
	const SpellChoice choice = selector.select(caster, enemy, 0, stay);

	ASSERT_EQ(choice.spell, 21);
	EXPECT_GT(hexDistance(choice.hex, 35), 1);
}

TEST_F(SpellFixture, DispelRemovesAHarmfulEffect)
{
	field.stacks[0].count = 100;
	field.stacks[0].averageDamage = 2; // cursed
	// a melee opponent that is pre-filled into the lists would not count as attacked
	field.stacks[1].canShoot = true;
	SpellData weakened;
	weakened.id = 42;
	weakened.type = SpellType::CURSE;
	weakened.alignment = -1;
	weakened.duration = 3;
	spellRules.effects = {{weakened}};

	SpellData dispel;
	dispel.id = 35;
	dispel.type = SpellType::DISPEL;
	dispel.cost = 5;
	caster.spells = {dispel};
	const SpellChoice choice = selector.select(caster, enemy, 0, stay);

	EXPECT_EQ(choice.spell, 35);
	EXPECT_EQ(choice.target, 0);
}

TEST_F(SpellFixture, MagicMirrorLowersTheValueOfASingleTargetSpell)
{
	field.stacks[0].count = 100;
	caster.spells = {damage(15, 30, 5)};
	const int plain = selector.select(caster, enemy, 0, stay).score;

	SpellData mirror;
	mirror.type = SpellType::MAGIC_MIRROR;
	mirror.masteryValue = 30;
	spellRules.effects = {{}, {mirror}, {mirror}};
	const int mirrored = selector.select(caster, enemy, 0, stay).score;

	EXPECT_NEAR(mirrored, plain * 2 / 5, 2);
}

TEST_F(SpellFixture, TeleportIsUsedToReachAnEnemy)
{
	field.stacks = {makeStack(ATTACKER, 0, 35, 100), makeStack(DEFENDER, 0, 49, 10)};
	field.stacks[0].speed = 2;
	spellRules.destinations = {48};
	SpellData teleport;
	teleport.id = 63;
	teleport.type = SpellType::TELEPORT;
	teleport.alignment = 1;
	teleport.cost = 5;
	caster.spells = {teleport};
	const SpellChoice choice = selector.select(caster, enemy, 0, stay);

	ASSERT_EQ(choice.spell, 63);
	EXPECT_EQ(choice.target, 0);
	EXPECT_EQ(choice.hex, 48);
	EXPECT_TRUE(choice.castNow);
}

TEST_F(SpellFixture, SacrificeGivesUpTheSmallerStack)
{
	field.stacks = {makeStack(ATTACKER, 0, 35, 10), makeStack(ATTACKER, 1, 69, 2), makeStack(DEFENDER, 0, 49, 10)};
	field.stacks[0].originalCount = 100;
	SpellData sacrifice;
	sacrifice.id = 40;
	sacrifice.type = SpellType::SACRIFICE;
	sacrifice.alignment = 1;
	sacrifice.power = 20;
	sacrifice.masteryValue = 3;
	sacrifice.cost = 5;
	caster.spells = {sacrifice};
	const SpellChoice choice = selector.select(caster, enemy, 0, stay);

	ASSERT_EQ(choice.spell, 40);
	EXPECT_EQ(choice.target, 0);
	EXPECT_EQ(choice.secondTarget, 1);
}

class OneAbility : public ICreatureSpellRules
{
public:
	CreatureCast cast;
	std::optional<CreatureCast> ability(int) const override { return cast; }
	bool canRaise(int, int) const override { return true; }
	std::vector<SpellData> usefulSpells(int, int) const override { return {cast.spell}; }
};

TEST_F(SpellFixture, ArchangelRaisesTheFallen)
{
	field.stacks = {makeStack(ATTACKER, 0, 35, 2, 250), makeStack(ATTACKER, 1, 69, 10), makeStack(DEFENDER, 0, 49, 10)};
	field.stacks[1].originalCount = 100;
	OneAbility ability;
	ability.cast.kind = CreatureCast::Kind::RAISE;
	ability.cast.spell.id = 38;
	ability.cast.healthPerCreature = 100;
	CreatureSpellSelector creature(decider, model, random, spellRules, ability, enemy);

	const auto decision = creature.choose(0, 0);
	ASSERT_TRUE(decision);
	EXPECT_EQ(decision->kind, Decision::Kind::CAST);
	EXPECT_EQ(decision->target, 1);
	// two archangels restore 200 health, 20 creatures of 10
	EXPECT_EQ(decision->score, 2000);
	EXPECT_FALSE(creature.choose(0, 2000));
}

TEST_F(SpellFixture, FaerieDragonTakesTheFirstPositiveHexEvenBelowTheAction)
{
	field.stacks[0].count = 100;
	OneAbility ability;
	ability.cast.kind = CreatureCast::Kind::ROLLED_DAMAGE;
	ability.cast.spell = damage(17, 30, 0);
	CreatureSpellSelector creature(decider, model, random, spellRules, ability, enemy);

	EXPECT_TRUE(creature.choose(0, 1000000));
}

TEST(ClassicAIArtifactValue, EffectsAddUpAndSkillsCanBeLeftOut)
{
	ArtifactHero hero;
	hero.army = 4000;
	const std::vector<ArtifactEffectValue> effects = {{ArtifactEffect::MIGHT, 2}, {ArtifactEffect::COMBAT, 5}};

	EXPECT_EQ(artifactValue(effects, hero, false, false), 400);
	EXPECT_EQ(artifactValue(effects, hero, false, true), 200);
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
