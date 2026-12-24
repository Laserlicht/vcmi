/*
 * SpellWorth.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "SpellWorth.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace classicai
{

namespace
{
struct DamageRow
{
	double casts;
	double threshold;
	double slope;
	double intercept;
};

// the slope of row 9 should be 3.533 by the model, the original uses 3.353
constexpr std::array<DamageRow, 14> DAMAGE_CURVE = {{
	{0.0, 4.8, 0.0, 4.0},
	{0.83, 1.557, 0.5, 1.6},
	{1.53, 0.752, 0.987, 0.842},
	{2.11, 0.433, 1.452, 0.492},
	{2.59, 0.275, 1.888, 0.303},
	{2.99, 0.186, 2.291, 0.192},
	{3.33, 0.131, 2.657, 0.124},
	{3.6, 0.095, 2.986, 0.081},
	{3.84, 0.071, 3.277, 0.053},
	{4.03, 0.054, 3.353, 0.035},
	{4.19, 0.041, 3.755, 0.023},
	{4.33, 0.032, 3.947, 0.016},
	{4.44, 0.025, 4.112, 0.01},
	{4.53, 0.0, 4.53, 0.0}
}};

constexpr int DAMAGE_PER_VALUE = 10;
constexpr int ROUNDS_PER_STACK = 7;

int damageWorth(const SpellWorthInput & in, int casts)
{
	const double damage = static_cast<double>(in.aiValue) * (in.power + in.mastery) * in.damageFactor;
	const double ratio = DAMAGE_PER_VALUE * damage / in.army;
	const int n = std::min(casts, 13);

	size_t row = 0;
	while(row + 1 < DAMAGE_CURVE.size() && ratio < DAMAGE_CURVE[row].threshold)
		++row;

	const double powerCap = ratio * DAMAGE_CURVE[row].slope + DAMAGE_CURVE[row].intercept;
	const double manaLimit = ratio * DAMAGE_CURVE[n].casts;
	return static_cast<int>(in.army * std::min(powerCap, manaLimit));
}
}

int plainSpellWorth(const SpellWorthInput & in, const int * stackValuesDescending, int stacks)
{
	if(in.casts <= 0)
		return 0;
	if(in.spellClass == SpellClass::NONE)
		return 1;
	if(in.army <= 0)
		return 0;

	switch(in.spellClass)
	{
	case SpellClass::DAMAGE:
	case SpellClass::MASS_DAMAGE:
		return damageWorth(in, in.casts);
	case SpellClass::FIRST_ROUND_DAMAGE:
		return damageWorth(in, 1);
	case SpellClass::ENCHANTMENT:
	{
		int rounds = in.casts * in.duration;
		int count = stacks;
		if(in.mass)
			rounds = std::min(rounds, ROUNDS_PER_STACK);
		else
		{
			count = 1;
			if(rounds >= ROUNDS_PER_STACK)
			{
				count = std::max(1, std::min(rounds / ROUNDS_PER_STACK, in.duration));
				rounds = ROUNDS_PER_STACK;
			}
		}
		long long total = 0;
		for(int i = 0; i < std::min(count, stacks); ++i)
			total += static_cast<long long>(in.aiValue) * stackValuesDescending[i] * rounds / 700;
		return static_cast<int>(total);
	}
	case SpellClass::SUMMONING:
	{
		const double ratio = std::min(0.9, static_cast<double>(DAMAGE_PER_VALUE) * (in.power + in.mastery) * in.aiValue / in.army);
		return static_cast<int>(in.army * std::min(3.9, ratio * DAMAGE_CURVE[std::min(in.casts, 13)].casts));
	}
	case SpellClass::SPECIAL:
		return static_cast<int>(in.army * static_cast<double>(in.aiValue) * (0.009 + 0.001 * std::sqrt(in.casts)));
	case SpellClass::NONE:
		break;
	}
	return 0;
}

}
