/*
 * Objects.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../../../../lib/mapObjects/army/CStackBasicDescriptor.h"

#include "Recruiting.h"

class CGObjectInstance;
class CRewardableObject;
class CGDwelling;

namespace Rewardable
{
struct Reward;
}

namespace classicai
{

/// What visiting a tile is worth to a hero right now (chapter 11); 0 means not interesting
class Objects
{
public:
	Objects(AiState & state, Values & values) : state(state), values(values) {}

	/// `cost` is the price of the destination; some objects lower it because they give movement back
	int visitWorth(const CGHeroInstance & hero, const CGObjectInstance & object, int & cost);
	/// Value of fighting what guards an object, used on the way past it
	int fightValue(const CGHeroInstance & hero, const CGObjectInstance & object);
	/// Value of seeing the area around a tile
	int revealValue(const int3 & centre, int radius) const;

	int foreignTownValue(const CGHeroInstance & hero, const CGTownInstance & town, int cost);
	int ownTownValue(const CGHeroInstance & hero, const CGTownInstance & town, int cost);
	long long swapValue(const CGHeroInstance & hero, const CCreatureSet & other, int skillLead) const;
	static std::vector<Offer> dwellingOffers(const CGDwelling & dwelling);

private:
	int countOf(MapObjectID type) const;
	int guardsValue(const CGHeroInstance & hero, const std::vector<CStackBasicDescriptor> & stacks) const;
	long long hillFortGain(const CGHeroInstance & hero) const;
	AiState & state;
	Values & values;

	bool hostile(PlayerColor owner) const;
	bool victory(int condition, const CGObjectInstance & object) const;
	double hostility(PlayerColor owner) const;
	int heroValue(const CGHeroInstance & hero, const CGHeroInstance & other, int cost);
	int rewardValue(const CGHeroInstance & hero, const Rewardable::Reward & reward, int & cost);
	int rewardableValue(const CGHeroInstance & hero, const CRewardableObject & object, int & cost);
	int movementRule(const CGHeroInstance & hero, int granted, int & cost) const;
	int averageResource(int numerator, int denominator) const;
};

}
