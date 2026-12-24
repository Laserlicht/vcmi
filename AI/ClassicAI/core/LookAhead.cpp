/*
 * LookAhead.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "BattleDecider.h"

#include <algorithm>

namespace classicai
{

namespace
{
constexpr int ARTIFACT_LIMIT = 1000;
constexpr int EXPERIENCE_LIMIT = 2000;
constexpr int HERO_PRICE = 2500;
constexpr double NOT_ACTED_WEIGHT = 1.2;
constexpr double DEFENDER_BONUS = 1.1;
constexpr double ENEMY_BONUS = 1.1;
constexpr double BASE_THRESHOLD = 0.16;
constexpr double PER_DIFFICULTY = 0.015;
constexpr long long EXPERIENCE_DIVISOR = 200000;
constexpr double EXPERIENCE_CAP = 0.03;
constexpr double ATTACKER_DEDUCTION = 0.06;
}

void BattleDecider::forecastMelee(const Context & ctx, int attacker, const Decision & decision)
{
	if(!playable(decision.hex))
		return;

	const auto add = [&](int stackIndex, int damage)
	{
		Stack & s = model.stack(stackIndex);
		CombatModel::setForecast(s, s.forecastDamage + damage);
	};

	// one strike of `from` against `to`, with the extra victims of its attack
	const auto attack = [&](int from, int to, Hex hex, int distance)
	{
		const Stack & a = stack(from);
		const Stack & d = stack(to);
		const int attackerHits = hitsOf(from, ctx);
		if(attackerHits == 0 || hitsOf(to, ctx) == 0)
			return;

		std::vector<Hex> targetHexes = {d.position};
		if(d.wide)
			targetHexes.push_back(d.front());
		const int direction = strikeDirection(a, hex, targetHexes);

		std::vector<int> victims = {to};
		if((a.allAroundAttack || a.threeHeadedAttack) && direction >= 0)
		{
			const auto & ring = contactRing(a.wide);
			const size_t index = std::find(ring.begin(), ring.end(), direction) - ring.begin();
			std::vector<int> directions = ring;
			if(a.threeHeadedAttack && index < ring.size())
				directions = {ring[(index + ring.size() - 1) % ring.size()], ring[index], ring[(index + 1) % ring.size()]};
			for(const int head : directions)
			{
				const Hex h = contactHex(hex, a.wide, a.side, head);
				const int other = h == NO_HEX ? -1 : model.field.stackAt(h);
				if(other >= 0 && other != from && stack(other).side != a.side
					&& std::find(victims.begin(), victims.end(), other) == victims.end())
					victims.push_back(other);
			}
		}

		int behind = -1;
		if(a.breathAttack && direction >= 0)
		{
			const int line = direction == 6 ? (a.side == ATTACKER ? 5 : 0) : direction == 7 ? (a.side == ATTACKER ? 3 : 2) : direction;
			const Hex beyond = neighbour(contactHex(hex, a.wide, a.side, direction), line);
			behind = beyond == NO_HEX ? -1 : model.field.stackAt(beyond);
			if(behind == from || behind == to)
				behind = -1;
		}

		for(const int victim : victims)
		{
			const int defenderHits = hitsOf(victim, ctx);
			if(defenderHits == 0)
				continue;
			const int damage = model.damageFromHits(from, attackerHits, victim, false, victim == to ? distance : 0);
			const int burn = model.flameReturn(damage, from, victim, defenderHits);
			add(victim, damage);
			if(burn > 0)
				add(from, burn);
		}
		if(behind >= 0 && hitsOf(behind, ctx) > 0)
			add(behind, model.damageFromHits(from, attackerHits, behind, false, 0));
	};

	const int target = decision.target;
	attack(attacker, target, decision.hex, decision.cost);

	const bool retaliates = model.strikesBack(stack(target), stack(attacker))
		&& !(easyComputer(stack(attacker).controller()));
	// the charge distance of the retaliation is the cost at which the retaliator was reached
	if(retaliates)
		attack(target, attacker, stack(target).position, std::max(0, decision.reach));

	if(stack(attacker).strikesTwice && stack(target).forecastDamage < CombatModel::hits(stack(target)))
		attack(attacker, target, decision.hex, decision.cost);
}

int BattleDecider::playOwn(const std::vector<int> & order, int first, int side)
{
	for(int i = first; i < static_cast<int>(order.size()); ++i)
	{
		const int index = order[i];
		const Stack & s = stack(index);
		if(s.attacksDisabled() || s.berserk || s.machine == Machine::CATAPULT || CombatModel::hits(s, true) == 0)
			continue;
		if(s.controller() != side)
			return i;

		Context ctx = model.context(side);
		ctx.forecast = true;
		if(s.canShoot)
		{
			const Decision decision = shooter(index, ctx);
			if(decision.kind != Decision::Kind::SHOOT)
				continue;
			const int damage = model.damageFromHits(index, CombatModel::hits(s, true), decision.target, true, 0);
			Stack & target = model.stack(decision.target);
			CombatModel::setForecast(target, target.forecastDamage + damage);
		}
		else
		{
			const Decision decision = melee(index, ctx);
			if(decision.kind == Decision::Kind::ATTACK)
				forecastMelee(ctx, index, decision);
		}
	}
	return static_cast<int>(order.size());
}

void BattleDecider::lookAhead(int side, bool bothSides)
{
	const std::vector<int> order = model.moveOrder(-1);
	for(const int i : order)
		model.stack(i).forecastDamage = 0;

	realSide = side;
	const int next = playOwn(order, 0, side);
	if(bothSides)
		playOwn(order, next, 1 - side);
	realSide.reset();
}

bool BattleDecider::siegeHopeless(int side) const
{
	const Siege & siege = model.field.siege;
	if(side != ATTACKER || !siege.active || !siege.drawbridgeUp)
		return false;
	for(const int strength : siege.wall)
		if(strength <= 0)
			return false;

	for(const auto & s : model.field.stacks)
	{
		if(!s.alive())
			continue;
		if(s.side == side)
		{
			if(s.flyer || s.machine == Machine::CATAPULT || s.wallBreaker || s.canShoot)
				return false;
		}
		else if(!s.isTower() && !inCastle(s.position))
			return false;
	}
	return true;
}

bool BattleDecider::shouldRetreat(int side, const RetreatInfo & info)
{
	const Difficulty difficulty = model.field.difficulty;
	if(!info.hasHero)
		return false;
	if(model.field.computer.at(side))
	{
		if(difficulty == Difficulty::EASY)
			return false;
		if(difficulty == Difficulty::NORMAL && random.range(1, 100) <= 50)
			return false;
	}
	if(info.shackles || info.mustNotLose || info.townsWithTavern == 0 || info.onlyTownBesieged || info.defendsTownWithoutTunnel)
		return false;
	if(siegeHopeless(side))
		return true;
	if(info.artifactValue < ARTIFACT_LIMIT && info.experience < EXPERIENCE_LIMIT)
		return false;

	lookAhead(side, true);
	const bool wipedOut = std::all_of(model.field.stacks.begin(), model.field.stacks.end(), [&](const Stack & s)
	{
		return s.side != side || !s.alive() || s.isSiegeWeapon() || CombatModel::hits(s, true) == 0;
	});
	if(wipedOut)
		return true;
	if(info.gold < info.ransom + HERO_PRICE)
		return false;

	std::array<long long, 2> force = {0, 0};
	for(const auto & s : model.field.stacks)
	{
		if(s.count <= 0)
			continue;
		long long n = static_cast<long long>(s.count) * s.fightValue;
		if(!s.hasActed)
			n = static_cast<long long>(static_cast<double>(n) * NOT_ACTED_WEIGHT);
		force[s.side] += n;
	}
	if(model.field.siege.active)
		force[DEFENDER] = static_cast<long long>(static_cast<double>(force[DEFENDER]) * DEFENDER_BONUS);
	force[1 - side] = static_cast<long long>(static_cast<double>(force[1 - side]) * ENEMY_BONUS);

	const long long artifacts = info.artifactValue;
	double threshold = BASE_THRESHOLD;
	if(artifacts > 10000)
		threshold += 0.06;
	else if(artifacts > 5000)
		threshold += 0.05;
	else if(artifacts > 0)
		threshold += 0.04;
	threshold -= PER_DIFFICULTY * (4 - static_cast<int>(difficulty));
	threshold += std::min(EXPERIENCE_CAP, static_cast<double>(info.experience / EXPERIENCE_DIVISOR));
	if(side == ATTACKER)
		threshold -= ATTACKER_DEDUCTION;
	threshold = std::min(threshold, BASE_THRESHOLD);

	const long long total = force[0] + force[1];
	return total > 0 && static_cast<double>(force[side]) / static_cast<double>(total) < threshold;
}

}
