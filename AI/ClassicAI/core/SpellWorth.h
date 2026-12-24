/*
 * SpellWorth.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

namespace classicai
{

/// Classification of spells used by quick combat and hero valuation
enum class SpellClass
{
	NONE,
	DAMAGE,
	FIRST_ROUND_DAMAGE,
	MASS_DAMAGE,
	ENCHANTMENT,
	SUMMONING,
	SPECIAL
};

struct SpellWorthInput
{
	SpellClass spellClass = SpellClass::NONE;
	bool mass = false; ///< affects all stacks at this mastery
	int aiValue = 0; ///< at the mastery of the hero
	int mastery = 0;
	int power = 0;
	int duration = 0;
	int casts = 0; ///< affordable casts, 1000 for free spells
	int army = 0; ///< army value of the hero
	double damageFactor = 1; ///< what the hero adds to damage, such as Sorcery
};

/// Army value the spell is worth to a hero over a whole battle, for spells without a target weighting
int plainSpellWorth(const SpellWorthInput & input, const int * stackValuesDescending, int stacks);

}
