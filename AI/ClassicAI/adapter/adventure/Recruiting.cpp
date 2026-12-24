/*
 * Recruiting.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "Recruiting.h"

#include "../../../../lib/CCreatureHandler.h"
#include "../../../../lib/GameLibrary.h"
#include "../../../../lib/mapObjects/CGHeroInstance.h"

namespace classicai
{

Recruitment planRecruitment(const Values & values, const CGHeroInstance * hero, ArmySlots army, std::vector<Offer> offers,
	ResourceSet funds, bool subtractCost, bool hasNeighbour)
{
	Recruitment result;
	const ArmyContext context = values.armyContext(hero, hasNeighbour);
	ArmySlots neighbour{};
	std::vector<ArmyMove> prepared;
	prepareArmy(army, neighbour, context, prepared);

	for(int round = 0; round < 32; ++round)
	{
		Purchase best;
		size_t bestOffer = 0;
		for(size_t i = 0; i < offers.size(); ++i)
		{
			const Offer & offer = offers[i];
			if(offer.count <= 0 || !offer.creature.hasValue())
				continue;
			const ResourceSet unit = offer.creature.toCreature()->getFullRecruitCost();
			int affordable = offer.count;
			if(!offer.free)
				for(int r = 0; r < 7; ++r)
					if(unit[GameResID(r)] > 0)
						affordable = std::min(affordable, funds[GameResID(r)] / unit[GameResID(r)]);
			if(affordable <= 0)
				continue;

			const AddValue added = addValue(army, Values::creature(offer.creature, affordable), context, false);
			long long value = added.value;
			if(value > 0 && subtractCost && !offer.free)
			{
				const long long price = static_cast<long long>(affordable) * values.resourceValue(unit);
				value -= std::min(price, value * 3 / 4);
			}
			if(added.slot >= 0 && value > best.value)
			{
				best = Purchase{offer, affordable, added.slot, static_cast<int>(value)};
				bestOffer = i;
			}
		}
		if(best.value <= 0)
			break;

		ArmyCreature & slot = army[best.slot];
		const ArmyCreature bought = Values::creature(best.offer.creature, best.count);
		if(slot.id == bought.id)
			slot.count += bought.count;
		else
			slot = bought;
		if(!best.offer.free)
		{
			const ResourceSet unit = best.offer.creature.toCreature()->getFullRecruitCost();
			for(int r = 0; r < 7; ++r)
			{
				funds[GameResID(r)] -= unit[GameResID(r)] * best.count;
				result.spent[GameResID(r)] += unit[GameResID(r)] * best.count;
			}
		}
		offers[bestOffer].count -= best.count;
		result.value += best.value;
		result.purchases.push_back(best);
	}
	return result;
}

}
