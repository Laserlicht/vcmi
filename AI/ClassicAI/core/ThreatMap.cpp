/*
 * ThreatMap.cpp, part of VCMI engine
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
bool multiHeaded(const Stack & s)
{
	return s.allAroundAttack || s.threeHeadedAttack;
}

/// Contact directions struck by a stack attacking in the given direction
std::vector<int> headDirections(const Stack & s, int attackDirection)
{
	const auto & ring = contactRing(s.wide);
	if(!s.threeHeadedAttack)
		return ring;

	const auto it = std::find(ring.begin(), ring.end(), attackDirection);
	if(it == ring.end())
		return {};
	const size_t index = it - ring.begin();
	const size_t count = ring.size();
	return {ring[(index + count - 1) % count], ring[index], ring[(index + 1) % count]};
}
}

int BattleDecider::strikeDirection(const Stack & striker, Hex from, const std::vector<Hex> & targetHexes) const
{
	const int directions = striker.wide ? 8 : 6;
	for(int direction = 0; direction < directions; ++direction)
	{
		const Hex h = contactHex(from, striker.wide, striker.side, direction);
		if(h != NO_HEX && std::find(targetHexes.begin(), targetHexes.end(), h) != targetHexes.end())
			return direction;
	}
	return -1;
}

int BattleDecider::splashValue(int mover, const Context & ctx, const std::vector<int> & dangerous)
{
	const Stack & s = stack(mover);
	const int side = s.controller();
	int damage = 0;
	for(const int i : dangerous)
	{
		const Stack & e = stack(i);
		if(e.areaShot && e.canShoot)
			damage += model.estimate(i, mover, true, e.count, true, 0);
		else if(e.breathAttack)
			damage += model.estimate(i, mover, false, e.count, true, 0);
	}
	damage += model.rules.enemyAreaSpellDamage(mover);
	if(damage <= 0 || side < 0)
		return 0;
	return model.lossValue(ctx, s, s.canShoot, damage, false);
}

ThreatMap BattleDecider::threatMap(int mover, const Context & ctx, std::vector<int> & dangerous)
{
	const Stack & s = stack(mover);
	const int side = s.controller();
	ThreatMap threat{};
	dangerous.clear();

	const int floor = -model.lossValue(ctx, s, s.canShoot, hitsOf(mover, ctx), false);
	const auto add = [&](Hex h, int value)
	{
		threat[h] = std::max(threat[h] + value, floor);
	};

	// losses to fire walls and the moat are valued with the attack floor, as in the original
	Context terrainContext = ctx;
	terrainContext.minDefense = ctx.minAttack;

	for(const auto & [hex, damage] : model.field.fireWalls)
		threat.at(hex) -= model.lossValue(terrainContext, s, false, damage, ctx.bodyCount);

	if(model.field.siege.moatDamage > 0)
	{
		const int loss = model.lossValue(terrainContext, s, false, model.field.siege.moatDamage, ctx.bodyCount);
		for(Hex h = 0; h < FIELD_SIZE; ++h)
		{
			if(!model.field.moat.test(h))
				continue;
			if(model.field.siege.drawbridgeUp && (h == GATE_MOAT_HEX || h == GATE_OUTER_MOAT_HEX))
				continue;
			threat[h] -= loss;
		}
	}

	if(easyComputer(side))
		return threat;

	for(int i = 0; i < model.size(); ++i)
	{
		const Stack & e = stack(i);
		if(e.side == side || e.attacksDisabled() || e.isTower() || e.position == NO_HEX || i == mover)
			continue;
		if(e.canShoot)
		{
			dangerous.push_back(i);
			continue;
		}

		const CombatPath path = model.searchPaths(i, e.speed + 1, e.speed + 1, 1 - side);

		bool inContact = false;
		for(int j = 0; j < model.size(); ++j)
		{
			const Stack & own = stack(j);
			if(own.side != side || !own.alive() || own.isTower())
				continue;
			const int cost = path.enemyCost(own.position, own.front());
			if(cost >= 0 && cost <= e.speed)
				inContact = true;
		}

		const int weight = -model.attackEffect(ctx, i, mover, false, 0);

		if(inContact)
		{
			dangerous.push_back(i);
			if(!multiHeaded(e) || !hardSide(side))
				continue;

			std::array<int, FIELD_SIZE> marked;
			marked.fill(-1);
			for(int j = 0; j < model.size(); ++j)
			{
				const Stack & own = stack(j);
				if(j == mover || own.side != side || !own.alive())
					continue;
				const int cost = path.enemyCost(own.position, own.front());
				if(cost < 0 || cost > e.speed)
					continue;

				std::vector<Hex> ownHexes = {own.position};
				if(own.wide)
					ownHexes.push_back(own.front());

				std::bitset<FIELD_SIZE> struck;
				for(Hex from = 0; from < FIELD_SIZE; ++from)
				{
					const bool present = from == e.position;
					if(!present && (!path.canStop(from) || path.cost[from] > e.speed))
						continue;
					const int direction = strikeDirection(e, from, ownHexes);
					if(direction < 0)
						continue;
					for(const int head : headDirections(e, direction))
						if(const Hex h = contactHex(from, e.wide, e.side, head); h != NO_HEX)
							struck.set(h);
				}

				for(Hex h = 0; h < FIELD_SIZE; ++h)
				{
					if(!struck.test(h) || marked[h] == j)
						continue;
					add(h, marked[h] < 0 ? weight : -1);
					marked[h] = j;
				}
			}
			continue;
		}

		if(weight >= 0)
			continue;

		std::bitset<FIELD_SIZE> affected;
		for(Hex h = 0; h < FIELD_SIZE; ++h)
		{
			if(!path.visited.test(h))
				continue;
			affected.set(h);
			if(e.wide && !model.field.moat.test(h))
				if(const Hex front = e.front(h); front != NO_HEX && !path.visited.test(front))
					affected.set(front);
		}
		for(Hex h = 0; h < FIELD_SIZE; ++h)
			if(affected.test(h))
				add(h, weight);
	}

	if(!hardSide(side))
		return threat;

	const int splash = splashValue(mover, ctx, dangerous);
	std::bitset<FIELD_SIZE> touched;
	for(int j = 0; j < model.size(); ++j)
	{
		const Stack & own = stack(j);
		if(j == mover || own.side != side || !own.alive() || own.position == NO_HEX || own.isTower())
			continue;
		for(const int direction : contactRing(own.wide))
		{
			const Hex contact = contactHex(own.position, own.wide, own.side, direction);
			if(contact == NO_HEX)
				continue;
			if(splash != 0)
			{
				add(contact, touched.test(contact) ? -1 : -splash);
				touched.set(contact);
			}
			if(own.breathAttack)
			{
				const int lineDirection = direction == 6 ? (own.side == ATTACKER ? 5 : 0)
					: direction == 7 ? (own.side == ATTACKER ? 3 : 2) : direction;
				if(const Hex beyond = neighbour(contact, lineDirection); beyond != NO_HEX)
					add(beyond, -model.lossValue(ctx, s, s.canShoot, model.estimate(j, mover, false, own.count, true, 0), false));
			}
		}
	}
	return threat;
}

}
