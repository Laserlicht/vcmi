/*
 * Spells.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "BattleDecider.h"

#include <functional>

namespace classicai
{

/// Spells with a rule of their own; further spells are handled by their general kind
enum class SpellType
{
	NONE, ///< never cast
	DAMAGE_SINGLE,
	CHAIN_LIGHTNING,
	DAMAGE_AREA,
	DAMAGE_MASS,
	BLESS,
	CURSE,
	BLOODLUST,
	PRECISION,
	SLAYER,
	FRENZY,
	PRAYER,
	STONE_SKIN,
	SHIELD,
	AIR_SHIELD,
	FIRE_SHIELD,
	COUNTERSTRIKE,
	HASTE,
	SLOW,
	MIRTH,
	SORROW,
	FORTUNE,
	MISFORTUNE,
	CURE,
	PROTECTION,
	ANTI_MAGIC,
	MAGIC_MIRROR,
	DISPEL,
	CLONE,
	WEAKNESS,
	BLIND,
	FORGETFULNESS,
	DISRUPTING_RAY,
	RESURRECTION,
	SACRIFICE,
	SUMMON,
	EARTHQUAKE,
	HYPNOTIZE,
	TELEPORT,
	// creature effects, only priced for removal
	POISON,
	AGING,
	DISEASE,
	BERSERK_EFFECT ///< Berserk is never cast, its removal is valued
};

struct SpellData
{
	int id = -1; ///< identifier of the spell in the game, lowest wins ties
	int casterSide = ATTACKER;
	int casterStack = -1; ///< casting creature, -1 for the hero
	bool temporary = false; ///< revived creatures vanish after the battle
	SpellType type = SpellType::NONE;
	int level = 1;
	int cost = 0;
	int mastery = 0;
	int masteryValue = 0; ///< meaning depends on the type, see the specification
	int base = 0; ///< damage, healing or summon power with the hero's spell power
	int power = 0;
	int duration = 0;
	int alignment = 0; ///< +1 helps, -1 harms, 0 neutral
	bool mass = false;
	bool atOnce = false;
	bool damageSpell = false; ///< may be cast as parting shot
	int radius = 0; ///< area spells
	bool hitsCentre = true;
	unsigned schools = 0;
	int summonValue = 0; ///< AI value of the summoned creature
};

struct HeroCaster
{
	int side = ATTACKER;
	int mana = 0;
	std::vector<SpellData> spells; ///< spells the hero may cast now
};

/// Spell rules of the game
class ISpellRules
{
public:
	virtual ~ISpellRules() = default;

	/// Success chance 0..1 of the spell against the stack
	virtual double work(const SpellData & spell, int stack) const = 0;
	/// Damage after hero bonuses, creature modifiers and protections
	virtual int spellDamage(const SpellData & spell, int stack, int amount) const = 0;
	/// Whether the spell is already active on the stack
	virtual bool hasEffect(const SpellData & spell, int stack) const = 0;
	/// Morale of the stack, clamped to -3..3
	virtual int morale(int stack) const = 0;
	virtual int luck(int stack) const = 0;
	virtual bool immuneToMorale(int stack) const = 0;
	/// Spells active on the stack, with their remaining turns as duration
	virtual std::vector<SpellData> activeEffects(int stack) const = 0;
	/// Hexes the stack may be teleported to
	virtual std::vector<Hex> teleportHexes(const SpellData & spell, int stack) const = 0;
};

struct SpellChoice
{
	int spell = -1; ///< SpellData::id
	int target = -1; ///< stack index
	Hex hex = NO_HEX;
	int secondTarget = -1; ///< donor of a sacrifice
	int score = 0;
	bool castNow = false;
};

/// Selection of the spell a hero casts before the active stack acts (chapter "hero spells")
class SpellSelector
{
public:
	SpellSelector(BattleDecider & decider, CombatModel & model, IRandom & random, const ISpellRules & rules)
		: decider(decider), model(model), random(random), rules(rules)
	{}

	/// Best spell of the caster, spell < 0 if none has a positive value.
	/// `partingShot` restricts the choice to damage spells before a retreat.
	/// `retreats` is asked after the view of the battle has been prepared
	SpellChoice select(const HeroCaster & caster, const HeroCaster & enemy, int activeStack, const std::function<bool()> & retreats);

	/// Prepares the view of the battle for a creature spell
	void prepareView(const HeroCaster & enemy, int side, int activeStack);
	const Context & view() const { return ctx; }
	/// Value of a single-target enchantment on the stack
	int valueOn(const SpellData & spell, int stack) { return enchantmentValue(spell, stack); }
	/// Value of a mass enchantment
	int massValue(const SpellData & spell);
	/// Value of a damage spell aimed at the hex
	int damageValueAt(const SpellData & spell, Hex hex);

private:
	struct AttackList
	{
		int count = 0;
		long long sum = 0;
		int worst = -1;
		int worstDamage = 0;
	};

	BattleDecider & decider;
	CombatModel & model;
	IRandom & random;
	const ISpellRules & rules;

	Context ctx;
	const HeroCaster * enemyCaster = nullptr;
	int active = -1;
	int side = ATTACKER;
	bool pricing = false; ///< pricing the removal of an effect on a scratch copy
	bool victoryNear = false;
	std::vector<AttackList> melee;
	std::vector<AttackList> ranged;
	std::vector<bool> canAttack;
	/// The same lists as the enemy caster sees them, used to price his spells
	std::vector<AttackList> enemyMelee;
	std::vector<AttackList> enemyRanged;
	std::vector<bool> enemyCanAttack;
	std::vector<int> order;

	const Stack & stack(int index) const { return model.field.stacks.at(index); }
	const TargetInfo & targetOf(int index) const { return model.field.targets.at(index); }

	void prepare(int ownSide, int activeStack, bool partingShot);
	double workOn(const SpellData & spell, int t) const { return pricing ? 1.0 : rules.work(spell, t); }
	int cancelValue(int t, bool harmfulOnly);
	int turncoat(int e, int x) const;
	int hypnotizeValue(const SpellData & spell, int t);
	static void removeEffect(Stack & s, const SpellData & effect);
	SpellChoice teleport(const SpellData & spell);
	SpellChoice sacrifice(const SpellData & spell);
	bool nobodyElseActs() const;
	long long areaLosses(const SpellData & spell, Hex centre) const;
	void strikeLists();
	void swapViews();

	bool targetNow(int t) const;
	double covered(int turns, bool moved) const;
	int total(int t) const { return model.stackWorth(ctx, stack(t)); }
	int moveRank(int index) const;

	int boostAttack(int s, int e, int oldDamage, int turns, double ratio) const;
	int boostDefense(int s, int e, int turns, double ratio) const;
	int estimate100(int attacker, int defender, bool ranged, int attackBonus, int defenseBonus) const;
	int attackPointGain(int s, int e, int turns, int bonus) const;
	int defensePointGain(int s, int turns, int bonus) const;

	int hitValue(const SpellData & spell, int amount, int t) const;
	int enchantmentValue(const SpellData & spell, int t);
	int hasteValue(int s, int increase, int turns) const;
	int slowValue(const SpellData & spell, int e) const;
	int fortuneValue(const SpellData & spell, int s) const;
	int counterstrikeValue(const SpellData & spell, int s) const;
	int protectValue(const SpellData & spell, int s, unsigned schools, int levelCap, int keep) const;
	bool strikeNow(int e) const;
	bool castNowOnOwn(const SpellData & spell, int t) const;

	SpellChoice evaluate(const SpellData & spell, int mana);
	SpellChoice enchantment(const SpellData & spell);
	SpellChoice area(const SpellData & spell);
	SpellChoice chain(const SpellData & spell);
	int chainFrom(const SpellData & spell, int start) const;
	SpellChoice revive(const SpellData & spell);
	SpellChoice summon(const SpellData & spell);
	SpellChoice earthquake(const SpellData & spell);
};

}
