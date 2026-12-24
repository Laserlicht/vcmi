/*
 * Shooter.cpp, part of VCMI engine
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
constexpr int INCAPACITATED_DIVISOR = 10;
constexpr int TURN_LIMIT = 5;
constexpr int WALL_PREFERENCE = 3;
constexpr int NO_WALL_VALUE = 100;
}

bool BattleDecider::easyComputer(int side) const
{
	return model.field.difficulty == Difficulty::EASY && model.field.computer.at(side);
}

bool BattleDecider::hardSide(int side) const
{
	return model.field.difficulty >= Difficulty::HARD || !model.field.computer.at(side);
}

int BattleDecider::shotDivisor(int attacker, int defender, const Context & ctx) const
{
	if(easyComputer(ctx.side))
		return 1;
	const Stack & e = stack(defender);
	if(e.incapacitated)
		return INCAPACITATED_DIVISOR;
	const bool hasTarget = defender < static_cast<int>(model.field.targets.size()) && model.field.targets[defender].target >= 0;
	if(e.attacksDisabled() || !hasTarget)
		return TURN_LIMIT;
	const int time = model.targetTime(defender, e.speed);
	return time > TURN_LIMIT ? TURN_LIMIT : time;
}

int BattleDecider::shotValue(int attacker, int defender, const Context & ctx) const
{
	return model.attackEffect(ctx, attacker, defender, true, 0) / shotDivisor(attacker, defender, ctx);
}

Decision BattleDecider::bestShot(int mover, int side, const Context & ctx)
{
	const Stack & s = stack(mover);
	Decision best;
	bool bestIncapacitated = false;

	const auto consider = [&](int target, Hex aim, int value)
	{
		const bool incapacitated = stack(target).incapacitated;
		const bool first = best.kind == Decision::Kind::NONE;
		const bool better = first || (bestIncapacitated && !incapacitated)
			|| (bestIncapacitated == incapacitated && value >= best.score);
		if(!better)
			return;
		best.kind = Decision::Kind::SHOOT;
		best.target = target;
		best.hex = aim;
		best.score = value;
		bestIncapacitated = incapacitated;
	};

	for(int i = 0; i < model.size(); ++i)
	{
		const Stack & e = stack(i);
		if(e.side == side || !e.alive() || e.isTower())
			continue;
		if(ctx.forecast && CombatModel::hits(e, true) == 0)
			continue;

		if(!s.areaShot)
		{
			consider(i, e.position, shotValue(mover, i, ctx));
			continue;
		}

		const auto areaValue = [&](Hex aim)
		{
			int total = 0;
			for(int j = 0; j < model.size(); ++j)
			{
				const Stack & other = stack(j);
				if(!other.alive() || other.position == NO_HEX)
					continue;
				const auto touches = [&](Hex h) { return onField(h) && hexDistance(aim, h) <= 1; };
				if(!touches(other.position) && !touches(other.front()))
					continue;
				if(s.undead && other.undead && !other.occupies(aim))
					continue;
				if(other.side == side)
					total -= model.attackEffect(ctx, mover, j, true, 0);
				else
					total += shotValue(mover, j, ctx);
			}
			return total;
		};

		Hex aim = e.position;
		int value = areaValue(aim);
		if(e.wide && onField(e.front()))
		{
			const int second = areaValue(e.front());
			if(second > value)
			{
				value = second;
				aim = e.front();
			}
		}
		if(value >= 0)
			consider(i, aim, value);
	}
	return best;
}

int BattleDecider::randomWeakestWall()
{
	int weakest = NO_WALL_VALUE;
	std::vector<int> candidates;
	for(int i = 0; i < 4; ++i)
	{
		const int strength = model.field.siege.wall[i];
		if(strength <= 0 || strength > weakest)
			continue;
		if(strength < weakest)
			candidates.clear();
		weakest = strength;
		candidates.push_back(i);
	}
	if(candidates.empty())
		return -1;
	return candidates[random.range(0, static_cast<int>(candidates.size()) - 1)];
}

std::optional<int> BattleDecider::wallTarget(int mover, int side, const Context & ctx, int value)
{
	const Siege & siege = model.field.siege;
	if(!stack(mover).wallBreaker || ctx.forecast || !siege.active || side != ATTACKER)
		return std::nullopt;
	if(std::none_of(siege.wall.begin(), siege.wall.end(), [](int w) { return w > 0; }))
		return std::nullopt;

	model.assignTargets(side, -1, false, ctx);
	int idle = 0;
	for(int i = 0; i < model.size(); ++i)
		if(stack(i).side == side && stack(i).alive() && model.field.targets[i].target < 0)
			idle += model.stackWorth(ctx, stack(i));

	const bool prefersWall = ctx.foe == 0
		|| (ctx.own > 0 && static_cast<double>(idle) / ctx.own > WALL_PREFERENCE * static_cast<double>(value) / ctx.foe);
	if(!prefersWall)
		return std::nullopt;
	return randomWeakestWall();
}

Decision BattleDecider::shooter(int mover, const Context & ctx)
{
	const int side = stack(mover).controller();
	model.assignTargets(1 - side, -1, false, ctx);

	Decision best = bestShot(mover, side, ctx);
	if(best.kind == Decision::Kind::SHOOT && best.score == 0 && ctx.bodyCount)
	{
		Context quality = ctx;
		quality.bodyCount = false;
		best = bestShot(mover, side, quality);
	}

	if(const auto wall = wallTarget(mover, side, ctx, best.kind == Decision::Kind::SHOOT ? best.score : 0))
	{
		Decision result;
		result.kind = Decision::Kind::SHOOT_WALL;
		result.wall = *wall;
		return result;
	}

	if(best.kind == Decision::Kind::NONE)
		best.kind = Decision::Kind::DEFEND;
	return best;
}

}
