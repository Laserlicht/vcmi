/*
 * Targeting.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "Targeting.h"

#include <algorithm>

namespace classicai
{

namespace
{
constexpr int HALF_DISTANCE = 300;
constexpr int OBJECTIVE_INCOME = 5000000;
constexpr int INITIAL_DISTANCE = 1000;
constexpr int DISTANCE_MARGIN = 200;
constexpr int MAXIMUM_DISTANCE = 32000;

int clamp32(long long value)
{
	return static_cast<int>(std::clamp<long long>(value, -2000000000, 2000000000));
}
}

int influenceShare(int value, int cost, int near)
{
	if(cost <= near)
		return value;
	// the product is computed in 32 bits and wraps for huge values
	const int product = static_cast<int>(static_cast<uint32_t>(value) * static_cast<uint32_t>(HALF_DISTANCE));
	return product / (cost + HALF_DISTANCE - near);
}

bool acceptsDanger(int influence, int barrier, int danger)
{
	return danger <= LETHAL_CUTOFF && static_cast<long long>(influence) + barrier >= OBJECTIVE_INCOME;
}

int netValue(const NetInput & in, int factor)
{
	long long base = static_cast<long long>(in.influence) + in.barrier;
	int danger = in.danger;
	// lethal danger is accepted for an objective
	if(acceptsDanger(in.influence, in.barrier, danger))
		danger = OBJECTIVE_DANGER;
	if(base >= LETHAL_CUTOFF)
		base += danger;
	if(base >= LETHAL_CUTOFF)
		base += in.monsterValue;

	if(in.currentTarget)
		return clamp32(base >= 0 ? static_cast<long long>(base * 1.5) + 20 : static_cast<long long>(base / 1.5) + 20);
	if(base > 0)
		return clamp32(std::max<long long>(1, base * factor / 100));
	return clamp32(static_cast<long long>(base * (100.0 / factor)));
}

int targetScore(int net, int cost)
{
	if(net <= 0 || cost <= 100)
		return net;
	return clamp32(std::max<long long>(1, static_cast<long long>(net) * 100 / cost));
}

bool challengerWins(const TargetCandidate & holder, const TargetCandidate & challenger)
{
	if(challenger.value == 0 && holder.value > 0)
		return false;
	if(challenger.value == 0 && challenger.score <= holder.score)
		return false;
	if(challenger.critical)
		return true;
	if(holder.value == 0 && challenger.value > 0)
		return true;
	if(holder.near != challenger.near)
		return challenger.near;
	if(holder.near)
		return challenger.realCost != holder.realCost ? challenger.realCost < holder.realCost : challenger.score > holder.score;
	return challenger.score > holder.score;
}

SearchRange searchRange(bool hasTarget, int targetDistance, int movementLeft, bool lastHero)
{
	SearchRange result{INITIAL_DISTANCE, MAXIMUM_DISTANCE};
	if(lastHero)
		result.first = MAXIMUM_DISTANCE;
	else if(hasTarget)
		result.first = std::max(INITIAL_DISTANCE, targetDistance + movementLeft + DISTANCE_MARGIN);
	result.first = std::min(result.first, result.bound);
	return result;
}

}
