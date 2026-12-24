/*
 * Explorer.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "Kingdom.h"

#include "../../core/kingdom/Targeting.h"

namespace classicai
{

/// A place a hero could go to
struct Destination
{
	int3 tile;
	int value = 0; ///< collected prize
	int cost = 0; ///< adjusted cost, may be lowered by the object
	int realCost = 0;
	bool critical = false;
};

struct Choice
{
	bool some = false;
	int3 tile{-1, -1, -1};
	TargetCandidate candidate;
	int cost = 0; ///< as stored for the next decision
};

/// What the dialogs answer while a hero is on the way
struct TravelPlan
{
	int3 teleportExit{-1, -1, -1};
	ObjectInstanceID town; ///< destination of Town Portal
};

/// Danger, destinations, target choice and walking (chapter 10)
class Explorer
{
public:
	Explorer(AiState & state, Values & values, Objects & objects, Kingdom & kingdom, std::function<void()> afterAction)
		: state(state), values(values), objects(objects), kingdom(kingdom), afterAction(std::move(afterAction))
	{}

	TravelPlan plan;

	/// Lets the hero act once: town visit, choice of a target and the way there (specification 7.4)
	void moveOnce(const CGHeroInstance & hero, bool lastHero);
	void updateGrailGuess();
	int hutValue() const;

private:
	AiState & state;
	Values & values;
	Objects & objects;
	Kingdom & kingdom;
	std::function<void()> afterAction;

	std::vector<int> danger;
	/// loot of banks, wrecks, defeated heroes and a dug up Grail is not put on at once
	bool keepLoot = false;
	ObjectInstanceID dangerFor;
	std::map<std::pair<int, int3>, int> guardCache;

	int tileIndex(const int3 & tile) const;
	int visitedObelisks() const;
	const CGObjectInstance * objectAt(const int3 & tile, const CGHeroInstance * self) const;
	bool inPatrol(const CGHeroInstance & hero, const int3 & tile) const;
	int guardValue(const CGHeroInstance & hero, const CGObjectInstance & guard);

	void buildDanger(const CGHeroInstance & hero);
	RouteRequest request(const CGHeroInstance & hero, int limit, bool spells);
	std::vector<int> friendlyReach(const CGHeroInstance & hero, const Routes & routes) const;
	std::vector<Destination> destinations(const CGHeroInstance & hero, const Routes & routes, bool spells);
	std::vector<int> influence(const CGHeroInstance & hero, const std::vector<Destination> & prizes);
	Choice choose(const CGHeroInstance & hero, int limit, bool spells, const Choice & previous, bool & limitReached);
	void walk(const CGHeroInstance & hero, Choice choice, int limit);
	enum class DoorJump { NONE, CAST, STOP };
	/// Whether a Dimension Door shortens the way from here (specification 10.6)
	DoorJump doorJump(const CGHeroInstance & hero, const std::vector<std::pair<int3, RouteNode>> & way, size_t next, const int3 & target);
	bool step(const CGHeroInstance & hero, const int3 & tile, const RouteNode & node);
	void stayOrSleep(const CGHeroInstance & hero);
};

}
