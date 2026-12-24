/*
 * Army.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <array>
#include <vector>

namespace classicai
{

struct ArmyCreature
{
	int id = -1; ///< -1 marks an empty slot
	int count = 0;
	int aiValue = 0;
	int faction = -1;
	int speed = 0;
	bool shooter = false;
	bool undead = false; ///< lowers the morale of mixed armies
	bool feelsMorale = true;
	bool necropolis = false;
};

using ArmySlots = std::array<ArmyCreature, 7>;

struct ArmyContext
{
	int heroMorale = 0; ///< bonus of the hero without the effect of the army
	bool hasNeighbour = false; ///< a garrison or second army receives what is thrown out
	/// Daily movement by the speed of the slowest creature
	std::vector<int> landMovement;
	/// Factions merged by the Angelic Alliance
	std::vector<int> alliedFactions;
};

struct AddValue
{
	int slot = -1; ///< where the creatures would go
	int value = 0;
};

long long troopWorth(const ArmySlots & army);
int stackCount(const ArmySlots & army);
/// Morale of the army by its mix of factions alone
int troopMorale(const ArmySlots & army, const ArmyContext & context);

/// How much the army gains by taking the creatures
AddValue addValue(const ArmySlots & army, const ArmyCreature & creatures, const ArmyContext & context, bool mustReplace);

struct ArmyMove
{
	bool fromNeighbour = true; ///< the source is the neighbour army
	int source = 0;
	int count = 0;
	bool toNeighbour = false;
	int destination = 0;
};

struct SwapResult
{
	std::vector<ArmyMove> moves; ///< in the order they have to be done
	long long value = 0; ///< sum of the executed values
	long long growth = 0; ///< AI value gained by the army
};

/// Takes over troops of the neighbour; `skillGain` is the lead in primary skills of the own hero
SwapResult swapTroops(ArmySlots & army, ArmySlots & neighbour, const ArmyContext & context, int skillGain);

/// Merges equal stacks and hands what lowers the army value to the neighbour
void prepareArmy(ArmySlots & army, ArmySlots & neighbour, const ArmyContext & context, std::vector<ArmyMove> & moves);

}
