/*
 * CombatModel.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "CombatModel.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace classicai
{

namespace
{
constexpr float VALUE_PER_SKILL_POINT = 0.05f;
constexpr int BODY_COUNT_VALUE = 1000;
constexpr int LONG_RANGE_SEARCH = 127;
constexpr int PLACEMENT_SPEED = 1000;
}

int CombatModel::hits(const Stack & s, bool forecast)
{
	int total = s.clone ? 1 : s.count * s.hp - s.topDamage;
	if(forecast)
		total = std::max(0, total - s.forecastDamage);
	return total;
}

void CombatModel::setForecast(Stack & s, int damage)
{
	s.forecastDamage = std::min(damage, hits(s));
}

int CombatModel::estimate(int attacker, int defender, bool ranged, int troops, bool capped, int distance) const
{
	int damage = std::max(1, rules.damage(attacker, defender, ranged, troops, distance));
	if(ranged && stack(attacker).strikesTwice)
		damage *= 2;
	if(capped)
		damage = std::min(damage, hits(stack(defender)));
	return damage;
}

int CombatModel::damageFromHits(int attacker, int attackerHits, int defender, bool ranged, int distance) const
{
	const int hp = stack(attacker).hp;
	return estimate(attacker, defender, ranged, (attackerHits + hp - 1) / hp, true, distance);
}

int CombatModel::flameReturn(int damage, int attacker, int defender, int defenderHits) const
{
	if(stack(attacker).fireImmune)
		return 0;
	return static_cast<int>(static_cast<float>(std::min(damage, defenderHits)) * stack(defender).fireShield);
}

float CombatModel::perHeadValue(const Context & ctx, const Stack & s, bool ranged) const
{
	const int attackMod = (ranged ? s.attackRanged : s.attackMelee) - s.tableAttack;
	const int defenseMod = s.defense - s.tableDefense;

	const float defense = (1.0f + VALUE_PER_SKILL_POINT * static_cast<float>(defenseMod - ctx.minDefense))
		* (ranged ? s.reductionRanged : s.reductionMelee);
	float attack = 1.0f + VALUE_PER_SKILL_POINT * static_cast<float>(attackMod - ctx.minAttack);

	if(ranged && !s.canShoot)
		ranged = false;
	if(s.shooter && !ranged)
		attack *= 0.5f;

	if(s.machine == Machine::BALLISTA && s.artilleryLevel >= 0)
	{
		static constexpr std::array<float, 4> factor = {1.0f, 1.5f, 1.5f, 2.0f};
		if(s.artilleryLevel >= 2)
			attack *= 2;
		attack *= factor.at(std::min(s.artilleryLevel, 3));
	}

	const double tableAverage = (s.minDamage + s.maxDamage) / 2.0;
	if(tableAverage > 0 && s.averageDamage != tableAverage)
		attack = static_cast<float>(attack * (s.averageDamage / tableAverage));
	if(ranged && s.strikesTwice)
		attack *= 2;

	float value = static_cast<float>(std::sqrt(std::max(0.0f, attack * defense)) * s.fightValue);

	if(s.isSiegeWeapon() || s.summoned)
	{
		const int own = hits(s);
		int rest = 0;
		for(const auto & other : field.stacks)
			if(other.side == s.side && other.alive() && !other.isSiegeWeapon() && !other.summoned)
				rest += hits(other);
		value = own == 0 ? 0.1f : value * static_cast<float>(rest) / static_cast<float>(rest + own);
	}
	return value;
}

int CombatModel::stackWorth(const Context & ctx, const Stack & s) const
{
	if(s.count <= 0)
		return 0;
	const float u = perHeadValue(ctx, s, s.canShoot);
	if(s.clone)
		return static_cast<int>(static_cast<float>(s.count) * u / 5);
	return static_cast<int>(static_cast<float>(hits(s)) * u / static_cast<float>(s.hp));
}

int CombatModel::lossValue(const Context & ctx, const Stack & s, bool ranged, int damage, bool bodyCount) const
{
	if(s.clone)
		return static_cast<int>(static_cast<float>(s.count) * perHeadValue(ctx, s, ranged) / 5);

	const float u = bodyCount ? BODY_COUNT_VALUE : perHeadValue(ctx, s, ranged);
	const int extra = damage % s.hp + s.topDamage >= s.hp ? s.topDamage : 0;
	return static_cast<int>(static_cast<float>(damage + extra) * u / static_cast<float>(s.hp));
}

Context CombatModel::context(int side) const
{
	Context result;
	result.side = side;

	bool first = true;
	for(const auto & s : field.stacks)
	{
		if(s.count <= 0 || s.isTower())
			continue;
		const int attackMod = (s.canShoot ? s.attackRanged : s.attackMelee) - s.tableAttack;
		const int defenseMod = s.defense - s.tableDefense;
		result.minAttack = first ? attackMod : std::min(result.minAttack, attackMod);
		result.minDefense = first ? defenseMod : std::min(result.minDefense, defenseMod);
		first = false;
	}

	for(const auto & s : field.stacks)
	{
		if(!s.alive() || s.isTower())
			continue;
		const int worth = stackWorth(result, s);
		(s.side == side ? result.own : result.foe) += worth;
		if(!s.attacksDisabled())
			(s.side == side ? result.ownAwake : result.foeAwake) += worth;
	}

	result.bodyCount = static_cast<long long>(result.own) * 2 < result.foe
		&& (field.difficulty > Difficulty::EASY || !field.computer.at(side));

	const int high = std::max(result.ownAwake, result.foeAwake);
	const int low = std::min(result.ownAwake, result.foeAwake);
	if(static_cast<long long>(low) * 5 <= high || high == 0)
	{
		result.roundsAhead = 1;
	}
	else
	{
		const double ratio = static_cast<double>(high) / low;
		for(const double threshold : {2.6, 1.9, 1.5, 1.31, 1.2, 1.13})
		{
			if(!(ratio < threshold))
				break;
			++result.roundsAhead;
		}
	}
	return result;
}

bool CombatModel::strikesBack(const Stack & defender, const Stack & attacker) const
{
	return !defender.petrified && defender.retaliations > 0 && !attacker.noRetaliation;
}

void CombatModel::exchange(const Context & ctx, int attacker, int & attackerHits, int defender, int & defenderHits, bool ranged, int distance) const
{
	const auto strike = [&](int from, int & fromHits, int to, int & toHits, bool shot, int charge)
	{
		const int damage = damageFromHits(from, fromHits, to, shot, charge);
		if(!shot)
			fromHits = std::max(0, fromHits - flameReturn(damage, from, to, toHits));
		toHits = std::max(0, toHits - damage);
	};

	const Stack & a = stack(attacker);
	const Stack & d = stack(defender);
	if(ranged)
		ranged = a.canShoot;

	strike(attacker, attackerHits, defender, defenderHits, ranged, distance);
	if(attackerHits == 0 || defenderHits == 0 || ranged)
		return;

	if(strikesBack(d, a) && (field.difficulty > Difficulty::EASY || !field.computer.at(ctx.side)))
	{
		strike(defender, defenderHits, attacker, attackerHits, false, 0);
		if(attackerHits == 0 || defenderHits == 0)
			return;
	}
	if(a.strikesTwice)
		strike(attacker, attackerHits, defender, defenderHits, false, 0);
}

int CombatModel::attackEffect(const Context & ctx, int attacker, int defender, bool ranged, int distance) const
{
	const Stack & a = stack(attacker);
	const Stack & d = stack(defender);
	if(ranged)
		ranged = a.canShoot;

	int attackerHits = hits(a);
	int defenderHits = hits(d);
	if(ctx.forecast)
	{
		attackerHits -= a.forecastDamage;
		defenderHits -= d.forecastDamage;
		if(attackerHits <= 0 || defenderHits <= 0)
			return 0;
	}

	int attackerLeft = attackerHits;
	int defenderLeft = defenderHits;
	exchange(ctx, attacker, attackerLeft, defender, defenderLeft, ranged, distance);

	int value = lossValue(ctx, d, ranged, defenderHits - defenderLeft, ctx.bodyCount);
	if(attackerHits > attackerLeft)
		value -= lossValue(ctx, a, ranged, attackerHits - attackerLeft, false);
	return value;
}

int CombatModel::duel(const Context & ctx, int attacker, int defender, int distance) const
{
	const Stack & a = stack(attacker);
	const Stack & d = stack(defender);
	const bool ranged = a.canShoot;
	const int attackerStart = hits(a, ctx.forecast);
	const int defenderStart = hits(d, ctx.forecast);

	int attackerHits = attackerStart;
	int defenderHits = defenderStart;
	exchange(ctx, attacker, attackerHits, defender, defenderHits, ranged, distance);
	if(defenderHits > 0 && attackerHits > 0)
		exchange(ctx, defender, defenderHits, attacker, attackerHits, ranged, 0);

	const bool bodyCount = ctx.bodyCount && !ctx.forecast;
	int value = lossValue(ctx, d, ranged, defenderStart - defenderHits, bodyCount);
	if(attackerStart > attackerHits)
		value -= lossValue(ctx, a, ranged, attackerStart - attackerHits, bodyCount);
	return value;
}

CombatPath CombatModel::searchPaths(int mover, int speed, int limit, int friendlySide) const
{
	const Stack & s = stack(mover);
	if(friendlySide < 0)
		friendlySide = s.controller();

	PathRequest request;
	request.start = s.position;
	request.side = s.side;
	request.wide = s.wide;
	request.flyer = s.flyer;
	request.ignoresSlowing = s.ignoresSlowing || s.flyer;
	request.speed = speed;
	request.limit = s.bound || speed == 0 ? 0 : limit;
	rules.terrain(mover, request.blocked, request.slowing);

	// computer stacks in town battles avoid the moat unless they are strong enough to ignore its damage
	if(field.siege.active && field.computer.at(s.side))
	{
		const long long health = hits(s);
		const long long damage = field.siege.moatDamage;
		request.forbidSlowing = (s.side == DEFENDER || !field.siege.drawbridgeUp || health <= 4 * damage) && health <= 40 * damage;
	}

	for(int i = 0; i < size(); ++i)
	{
		const Stack & other = stack(i);
		if(i == mover || !other.alive() || other.position == NO_HEX)
			continue;
		const bool enemy = s.berserk || other.berserk || other.side != friendlySide;
		for(const Hex h : {other.position, other.front()})
		{
			if(!onField(h))
				continue;
			request.blocked.set(h);
			if(enemy)
				request.enemyAt[h] = i;
		}
	}

	CombatPath path;
	path.search(request);
	return path;
}

int CombatModel::turns(int distance, int speed)
{
	if(speed <= 0)
		return 1;
	return std::max(1, (distance + speed - 1) / speed);
}

void CombatModel::assignTargets(int side, int mover, bool onlyMelee, const Context & ctx)
{
	field.targets.resize(field.stacks.size());
	for(int i = 0; i < size(); ++i)
		if(stack(i).side == side)
			field.targets[i] = TargetInfo{-1, 0, 0, std::vector<bool>(field.stacks.size(), false)};

	std::vector<int> moveRank(field.stacks.size(), 0);
	if(onlyMelee)
	{
		const auto order = moveOrder(mover);
		for(size_t i = 0; i < order.size(); ++i)
			moveRank[order[i]] = static_cast<int>(order.size() - i);
	}

	for(int i = 0; i < size(); ++i)
	{
		const Stack & s = stack(i);
		if(s.side != side || !s.alive() || i == mover)
			continue;
		if(s.isSiegeWeapon() && s.machine != Machine::BALLISTA)
			continue;
		if(s.longDisabled || s.hypnotised || s.berserk)
			continue;
		if(ctx.forecast && hits(s, true) == 0)
			continue;
		if(onlyMelee && s.canShoot)
			continue;

		TargetInfo & info = field.targets[i];
		const int speed = field.tactics && i == mover ? PLACEMENT_SPEED : s.speed;

		CombatPath path;
		if(!s.canShoot)
		{
			const int limit = field.tactics ? PLACEMENT_SPEED : (onlyMelee ? speed : LONG_RANGE_SEARCH);
			path = searchPaths(i, field.tactics ? PLACEMENT_SPEED : speed, limit);
		}

		int bestTurns = std::numeric_limits<int>::max();
		int bestEffect = std::numeric_limits<int>::min();

		for(int j = 0; j < size(); ++j)
		{
			const Stack & e = stack(j);
			if(e.side == s.side || e.isTower() || e.position == NO_HEX)
				continue;

			const bool corpse = !e.alive();
			if(!corpse)
			{
				if(onlyMelee && moveRank[j] >= moveRank[i])
					continue;
				if(ctx.forecast && hits(e, true) == 0)
					continue;
			}
			else if(ctx.forecast || s.canShoot || field.stackAt(e.position) >= 0)
			{
				continue;
			}

			int distance = 1;
			int effect = 0;
			if(corpse)
			{
				// dead stacks count if their hex can be occupied this turn
				if(!path.canStop(e.position) || path.cost[e.position] > s.speed)
					continue;
				distance = path.cost[e.position];
			}
			else
			{
				if(!s.canShoot)
				{
					distance = path.enemyCost(e.position, e.front());
					if(distance < 0 || (s.speed == 0 && distance > 0))
						continue;
				}
				effect = attackEffect(ctx, i, j, s.canShoot, distance <= s.speed ? distance : 0);
			}

			const int needed = turns(distance, s.speed);
			if(needed == 1)
				info.reachable[j] = true;
			if(needed < bestTurns || (needed == bestTurns && effect > bestEffect))
			{
				bestTurns = needed;
				bestEffect = effect;
				info.target = j;
				info.gain = effect;
				info.distance = distance;
			}
		}
	}
}

int CombatModel::targetTime(int index, int speed) const
{
	if(stack(index).canShoot || speed == 0)
		return 1;
	return turns(field.targets.at(index).distance, speed);
}

std::vector<int> CombatModel::moveOrder(int actingStack) const
{
	const auto key = [&](const Stack & s)
	{
		if(s.machine == Machine::FIRST_AID_TENT || s.machine == Machine::AMMO_CART)
			return -100000;
		if(s.longDisabled)
			return -10000;
		if(s.hasActed || s.incapacitated)
			return s.speed - 1000;
		if(s.waited || field.waitingPhase)
			return -s.speed;
		return s.speed;
	};

	std::vector<int> order;
	for(int i = 0; i < size(); ++i)
		if(stack(i).alive() && !stack(i).isTower())
			order.push_back(i);

	std::stable_sort(order.begin(), order.end(), [&](int a, int b)
	{
		if(key(stack(a)) != key(stack(b)))
			return key(stack(a)) > key(stack(b));
		return stack(a).slot < stack(b).slot;
	});

	int wanted = actingStack >= 0 ? stack(actingStack).side : ATTACKER;
	for(size_t i = 0; i < order.size(); ++i)
	{
		if(stack(order[i]).side != wanted)
		{
			for(size_t j = i + 1; j < order.size() && key(stack(order[j])) == key(stack(order[i])); ++j)
			{
				if(stack(order[j]).side == wanted)
				{
					std::swap(order[i], order[j]);
					break;
				}
			}
		}
		wanted = 1 - stack(order[i]).side;
	}
	return order;
}

namespace
{
/// Keeps the quirk of the original: for negative values every increase uses the crossing formula
double gain(int value, int change, double aboveZero, double belowZero)
{
	if(change > 0)
	{
		if(value >= 3)
			return 0;
		change = std::min(change, 3 - value);
		if(value >= 0)
			return change * aboveZero;
		if(change <= value)
			return -belowZero * change;
		return value * belowZero + (change + value) * aboveZero;
	}
	if(value <= -3)
		return 0;
	change = std::max(change, -3 - value);
	if(value <= 0)
		return -belowZero * change;
	if(-change <= value)
		return change * aboveZero;
	return -aboveZero * value - (change + value) * belowZero;
}
}

double moraleGain(int value, int change)
{
	return gain(value, change, 0.0173, -0.0833);
}

double luckGain(int value, int change)
{
	return gain(value, change, 0.0173, -0.0122);
}

}
