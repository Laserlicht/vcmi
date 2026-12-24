/*
 * Machines.cpp, part of VCMI engine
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
constexpr int TURN_LIMIT = 5;
constexpr int OPENNESS_START = 100;
constexpr int NEXT_TO_SHOOTER = 1000;
}

Decision BattleDecider::decide(int mover)
{
	const Stack & s = stack(mover);
	if(model.field.tactics)
		return placement(mover);
	if(s.machine == Machine::ARROW_TOWER)
		return tower(mover);
	if(s.machine == Machine::FIRST_AID_TENT)
		return firstAidTent(mover);

	const Context ctx = model.context(s.controller());
	if(s.canShoot || s.machine == Machine::BALLISTA)
		return shooter(mover, ctx);
	return melee(mover, ctx);
}

Decision BattleDecider::tower(int mover)
{
	const Stack & s = stack(mover);
	const int side = s.controller();
	const Context ctx = model.context(side);
	model.assignTargets(1 - side, -1, false, ctx);

	const auto choose = [&](bool bodyCount)
	{
		Decision best;
		for(int i = 0; i < model.size(); ++i)
		{
			const Stack & e = stack(i);
			if(e.side == side || !e.alive() || e.isTower())
				continue;
			const int damage = model.estimate(mover, i, true, s.count, false, 0);
			const bool hasTarget = model.field.targets.at(i).target >= 0;
			int divisor = TURN_LIMIT;
			if(!e.attacksDisabled() && hasTarget)
				divisor = std::min(model.targetTime(i, e.speed), TURN_LIMIT);
			const int value = model.lossValue(ctx, e, e.canShoot, damage, bodyCount) / divisor;
			if(best.target < 0 || value >= best.score)
			{
				best.kind = Decision::Kind::SHOOT;
				best.target = i;
				best.hex = e.position;
				best.score = value;
			}
		}
		return best;
	};

	Decision result = choose(ctx.bodyCount);
	if(result.target >= 0 && result.score == 0 && ctx.bodyCount)
		result = choose(false);
	if(result.target < 0)
		result.kind = Decision::Kind::DEFEND;
	return result;
}

Decision BattleDecider::firstAidTent(int mover)
{
	const int side = stack(mover).controller();
	Decision result;
	result.kind = Decision::Kind::DEFEND;

	int worst = 0;
	for(int i = 0; i < model.size(); ++i)
	{
		const Stack & s = stack(i);
		if(s.side != side || !s.alive() || s.isSiegeWeapon() || s.topDamage <= 0 || s.topDamage < worst)
			continue;
		worst = s.topDamage;
		result.kind = Decision::Kind::HEAL;
		result.target = i;
		result.hex = s.position;
	}
	return result;
}

Decision BattleDecider::catapult(int mover, bool ballistics)
{
	const Siege & siege = model.field.siege;
	const std::array<int, 8> parts = {siege.wall[0], siege.wall[1], siege.wall[2], siege.wall[3], siege.gate, siege.keep, siege.upperTower, siege.lowerTower};

	Decision result;
	result.kind = Decision::Kind::DEFEND;
	const auto shoot = [&](int part)
	{
		result.kind = Decision::Kind::SHOOT_WALL;
		result.wall = part;
		return result;
	};

	if(std::none_of(parts.begin(), parts.end(), [](int strength) { return strength > 0; }))
		return result;
	if(ballistics && siege.gate > 0)
		return shoot(4);

	const auto standing = std::count_if(siege.wall.begin(), siege.wall.end(), [](int strength) { return strength > 0; });
	if(standing == 4 || (!ballistics && standing > 0))
		return shoot(randomWeakestWall());

	for(const int part : {4, 5, 6, 7, 0, 1, 2, 3})
		if(parts[part] > 0)
			return shoot(part);
	return result;
}

Decision BattleDecider::placement(int mover)
{
	const Stack & s = stack(mover);
	const Context ctx = model.context(s.controller());
	if(!s.shooter)
		return melee(mover, ctx);

	Decision wait;
	wait.kind = Decision::Kind::WAIT;
	if(easyComputer(s.controller()) || s.speed == 0)
		return wait;

	const auto openness = [&](Hex base)
	{
		int empty = 0;
		int emptyAfterShooter = 0;
		bool nextToShooter = false;
		std::vector<bool> seen(model.size(), false);
		for(const int direction : contactRing(s.wide))
		{
			const Hex h = contactHex(base, s.wide, s.side, direction);
			if(h == NO_HEX || !playable(h))
				continue;
			const int other = model.field.stackAt(h);
			if(other < 0 || other == mover)
			{
				++empty;
				++emptyAfterShooter;
			}
			else if(stack(other).shooter)
			{
				nextToShooter = true;
				emptyAfterShooter = 0;
			}
		}
		return nextToShooter ? NEXT_TO_SHOOTER + emptyAfterShooter : empty;
	};

	const CombatPath path = model.searchPaths(mover, 1000, 1000);

	int best = OPENNESS_START;
	Hex bestHex = NO_HEX;
	for(Hex h = 0; h < FIELD_SIZE; ++h)
	{
		const bool present = h == s.position;
		if(!present && !path.canStop(h))
			continue;
		if(!model.field.placementZone.test(h))
			continue;
		const int value = openness(h);
		if(value < best || (value == best && present && bestHex != NO_HEX))
		{
			best = value;
			bestHex = h;
		}
	}

	if(bestHex == NO_HEX || bestHex == s.position)
		return wait;
	Decision result;
	result.kind = Decision::Kind::MOVE;
	result.hex = bestHex;
	return result;
}

}
