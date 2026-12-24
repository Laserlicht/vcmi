/*
 * Recruiting.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "Values.h"

#include "../../../../lib/ResourceSet.h"

namespace classicai
{

/// Creatures that can be had from one source
struct Offer
{
	CreatureID creature;
	int count = 0;
	bool free = false;
	int level = -1; ///< dwelling slot
};

struct Purchase
{
	Offer offer;
	int count = 0;
	int slot = -1;
	int value = 0;
};

struct Recruitment
{
	std::vector<Purchase> purchases;
	int value = 0;
	ResourceSet spent;
};

/// Buys the best offer until none has a value (specification 9.3), on copies of army and money
Recruitment planRecruitment(const Values & values, const CGHeroInstance * hero, ArmySlots army, std::vector<Offer> offers,
	ResourceSet funds, bool subtractCost, bool hasNeighbour);

}
