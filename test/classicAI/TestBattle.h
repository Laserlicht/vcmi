/*
 * TestBattle.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "core/CombatModel.h"

#include <algorithm>
#include <cmath>

namespace classicai::test
{

/// Plain damage rules: 5 % per point of attack above defense, 2.5 % below
class TestRules : public IBattleRules
{
public:
	const Battlefield & field;
	std::bitset<FIELD_SIZE> blocked;
	std::bitset<FIELD_SIZE> slowing;

	explicit TestRules(const Battlefield & field) : field(field) {}

	int damage(int attacker, int defender, bool ranged, int troops, int) const override
	{
		const Stack & a = field.stacks.at(attacker);
		const int difference = (ranged ? a.attackRanged : a.attackMelee) - field.stacks.at(defender).defense;
		const double factor = difference >= 0 ? 1 + std::min(3.0, 0.05 * difference) : std::max(0.3, 1 + 0.025 * difference);
		return std::max(1, static_cast<int>(static_cast<int>(troops * a.averageDamage) * factor));
	}

	int areaSpellDamage = 0;
	std::array<int, 2> spellForce = {0, 0};

	int enemyAreaSpellDamage(int) const override { return areaSpellDamage; }
	int heroSpellForce(int side, int) const override { return spellForce.at(side); }

	void terrain(int, std::bitset<FIELD_SIZE> & outBlocked, std::bitset<FIELD_SIZE> & outSlowing) const override
	{
		outBlocked = blocked;
		outSlowing = slowing;
	}
};

inline Stack makeStack(int side, int slot, Hex position, int count, int hp = 10)
{
	Stack s;
	s.id = side * 10 + slot;
	s.side = side;
	s.slot = slot;
	s.position = position;
	s.count = count;
	s.originalCount = count;
	s.hp = hp;
	s.speed = 5;
	s.fightValue = 100;
	s.aiValue = 100;
	s.minDamage = 2;
	s.maxDamage = 4;
	s.averageDamage = 3;
	return s;
}

}
