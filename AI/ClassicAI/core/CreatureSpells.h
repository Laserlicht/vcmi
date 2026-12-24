/*
 * CreatureSpells.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "Spells.h"

namespace classicai
{

/// Deliberate spell casting of a creature
struct CreatureCast
{
	enum class Kind
	{
		RAISE, ///< Archangel
		DEMONS, ///< Pit Lord
		RANDOM_ENCHANTMENT, ///< Master Genie
		ENCHANTMENT, ///< Ogre Mage
		ROLLED_DAMAGE ///< Faerie Dragon
	};

	Kind kind = Kind::RAISE;
	SpellData spell; ///< the cast spell; for ROLLED_DAMAGE the one rolled for this turn
	int healthPerCreature = 0; ///< health restored or turned into demons per caster
	Stack demon; ///< stack of a single demon with the bonuses of the hero
};

class ICreatureSpellRules
{
public:
	virtual ~ICreatureSpellRules() = default;

	/// Ability of the stack if it can cast now
	virtual std::optional<CreatureCast> ability(int stack) const = 0;
	/// Whether the fallen of the target can be raised or its body used
	virtual bool canRaise(int caster, int target) const = 0;
	/// Spells a random or fixed enchantment would help the target with
	virtual std::vector<SpellData> usefulSpells(int caster, int target) const = 0;
};

/// Creature spells of the battle AI
class CreatureSpellSelector : public ICreatureSpells
{
public:
	CreatureSpellSelector(BattleDecider & decider, CombatModel & model, IRandom & random, const ISpellRules & spellRules,
		const ICreatureSpellRules & creatureRules, const HeroCaster & enemy)
		: decider(decider), model(model), random(random), spellRules(spellRules), creatureRules(creatureRules), enemy(enemy)
	{}

	std::optional<Decision> choose(int mover, int valueToBeat) override;

private:
	BattleDecider & decider;
	CombatModel & model;
	IRandom & random;
	const ISpellRules & spellRules;
	const ICreatureSpellRules & creatureRules;
	const HeroCaster & enemy;

	std::optional<Decision> raise(int mover, const CreatureCast & cast, int valueToBeat);
	std::optional<Decision> enchant(int mover, const CreatureCast & cast, int valueToBeat);
	std::optional<Decision> damage(int mover, const CreatureCast & cast, int valueToBeat);
};

}
