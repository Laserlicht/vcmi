/*
 * CombatModel.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "Battle.h"
#include "CombatPath.h"

namespace classicai
{

/// Quantities of one side computed before a decision
struct Context
{
	int side = ATTACKER;
	int minAttack = 0;
	int minDefense = 0;
	int own = 0;
	int foe = 0;
	int ownAwake = 0;
	int foeAwake = 0;
	bool bodyCount = false;
	bool forecast = false;
	int roundsAhead = 1;
};

/// Shared combat model: hit points, damage, combat value, exchanges, targets and move order
class CombatModel
{
public:
	CombatModel(Battlefield & field, const IBattleRules & rules) : field(field), rules(rules) {}

	Battlefield & field;
	const IBattleRules & rules;

	Stack & stack(int index) { return field.stacks.at(index); }
	const Stack & stack(int index) const { return field.stacks.at(index); }
	int size() const { return static_cast<int>(field.stacks.size()); }

	static int hits(const Stack & s, bool forecast = false);
	static void setForecast(Stack & s, int damage);

	/// Damage estimate with the double shot; capped at the health of the defender if requested
	int estimate(int attacker, int defender, bool ranged, int troops, bool capped, int distance) const;
	int damageFromHits(int attacker, int attackerHits, int defender, bool ranged, int distance) const;
	int flameReturn(int damage, int attacker, int defender, int defenderHits) const;

	float perHeadValue(const Context & ctx, const Stack & s, bool ranged) const;
	int stackWorth(const Context & ctx, const Stack & s) const;
	int lossValue(const Context & ctx, const Stack & s, bool ranged, int damage, bool bodyCount) const;

	Context context(int side) const;

	bool strikesBack(const Stack & defender, const Stack & attacker) const;
	/// Plays one attack with retaliation and second strike on the hit values
	void exchange(const Context & ctx, int attacker, int & attackerHits, int defender, int & defenderHits, bool ranged, int distance) const;
	int attackEffect(const Context & ctx, int attacker, int defender, bool ranged, int distance) const;
	int duel(const Context & ctx, int attacker, int defender, int distance) const;

	/// Path search of a stack on the current board
	/// Stacks not on `friendlySide` are enemies of the search; default is the controller of the mover
	CombatPath searchPaths(int mover, int speed, int limit, int friendlySide = -1) const;

	static int turns(int distance, int speed);
	void assignTargets(int side, int mover, bool onlyMelee, const Context & ctx);
	int targetTime(int index, int speed) const;

	/// Stacks in predicted order of action
	std::vector<int> moveOrder(int actingStack) const;
};

/// Fraction of an army value gained by changing morale or luck from `value` by `change`
double moraleGain(int value, int change);
double luckGain(int value, int change);

}
