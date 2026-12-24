/*
 * SpellReader.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "BattleReader.h"
#include "../core/CreatureSpells.h"

#include "../../../lib/constants/EntityIdentifiers.h"

class CSpell;

namespace spells
{
class Caster;
}

namespace classicai
{

/// Spells of the heroes in a battle and the spell rules of VCMI
class SpellReader : public ISpellRules
{
public:
	explicit SpellReader(const BattleReader & reader) : reader(reader) {}

	/// Spells the hero of the side may cast now; empty without a hero or spell book
	HeroCaster caster(int side, bool onlyCastable) const;

	double work(const SpellData & spell, int stack) const override;
	int spellDamage(const SpellData & spell, int stack, int amount) const override;
	bool hasEffect(const SpellData & spell, int stack) const override;
	int morale(int stack) const override;
	int luck(int stack) const override;
	bool immuneToMorale(int stack) const override;
	std::vector<SpellData> activeEffects(int stack) const override;
	std::vector<Hex> teleportHexes(const SpellData & spell, int stack) const override;

	/// Values of a spell cast at a mastery level by the hero of a side or by a creature
	SpellData describe(const CSpell & spell, int side, int casterStack, int mastery) const;

private:
	const BattleReader & reader;

	const spells::Caster * casterOf(const SpellData & spell) const;
};

/// Deliberate spell casting of the creatures in a battle
class CreatureReader : public ICreatureSpellRules
{
public:
	/// `rolled` is the spell a creature with random damage spells casts this turn
	CreatureReader(const BattleReader & reader, const SpellReader & spells, SpellID rolled)
		: reader(reader), spells(spells), rolled(rolled)
	{}

	std::optional<CreatureCast> ability(int stack) const override;
	bool canRaise(int caster, int target) const override;
	std::vector<SpellData> usefulSpells(int caster, int target) const override;

private:
	const BattleReader & reader;
	const SpellReader & spells;
	SpellID rolled;
};

/// Value of a bonus in the effects of a spell at a mastery level, 0 if there is none
int spellBonusValue(const CSpell & spell, int mastery, const std::string & bonusType);

}
