/*
 * Army.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "Army.h"

#include <algorithm>

namespace classicai
{

namespace
{
constexpr int MIXING_THRESHOLD = 10;
constexpr int MOBILITY_BONUS = 500;
constexpr int PROTECTED_SHOOTERS = 3;
constexpr int SKILL_SCALE = 40;

int factionOf(const ArmyCreature & creature, const ArmyContext & context)
{
	const auto & allied = context.alliedFactions;
	if(std::find(allied.begin(), allied.end(), creature.faction) != allied.end())
		return allied.front();
	return creature.faction;
}

long long worth(const ArmyCreature & creature)
{
	return creature.id < 0 ? 0 : static_cast<long long>(creature.count) * creature.aiValue;
}

/// Weakest stack that may be given up
int weakest(const ArmySlots & army, const ArmyContext & context, bool shooter, bool soleOnly)
{
	const auto shooters = std::count_if(army.begin(), army.end(), [](const ArmyCreature & s) { return s.id >= 0 && s.shooter; });
	int result = -1;
	for(int i = 0; i < 7; ++i)
	{
		const ArmyCreature & s = army[i];
		if(s.id < 0)
			continue;
		if(shooter && shooters > PROTECTED_SHOOTERS && !s.shooter)
			continue;
		if(!shooter && shooters == 1 && s.shooter)
			continue;
		if(soleOnly)
		{
			const auto same = std::count_if(army.begin(), army.end(), [&](const ArmyCreature & other)
			{
				return other.id >= 0 && factionOf(other, context) == factionOf(s, context);
			});
			if(same != 1)
				continue;
		}
		if(result < 0 || worth(s) < worth(army[result]))
			result = i;
	}
	return result;
}

int freeSlot(const ArmySlots & army)
{
	for(int i = 0; i < 7; ++i)
		if(army[i].id < 0)
			return i;
	return -1;
}

int slotOf(const ArmySlots & army, int creature)
{
	for(int i = 0; i < 7; ++i)
		if(army[i].id == creature)
			return i;
	return -1;
}
}

long long troopWorth(const ArmySlots & army)
{
	long long result = 0;
	for(const auto & s : army)
		result += worth(s);
	return result;
}

int stackCount(const ArmySlots & army)
{
	return static_cast<int>(std::count_if(army.begin(), army.end(), [](const ArmyCreature & s) { return s.id >= 0; }));
}

int troopMorale(const ArmySlots & army, const ArmyContext & context)
{
	std::vector<int> factions;
	bool undead = false;
	for(const auto & s : army)
	{
		if(s.id < 0)
			continue;
		undead = undead || s.undead;
		const int faction = factionOf(s, context);
		if(std::find(factions.begin(), factions.end(), faction) == factions.end())
			factions.push_back(faction);
	}
	if(factions.empty())
		return 0;
	int morale = factions.size() == 1 ? 1 : 2 - static_cast<int>(factions.size());
	if(undead && factions.size() > 1)
		--morale;
	return morale;
}

AddValue addValue(const ArmySlots & army, const ArmyCreature & creature, const ArmyContext & context, bool mustReplace)
{
	long long v = static_cast<long long>(creature.count) * creature.aiValue;
	bool mixing = false;

	const bool empty = stackCount(army) == 0;
	const bool sameFaction = std::any_of(army.begin(), army.end(), [&](const ArmyCreature & s)
	{
		return s.id >= 0 && factionOf(s, context) == factionOf(creature, context);
	});
	if(!empty && !sameFaction)
	{
		const int needed = creature.necropolis ? 2 : 1;
		if(troopMorale(army, context) + context.heroMorale < needed)
		{
			long long affected = creature.feelsMorale ? v : 0;
			for(const auto & s : army)
				if(s.id >= 0 && s.feelsMorale)
					affected += worth(s);
			mixing = affected >= MIXING_THRESHOLD * v;
		}
	}

	if(!context.landMovement.empty())
	{
		const int fastest = static_cast<int>(context.landMovement.size()) - 1;
		int slow = fastest;
		for(const auto & s : army)
			if(s.id >= 0)
				slow = std::min(slow, s.speed);
		slow = std::max(0, slow);
		if(creature.speed < slow && context.landMovement[slow] > 0)
		{
			const long long total = troopWorth(army) + MOBILITY_BONUS;
			const double ratio = static_cast<double>(context.landMovement[std::max(0, creature.speed)]) / context.landMovement[slow];
			v += static_cast<long long>(static_cast<double>(total) * ratio - static_cast<double>(total));
		}
	}

	const auto result = [](int slot, long long value)
	{
		return AddValue{slot, static_cast<int>(std::clamp<long long>(value, -2000000000, 2000000000))};
	};

	const int same = slotOf(army, creature.id);
	if(same >= 0)
		return mustReplace ? result(-1, -1) : result(same, v);
	if(!mixing && !mustReplace && (stackCount(army) < 6 || !context.hasNeighbour) && freeSlot(army) >= 0)
		return result(freeSlot(army), v);

	const int slot = weakest(army, context, creature.shooter, mixing);
	if(slot < 0)
		return result(-1, 0);
	return result(slot, v - worth(army[slot]));
}

void prepareArmy(ArmySlots & army, ArmySlots & neighbour, const ArmyContext & context, std::vector<ArmyMove> & moves)
{
	for(int i = 0; i < 7; ++i)
		for(int j = i + 1; j < 7; ++j)
			if(army[i].id >= 0 && army[j].id == army[i].id)
			{
				moves.push_back({false, j, army[j].count, false, i});
				army[i].count += army[j].count;
				army[j] = ArmyCreature{};
			}

	if(!context.hasNeighbour)
		return;
	for(int i = 0; i < 7; ++i)
	{
		const int slot = slotOf(neighbour, army[i].id);
		const int target = slot >= 0 ? slot : freeSlot(neighbour);
		if(army[i].id < 0 || stackCount(army) <= 1 || target < 0)
			continue;
		const ArmyCreature stack = army[i];
		ArmySlots rest = army;
		rest[i] = ArmyCreature{};
		if(addValue(rest, stack, context, false).value > 0)
			continue;
		moves.push_back({false, i, stack.count, true, target});
		if(neighbour[target].id < 0)
			neighbour[target] = stack;
		else
			neighbour[target].count += stack.count;
		army = rest;
	}
}

SwapResult swapTroops(ArmySlots & army, ArmySlots & neighbour, const ArmyContext & context, int skillGain)
{
	SwapResult result;
	const long long before = troopWorth(army);
	prepareArmy(army, neighbour, context, result.moves);

	// the guard bounds the rounds in case two armies keep trading the same value
	for(int round = 0; round < 64 && skillGain > 0; ++round)
	{
		long long best = 0;
		int bestSource = -1;
		int bestSlot = -1;
		int bestCount = 0;
		for(int i = 0; i < 7; ++i)
		{
			const ArmyCreature & offered = neighbour[i];
			if(offered.id < 0)
				continue;
			const bool others = stackCount(neighbour) > 1;
			AddValue choice = addValue(army, offered, context, !others);
			int count = offered.count;
			if(!others && offered.count > 1)
			{
				ArmyCreature partial = offered;
				--partial.count;
				const AddValue alternative = addValue(army, partial, context, false);
				if(alternative.value > choice.value)
				{
					choice = alternative;
					count = partial.count;
				}
			}
			const long long value = static_cast<long long>(choice.value) * skillGain / SKILL_SCALE;
			if(choice.slot >= 0 && value > best)
			{
				best = value;
				bestSource = i;
				bestSlot = choice.slot;
				bestCount = count;
			}
		}
		if(bestSource < 0)
			break;

		ArmyCreature taken = neighbour[bestSource];
		taken.count = bestCount;
		const ArmyCreature displaced = army[bestSlot].id == taken.id ? ArmyCreature{} : army[bestSlot];

		neighbour[bestSource].count -= bestCount;
		if(neighbour[bestSource].count <= 0)
			neighbour[bestSource] = ArmyCreature{};

		if(displaced.id >= 0)
		{
			// the displaced stack merges or takes a free slot of the neighbour, else replaces its weakest one
			int target = slotOf(neighbour, displaced.id);
			if(target < 0)
				target = freeSlot(neighbour);
			if(target < 0)
			{
				const int weak = weakest(neighbour, context, displaced.shooter, false);
				if(weak >= 0 && worth(neighbour[weak]) < worth(displaced))
					target = weak;
			}
			const bool lost = target < 0 || (neighbour[target].id >= 0 && neighbour[target].id != displaced.id);
			// a stack that has nowhere to go stays, and the exchange is not made
			if(lost)
			{
				if(neighbour[bestSource].id < 0)
					neighbour[bestSource] = taken;
				else
					neighbour[bestSource].count += bestCount;
				break;
			}
			result.moves.push_back({false, bestSlot, displaced.count, true, target});
			if(neighbour[target].id < 0)
				neighbour[target] = displaced;
			else
				neighbour[target].count += displaced.count;
			army[bestSlot] = ArmyCreature{};
		}

		result.moves.push_back({true, bestSource, bestCount, false, bestSlot});
		if(army[bestSlot].id == taken.id)
			army[bestSlot].count += bestCount;
		else
			army[bestSlot] = taken;
		result.value += best;
	}
	result.growth = troopWorth(army) - before;
	return result;
}

}
