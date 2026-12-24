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
#include "../core/Spells.h"

class CSpell;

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

private:
	const BattleReader & reader;
};

/// Value of a bonus in the effects of a spell at a mastery level, 0 if there is none
int spellBonusValue(const CSpell & spell, int mastery, const std::string & bonusType);

}
