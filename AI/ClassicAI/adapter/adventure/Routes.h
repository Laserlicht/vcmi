/*
 * Routes.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "AiState.h"

#include <functional>

class CPathfinderHelper;
class CSpell;
struct PathfinderOptions;

namespace classicai
{

/// How the hero gets from the previous tile of a route to the next one
enum class StepKind
{
	WALK,
	TELEPORT, ///< through a monolith, gate or whirlpool
	TOWN_PORTAL,
	CASTLE_GATE,
	DIMENSION_DOOR,
	FLY, ///< needs the Fly spell
	WATER_WALK,
	BUILD_BOAT,
	SUMMON_BOAT
};

struct RouteNode
{
	bool reached = false;
	bool holds = false; ///< the hero cannot go on from here
	bool boat = false;
	bool transit = false; ///< crossing by spell, the hero cannot stop on this tile
	bool flying = false;
	bool waterWalking = false;
	StepKind step = StepKind::WALK;
	int realCost = 0;
	int adjustedCost = 0; ///< real cost plus surcharges, the price of a destination
	int movement = 0; ///< left for the current day
	int barrier = 0; ///< losses to guards on the way, not positive
	int danger = 0;
	int key = 0;
	int previous = -1; ///< node index
	int source = -1; ///< object or town that a step needs: teleport, shipyard, town
	ObjectInstanceID paidGuard;
};

struct RouteRequest
{
	const CGHeroInstance * hero = nullptr;
	int3 start;
	int limit = 32000; ///< maximal real cost
	int movement = 0; ///< left today
	int dayMovement = 0;
	bool inBoat = false;
	bool spells = true;
	bool firstDayOnly = false; ///< do not go on after today's movement
	bool enemy = false; ///< search from the view of an enemy: no fog, guards only block
	bool ignoreGuards = false; ///< friendly reach and the surroundings of prizes
	bool noTeleports = false;
	int window = -1; ///< at most this many tiles away in each direction
	int3 removed{-1, -1, -1}; ///< an object to treat as not present
	/// Value of fighting the object, used as barrier if negative
	std::function<int(const CGObjectInstance *)> guardValue;
	/// Danger of standing on a tile
	const std::vector<int> * danger = nullptr;
};

/// Best-first search over the adventure map (specification 10.2), with the movement rules of the game
class Routes
{
public:
	Routes(AiState & state, const RouteRequest & request);

	const RouteNode & node(const int3 & tile) const; ///< the better of the two layers the hero can stop in
	bool reached(const int3 & tile) const { return node(tile).reached; }
	/// Tiles in the order of their first discovery
	const std::vector<int3> & discovered() const { return order; }
	/// Nodes from the start to the tile, without the start
	std::vector<std::pair<int3, RouteNode>> route(const int3 & tile) const;
	bool limitReached() const { return hitLimit; }

	int indexOf(const int3 & tile) const;

private:
	static constexpr int QUEUE = 500;

	AiState & state;
	RouteRequest request;
	int3 size;
	static constexpr int LAYERS = 3; ///< on land, in a boat, in transit
	std::vector<RouteNode> nodes;
	std::vector<int3> order;
	std::set<std::tuple<int, int, int>> queue; ///< negated key, adjusted cost, node
	bool hitLimit = false;
	const CSpell * fly = nullptr; ///< castable now
	const CSpell * walkOnWater = nullptr;
	bool wings = false;
	bool boots = false;

	std::unique_ptr<CPathfinderHelper> helper;
	std::unique_ptr<PathfinderOptions> options;

	int3 tileOf(int node) const;
	void findSpells();
	void run();
	void expand(int from);
	void offer(int from, const int3 & to, bool boat, StepKind step, int cost, int surcharge, int barrier, bool newDay, bool holds, int source, ObjectInstanceID paid);
	void walk(int from);
	/// Steps that need Fly or Water Walk: over obstacles and water, and on from there
	void spellSteps(int from);
	void offerStep(int from, const int3 & to, RouteNode next, int cost, int surcharge);
	void insert(int index, RouteNode next, const int3 & to);
	void teleports(int from);
	void travelSpells(int from);
	int stepCost(const int3 & from, const int3 & to, bool boat, int movement) const;
	bool explored(const int3 & tile) const;
	bool ownsTown() const;

public:
	~Routes();
};

}
