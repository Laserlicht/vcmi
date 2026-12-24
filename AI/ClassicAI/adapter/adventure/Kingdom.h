/*
 * Kingdom.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "Equipment.h"
#include "Objects.h"
#include "Routes.h"

#include <functional>

class CBuilding;
class CGDwelling;

namespace classicai
{

/// Towns, economy and hiring (chapters 7.5 to 9)
class Kingdom
{
public:
	/// `afterAction` waits until the game has settled after a request
	Kingdom(AiState & state, Values & values, Objects & objects, std::function<void()> afterAction)
		: state(state), values(values), objects(objects), afterAction(std::move(afterAction)), equipment(state, values, this->afterAction)
	{}

	Resources dailyIncome() const;
	static Resources incomeOf(const PlayerState & player);
	/// What the open building projects and creature pools of the player ask for (specification 8.1)
	Resources demandOf(const PlayerState & player, int & couldTrade) const;
	void updatePrices();
	void updateReserve();
	void lowerReserve();
	void updateAverageArtifact();
	void assessThreats(bool firstPass);

	/// Equips again after the artifacts of the hero changed
	void equip(const CGHeroInstance & hero);
	/// Keeps the artifacts as they are until they change again
	void leaveEquipment(const CGHeroInstance & hero);
	Equipment & artifacts() { return equipment; }
	void study(const CGTownInstance & town, const CGHeroInstance & hero);
	void visitTown(const CGHeroInstance & hero, const CGTownInstance & town);
	void buyBuildings();
	void hireHero();
	void sendGifts();

	/// Trades spare resources for `units` of the cost; returns whether the town used up its build for today
	bool tradeFor(const Resources & cost, int units, bool dryRun = false);
	/// Sells spare resources for the creatures of the dwelling
	void tradeForRecruits(const CGDwelling & dwelling);
	void recruitAt(const CGDwelling & dwelling, const CArmedInstance & destination, const CGHeroInstance * hero, int morale, bool trade);
	void exchangeArmies(const CGHeroInstance & hero, const CArmedInstance & neighbour, int skillLead);
	void perform(const CArmedInstance & army, const CArmedInstance & neighbour, const std::vector<ArmyMove> & moves);
	void arrange(const CArmedInstance & army, const CGHeroInstance * hero);

private:
	AiState & state;
	Values & values;
	Objects & objects;
	std::function<void()> afterAction;
	Equipment equipment;

	int marketCount(bool possible) const;
	std::vector<const CGTownInstance *> buildableMarkets() const;
	bool canAfford(const Resources & cost) const;
	Resources stock() const;
	bool build(const CGTownInstance & town, BuildingID building);
	void payAndBuild(const CGTownInstance & town, BuildingID building);
	void upgradeTroops(const CGTownInstance & town, const CGHeroInstance & hero);
	void mageGuild(const CGTownInstance & town, const CGHeroInstance & hero);
	void buySpecials(const CGTownInstance & town, const CGHeroInstance & hero);
	void buyArtifacts(const CGTownInstance & town, const CGHeroInstance & hero);
	void buyWarMachines(const CGTownInstance & town, const CGHeroInstance & hero);
	void recruitInTown(const CGTownInstance & town, const CGHeroInstance * hero);
	long long buildingValue(const CGTownInstance & town, const CBuilding & building, Resources & extra, const std::set<CreatureID> & prohibited) const;
	std::set<CreatureID> prohibitedCreatures() const;
	long long expedition(const CGTownInstance & town, const CGHeroInstance & candidate, const Resources & funds);
};

Resources toResources(const ResourceSet & set);

}
