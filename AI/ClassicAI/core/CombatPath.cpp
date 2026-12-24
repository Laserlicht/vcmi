/*
 * CombatPath.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "CombatPath.h"

#include <algorithm>
#include <queue>
#include <tuple>

namespace classicai
{

void CombatPath::search(const PathRequest & r)
{
	visited.reset();
	numbered.reset();
	cost.fill(0);
	flight.fill(0);
	previous.fill(NO_HEX);
	origin = r.start;
	if(!onField(r.start))
		return;

	const Hex startFront = r.wide ? frontHex(r.start, r.side) : NO_HEX;
	const auto isOwnHex = [&](Hex h) { return h == r.start || (r.wide && h == startFront); };
	const auto slows = [&](Hex h) { return !r.ignoresSlowing && onField(h) && r.slowing.test(h) && !isOwnHex(h); };
	const auto free = [&](Hex h) { return playable(h) && (!r.blocked.test(h) || isOwnHex(h)) && (r.enemyAt[h] < 0); };

	struct Entry
	{
		int cost;
		int order;
		Hex hex;
		bool operator<(const Entry & other) const { return std::tie(cost, order) > std::tie(other.cost, other.order); }
	};

	std::priority_queue<Entry> queue;
	int order = 0;
	visited.set(r.start);
	numbered.set(r.start);
	queue.push({0, order++, r.start});

	while(!queue.empty())
	{
		const Entry current = queue.top();
		queue.pop();
		const Hex from = current.hex;
		if(current.cost != cost[from])
			continue;

		const Hex fromFront = r.wide ? frontHex(from, r.side) : NO_HEX;

		for(int direction = 0; direction < 6; ++direction)
		{
			const Hex to = neighbour(from, direction);
			if(to == NO_HEX || !playable(to))
				continue;

			const Hex toFront = r.wide ? frontHex(to, r.side) : NO_HEX;
			const bool enterable = free(to) && (!r.wide || (toFront != NO_HEX && free(toFront)));

			const bool newMoatBase = slows(to) && to != from && to != fromFront;
			const bool newMoatFront = r.wide && slows(toFront) && toFront != from && toFront != fromFront;
			const bool newMoat = newMoatBase || newMoatFront;

			// mark enemies next to the current hex, also from hexes a flyer only crosses
			for(const Hex contact : {to, toFront})
			{
				if(contact == NO_HEX || r.enemyAt[contact] < 0)
					continue;

				int mark = current.cost;
				const bool standsInMoat = newMoatBase;
				const bool anyInMoat = slows(to) || (r.wide && slows(toFront));
				if(r.limit <= r.speed && anyInMoat)
					continue;
				if(standsInMoat && r.speed > 0)
					mark += r.speed;

				if(!numbered.test(contact) || mark < cost[contact])
				{
					numbered.set(contact);
					cost[contact] = mark;
				}
			}

			int flightCount = 0;
			if(!enterable)
			{
				if(!r.flyer)
					continue;
				flightCount = flight[from] + 1;
				if(flightCount >= r.speed)
					continue;
			}

			if(newMoat && r.forbidSlowing)
				continue;

			int step = 1;
			if(newMoat && r.speed > 0)
				step = r.speed - (current.cost % r.speed);

			const int total = current.cost + step;
			if(total > r.limit)
				continue;
			if(visited.test(to) && total >= cost[to])
				continue;
			if(static_cast<int>(queue.size()) >= QUEUE_CAPACITY)
				continue;

			visited.set(to);
			numbered.set(to);
			cost[to] = total;
			flight[to] = flightCount;
			previous[to] = from;
			queue.push({total, order++, to});
		}
	}
}

int CombatPath::enemyCost(Hex base, Hex front) const
{
	int result = -1;
	for(const Hex h : {base, front})
		if(onField(h) && numbered.test(h) && (result < 0 || cost[h] < result))
			result = cost[h];
	return result;
}

std::vector<Hex> CombatPath::pathTo(Hex destination) const
{
	std::vector<Hex> result;
	if(!onField(destination) || !visited.test(destination))
		return result;

	for(Hex h = destination; h != origin && h != NO_HEX && static_cast<int>(result.size()) < FIELD_SIZE; h = previous[h])
		result.push_back(h);
	std::reverse(result.begin(), result.end());
	return result;
}

}
