/*
 * Routes.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "Routes.h"

#include "../../core/kingdom/Targeting.h"

#include "../../../../lib/CPlayerState.h"
#include "../../../../lib/GameLibrary.h"
#include "../../../../lib/RoadHandler.h"
#include "../../../../lib/entities/building/CBuilding.h"
#include "../../../../lib/entities/faction/CTown.h"
#include "../../../../lib/TerrainHandler.h"
#include "../../../../lib/callback/CCallback.h"
#include "../../../../lib/gameState/CGameState.h"
#include "../../../../lib/mapObjects/CGHeroInstance.h"
#include "../../../../lib/mapObjects/CGTownInstance.h"
#include "../../../../lib/mapObjects/MiscObjects.h"
#include "../../../../lib/mapping/TerrainTile.h"
#include "../../../../lib/pathfinder/CPathfinder.h"
#include "../../../../lib/pathfinder/PathfinderOptions.h"
#include "../../../../lib/spells/CSpell.h"
#include "../../../../lib/spells/ISpellMechanics.h"
#include "../../../../lib/spells/adventure/DimensionDoorEffect.h"
#include "../../../../lib/spells/adventure/TownPortalEffect.h"

namespace classicai
{

namespace
{
constexpr int SPELL_SURCHARGE = 500;
constexpr int PORTAL_SURCHARGE = 200;
constexpr int TILE_SURCHARGE = 50;
constexpr int DOOR_TILE_SURCHARGE = 100;
constexpr int TELEPORT_SURCHARGE = 100;
constexpr int WHIRLPOOL_SURCHARGE = 16;
constexpr int START_TELEPORT_SURCHARGE = 50;
constexpr int MANA_RESERVE = 20;
constexpr int DOOR_COLUMNS = 9;
constexpr int DOOR_ROWS = 8;

/// The topmost object on a tile that a hero can visit, the hero who searches left out
const CGObjectInstance * objectAt(const CGameState & game, const int3 & tile, const CGHeroInstance * self)
{
	const TerrainTile * data = game.getTile(tile);
	if(!data)
		return nullptr;
	for(auto it = data->visitableObjects.rbegin(); it != data->visitableObjects.rend(); ++it)
	{
		const CGObjectInstance * object = game.getObjInstance(*it);
		if(object && object != self)
			return object;
	}
	return nullptr;
}
}

Routes::Routes(AiState & state, const RouteRequest & searchRequest)
	: state(state)
	, request(searchRequest)
	, size(state.cb->getMapSize())
	, nodes(static_cast<size_t>(size.x) * size.y * size.z * LAYERS)
{
	options = std::make_unique<PathfinderOptions>(state.game());
	helper = std::make_unique<CPathfinderHelper>(state.game(), request.hero, *options);
	helper->updateTurnInfo(0);
	findSpells();
	run();
}

Routes::~Routes() = default;

int Routes::indexOf(const int3 & tile) const
{
	return ((tile.z * size.y + tile.y) * size.x + tile.x) * LAYERS;
}

int3 Routes::tileOf(int node) const
{
	const int flat = node / LAYERS;
	return int3(flat % size.x, flat / size.x % size.y, flat / size.x / size.y);
}

const RouteNode & Routes::node(const int3 & tile) const
{
	static const RouteNode none;
	if(!state.cb->isInTheMap(tile))
		return none;
	const int index = indexOf(tile);
	const RouteNode & land = nodes[index];
	const RouteNode & sea = nodes[index + 1];
	if(!land.reached)
		return sea;
	if(!sea.reached)
		return land;
	return std::make_pair(sea.key, -sea.adjustedCost) > std::make_pair(land.key, -land.adjustedCost) ? sea : land;
}

std::vector<std::pair<int3, RouteNode>> Routes::route(const int3 & tile) const
{
	std::vector<std::pair<int3, RouteNode>> result;
	if(!reached(tile))
		return result;

	const RouteNode * current = &node(tile);
	int index = static_cast<int>(current - nodes.data());
	std::set<int> seen;
	while(index >= 0 && nodes[index].previous >= 0 && seen.insert(index).second)
	{
		result.emplace_back(tileOf(index), nodes[index]);
		index = nodes[index].previous;
	}
	std::reverse(result.begin(), result.end());
	return result;
}

bool Routes::explored(const int3 & tile) const
{
	return state.cb->isVisible(tile);
}

bool Routes::ownsTown() const
{
	return !state.self().getTowns().empty();
}

int Routes::stepCost(const int3 & from, const int3 & to, bool boat, int movement) const
{
	return helper->getMovementCost(from, to, boat ? EPathfindingLayer::SAIL : EPathfindingLayer::LAND, movement, false);
}

void Routes::offer(int from, const int3 & to, bool boat, StepKind step, int cost, int surcharge, int barrier, bool newDay, bool holds, int source, ObjectInstanceID paid)
{
	const RouteNode & origin = nodes[from];
	RouteNode next;
	next.reached = true;
	next.boat = boat;
	next.step = step;
	next.holds = holds;
	next.source = source;
	next.paidGuard = paid;
	next.previous = from;
	next.realCost = origin.realCost + cost;
	next.adjustedCost = origin.adjustedCost + cost + surcharge;
	next.barrier = std::max(LETHAL_DANGER, origin.barrier + barrier);

	// a step that costs more than what is left starts a new day, the rest is lost
	next.movement = newDay ? request.dayMovement - cost : origin.movement - cost;
	next.movement = std::max(0, next.movement);
	next.flying = origin.flying && !newDay;
	next.waterWalking = origin.waterWalking && !newDay;
	insert(indexOf(to) + (boat ? 1 : 0), next, to);
}

void Routes::insert(int index, RouteNode next, const int3 & to)
{
	const RouteNode & origin = nodes[next.previous];
	const int tileDanger = request.danger ? (*request.danger)[indexOf(to) / LAYERS] : 0;
	if(next.realCost > request.movement)
	{
		next.danger = std::min(origin.danger, tileDanger);
		if(next.danger <= LETHAL_CUTOFF)
			return;
	}
	else
		next.danger = tileDanger;
	next.key = next.barrier + (next.realCost > request.movement ? next.danger : 0);

	RouteNode & present = nodes[index];
	const bool improves = !present.reached || next.key > present.key || (next.key == present.key && next.adjustedCost < present.adjustedCost);
	if(!improves)
		return;
	if(next.realCost > request.limit)
	{
		hitLimit = true;
		if(!present.reached || next.key <= present.key)
			return;
	}

	const int base = indexOf(to);
	if(present.reached)
		queue.erase({-present.key, present.adjustedCost, index});
	else if(!next.transit && !nodes[base].reached && !nodes[base + 1].reached)
		order.push_back(to);
	present = next;

	// the original drops the entry due next when its queue is full
	if(static_cast<int>(queue.size()) >= QUEUE)
		queue.erase(queue.begin());
	queue.insert({-next.key, next.adjustedCost, index});
}

void Routes::walk(int from)
{
	const CGameState & game = state.game();
	const RouteNode origin = nodes[from];
	const int3 source = tileOf(from);
	const TerrainTile * sourceTile = game.getTile(source);
	const bool townOwner = ownsTown();

	NeighbourTilesVector neighbours;
	helper->getNeighbours(*sourceTile, source, neighbours, true);

	for(const int3 & to : neighbours)
	{
		if(request.window >= 0 && (std::abs(to.x - request.start.x) > request.window || std::abs(to.y - request.start.y) > request.window))
			continue;
		const TerrainTile * tile = game.getTile(to);
		if(!tile || !helper->canMoveBetween(source, to))
			continue;
		if(!request.enemy && townOwner && !explored(to) && !explored(source))
			continue;

		const CGObjectInstance * object = to == request.removed ? nullptr : objectAt(game, to, request.hero);
		bool boat = origin.boat;
		bool holds = false;
		bool embarks = false;
		bool disembarks = false;
		int barrier = 0;
		ObjectInstanceID paid = origin.paidGuard;

		if(object && object->ID == Obj::BOAT)
		{
			// enemy heroes are assumed not to board boats
			if(origin.boat || request.enemy)
				continue;
			embarks = true;
			boat = true;
		}
		else if(tile->isWater() != origin.boat)
		{
			if(origin.boat)
			{
				if(tile->blocked() || !tile->entrableTerrain())
					continue;
				disembarks = true;
				boat = false;
			}
			else if(!object)
				continue; // water without a boat: see travel spells and ship yards
		}
		if(tile->blocked() && !tile->visitable())
			continue;
		if(!tile->entrableTerrain())
			continue;

		if(object && object->ID != Obj::BOAT)
		{
			const bool fights = object->ID == Obj::MONSTER
				|| ((object->ID == Obj::HERO || object->ID == Obj::GARRISON || object->ID == Obj::GARRISON2)
					&& state.cb->getPlayerRelations(state.player, object->getOwner()) == PlayerRelations::ENEMIES);
			if(fights)
			{
				holds = true;
				if(!request.ignoreGuards && !request.enemy && request.guardValue && paid != object->id)
				{
					const int value = request.guardValue(object);
					if(value <= LETHAL_CUTOFF)
						barrier = LETHAL_DANGER;
					else
						barrier = std::min(0, value);
					paid = object->id;
				}
				if(request.enemy && object->getOwner() != state.player && object->ID != Obj::MONSTER)
					continue;
			}
			else if(object->ID == Obj::HERO || object->isBlockedVisitable())
				holds = true;
			else if((object->ID == Obj::BORDERGUARD || object->ID == Obj::BORDER_GATE || object->ID == Obj::QUEST_GUARD)
				&& !object->passableFor(request.hero))
				holds = true;
			else if(request.noTeleports && (object->ID == Obj::TOWN || dynamic_cast<const CGTeleport *>(object)))
				holds = true;
		}

		// guards of the neighbouring monsters
		const int3 guard = game.guardingCreaturePosition(to);
		if(guard.isValid() && guard != to && guard != request.removed && !request.ignoreGuards)
		{
			// an enemy may go on, but only onto the monster: see the check below
			if(!request.enemy)
			{
				const CGObjectInstance * monster = objectAt(game, guard, request.hero);
				if(monster && paid != monster->id && request.guardValue)
				{
					const int value = request.guardValue(monster);
					if(value <= LETHAL_CUTOFF)
						continue;
					barrier += std::min(0, value);
					paid = monster->id;
				}
			}
		}
		const int3 guardHere = game.guardingCreaturePosition(source);
		if((request.enemy || request.ignoreGuards) && guardHere.isValid() && source != request.start && guardHere != source && to != guardHere)
			continue;

		int cost = stepCost(source, to, origin.boat, origin.movement);
		bool newDay = false;
		if(cost > origin.movement)
		{
			if(request.firstDayOnly || request.dayMovement <= 0)
				continue;
			newDay = true;
			cost = std::min(stepCost(source, to, origin.boat, request.dayMovement), request.dayMovement);
		}

		if(embarks || disembarks)
		{
			// boarding and landing take what is left of the day
			const int left = newDay ? request.dayMovement : origin.movement;
			const int after = helper->movementPointsAfterEmbark(left, cost,
				embarks ? EPathfindingLayer::LAND : EPathfindingLayer::SAIL, embarks ? EPathfindingLayer::SAIL : EPathfindingLayer::LAND);
			offer(from, to, boat, StepKind::WALK, std::max(cost, left - after), 0, barrier, newDay, holds, -1, paid);
			continue;
		}
		offer(from, to, boat, StepKind::WALK, cost, 0, barrier, newDay, holds, -1, paid);
	}
}

void Routes::teleports(int from)
{
	const CGameState & game = state.game();
	const RouteNode origin = nodes[from];
	const int3 source = tileOf(from);
	const int3 watched = game.guardingCreaturePosition(source);
	if(request.enemy && watched.isValid() && watched != source && source != request.start)
		return;
	const CGObjectInstance * object = objectAt(game, source, request.hero);
	if(!object || origin.step == StepKind::TELEPORT)
		return;

	if(const auto * teleport = dynamic_cast<const CGTeleport *>(object))
	{
		if(!teleport->isEntrance())
			return;
		const auto exits = state.cb->getTeleportChannelExits(teleport->channel, state.player);
		const int count = static_cast<int>(exits.size()) + (object->ID == Obj::MONOLITH_ONE_WAY_ENTRANCE ? 1 : 0);
		const bool whirlpool = object->ID == Obj::WHIRLPOOL;
		const bool first = origin.previous < 0;
		int number = 0;

		// which exit is taken is left to chance, so the worst guard of all of them counts
		int exitGuard = 0;
		ObjectInstanceID paid = origin.paidGuard;
		if((whirlpool || object->ID == Obj::MONOLITH_ONE_WAY_ENTRANCE) && !request.enemy && !request.ignoreGuards && request.guardValue)
			for(const ObjectInstanceID & id : exits)
			{
				const CGObjectInstance * exit = game.getObjInstance(id);
				if(!exit || id == object->id)
					continue;
				const int3 guard = game.guardingCreaturePosition(exit->visitablePos());
				const CGObjectInstance * monster = guard.isValid() ? objectAt(game, guard, request.hero) : nullptr;
				if(!monster || monster->id == origin.paidGuard)
					continue;
				const int value = request.guardValue(monster);
				if(value <= LETHAL_CUTOFF)
					return;
				if(value < exitGuard)
				{
					exitGuard = value;
					paid = monster->id;
				}
			}
		for(const ObjectInstanceID & id : exits)
		{
			const CGObjectInstance * exit = game.getObjInstance(id);
			if(!exit || id == object->id)
				continue;
			const int3 to = exit->visitablePos();
			const CGObjectInstance * occupant = objectAt(game, to, request.hero);
			if(occupant && occupant != exit)
				continue;
			const int surcharge = (whirlpool ? WHIRLPOOL_SURCHARGE : TELEPORT_SURCHARGE) * std::max(0, count - 1)
				+ (first ? START_TELEPORT_SURCHARGE : 0);
			const int barrier = whirlpool ? -500 * ++number : 0;
			offer(from, to, origin.boat, StepKind::TELEPORT, 0, object->ID == Obj::SUBTERRANEAN_GATE ? 0 : surcharge, barrier + exitGuard, false, false, object->id.getNum(), paid);
		}
	}

	// gates between Inferno towns, missing ones are built on the way if they can be paid
	if(const auto * town = dynamic_cast<const CGTownInstance *>(object))
	{
		if(town->getOwner() != state.player)
			return;
		const auto missing = [this](const CGTownInstance & gate) -> const CBuilding *
		{
			for(const auto & [id, building] : gate.getTown()->buildings)
				if(building->subId == BuildingSubID::CASTLE_GATE)
					return gate.hasBuilt(id) || !request.spells || state.cb->canBuildStructure(&gate, id) != EBuildingState::ALLOWED ? nullptr : building.get();
			return nullptr;
		};
		const CBuilding * here = missing(*town);
		if(!town->hasBuilt(BuildingSubID::CASTLE_GATE) && !here)
			return;
		for(const CGTownInstance * other : state.self().getTowns())
		{
			if(other == town || other->getVisitingHero())
				continue;
			const CBuilding * there = missing(*other);
			if(!other->hasBuilt(BuildingSubID::CASTLE_GATE) && !there)
				continue;
			ResourceSet price;
			for(const CBuilding * building : {here, there})
				if(building)
					price += building->resources;
			if(!state.self().resources.canAfford(price))
				continue;
			int value = 0;
			for(int r = 0; r < 7; ++r)
				value += static_cast<int>(price[GameResID(r)] * state.prices.price[r]);
			offer(from, other->visitablePos(), false, StepKind::CASTLE_GATE, 0, 0, -value, false, false, other->id.getNum(), origin.paidGuard);
		}
	}
}

void Routes::offerStep(int from, const int3 & to, RouteNode next, int cost, int surcharge)
{
	const RouteNode & origin = nodes[from];
	// no new day begins while the hero is over an obstacle
	if(cost > origin.movement)
		return;
	next.reached = true;
	next.previous = from;
	next.realCost = origin.realCost + cost;
	next.adjustedCost = origin.adjustedCost + cost + surcharge;
	next.barrier = origin.barrier;
	next.movement = origin.movement - cost;
	next.paidGuard = origin.paidGuard;
	insert(indexOf(to) + (next.transit ? 2 : 0), next, to);
}

void Routes::findSpells()
{
	const CGHeroInstance * hero = request.hero;
	// over water the higher mastery wins, Water Walk on ties
	if(hero->hasSpellbook())
		for(const SpellID & id : hero->getSpellsInSpellbook())
		{
			const CSpell * spell = id.toSpell();
			const TravelSpell kind = travelSpell(*spell);
			if((kind != TravelSpell::FLY && kind != TravelSpell::WATER_WALK) || hero->mana < hero->getSpellCost(spell) + MANA_RESERVE
				|| !hero->canCastThisSpell(spell))
				continue;
			(kind == TravelSpell::FLY ? fly : walkOnWater) = spell;
		}
	wings = hero->hasBonusOfType(BonusType::FLYING_MOVEMENT);
	boots = hero->hasBonusOfType(BonusType::WATER_WALKING);
}

void Routes::spellSteps(int from)
{
	const CGameState & game = state.game();
	const RouteNode origin = nodes[from];
	const CGHeroInstance * hero = request.hero;
	if(origin.boat || (origin.holds && !origin.transit))
		return;

	if(!fly && !walkOnWater && !wings && !boots && !origin.transit)
		return;

	const int3 source = tileOf(from);
	for(int dy = -1; dy <= 1; ++dy)
		for(int dx = -1; dx <= 1; ++dx)
		{
			const int3 to = source + int3(dx, dy, 0);
			if((dx == 0 && dy == 0) || !state.cb->isInTheMap(to))
				continue;
			const TerrainTile * tile = game.getTile(to);
			if(!tile || tile->getTerrain()->isRock())
				continue;
			const bool water = tile->isWater();
			const bool standable = !water && !tile->blocked() && !tile->visitable() && tile->entrableTerrain();
			if(standable && !origin.transit)
				continue; // an ordinary step

			const bool mayFly = origin.flying || wings || (fly && !origin.waterWalking);
			const bool mayWalk = water && !tile->visitable() && (origin.waterWalking || boots || (walkOnWater && !origin.flying));
			if(!standable && !water && !mayFly)
				continue;
			if(water && !mayFly && !mayWalk)
				continue;

			bool useFly = mayFly;
			if(water && mayWalk && mayFly && !origin.flying)
				useFly = !boots && fly && walkOnWater && hero->getSpellSchoolLevel(fly) > hero->getSpellSchoolLevel(walkOnWater);
			if(origin.transit)
				useFly = origin.flying;
			if(origin.transit && !useFly && !water && !standable)
				continue;

			const CSpell * spell = useFly ? fly : walkOnWater;
			const int mastery = spell ? std::clamp<int>(hero->getSpellSchoolLevel(spell), 0, 3) : 3;
			static constexpr std::array<int, 4> COST = {140, 140, 120, 100};
			const int cost = dx != 0 && dy != 0 ? static_cast<int>(COST[mastery] * 1.41421) : COST[mastery];
			const bool active = useFly ? origin.flying || wings : origin.waterWalking || boots;

			RouteNode next;
			next.step = useFly ? StepKind::FLY : StepKind::WATER_WALK;
			next.flying = useFly;
			next.waterWalking = !useFly;
			next.source = spell ? spell->getId().getNum() : -1;
			const int surcharge = active ? 0 : SPELL_SURCHARGE;

			const CGObjectInstance * object = objectAt(game, to, hero);
			if(standable)
				offerStep(from, to, next, cost, surcharge);
			else
			{
				next.transit = true;
				offerStep(from, to, next, cost, surcharge);
				// a flyer may also stop on an object
				if(useFly && object && tile->visitable())
				{
					next.transit = false;
					next.holds = true;
					offerStep(from, to, next, cost, surcharge);
				}
			}
		}
}

void Routes::travelSpells(int from)
{
	const CGameState & game = state.game();
	const RouteNode origin = nodes[from];
	const int3 source = tileOf(from);
	const CGHeroInstance * hero = request.hero;
	if(origin.holds || origin.boat || !hero->hasSpellbook())
		return;

	for(const SpellID & id : hero->getSpellsInSpellbook())
	{
		const CSpell * spell = id.toSpell();
		const TravelSpell kind = travelSpell(*spell);
		if(kind == TravelSpell::NONE || hero->mana < hero->getSpellCost(spell) + MANA_RESERVE || !hero->canCastThisSpell(spell))
			continue;

		if(kind == TravelSpell::TOWN_PORTAL)
		{
			const auto * effect = spell->getAdventureMechanics().getEffectAs<TownPortalEffect>(hero);
			if(origin.previous >= 0 || !effect)
				continue;
			std::vector<const CGTownInstance *> towns = state.self().getTowns();
			if(towns.empty())
				continue;
			if(!effect->townSelectionAllowed())
			{
				const CGTownInstance * nearest = nullptr;
				for(const CGTownInstance * town : towns)
					if(town->visitablePos().z == source.z && (!nearest || source.dist2dSQ(town->visitablePos()) < source.dist2dSQ(nearest->visitablePos())))
						nearest = town;
				towns = {};
				if(nearest)
					towns.push_back(nearest);
			}
			for(const CGTownInstance * town : towns)
			{
				if(town->getVisitingHero())
					continue;
				const int3 to = town->visitablePos();
				int distance = std::abs(to.x - source.x) + std::abs(to.y - source.y);
				if(to.z != source.z)
					distance += (size.x + size.y) / 2;
				offer(from, to, false, StepKind::TOWN_PORTAL, effect->getMovementPointsRequired(), PORTAL_SURCHARGE + TILE_SURCHARGE * distance, 0, false, false,
					town->id.getNum(), origin.paidGuard);
			}
		}
		else if(kind == TravelSpell::DIMENSION_DOOR)
		{
			const auto * effect = spell->getAdventureMechanics().getEffectAs<DimensionDoorEffect>(hero);
			if(!effect)
				continue;
			const int cost = effect->getMovementPointsTaken();
			if(origin.movement < effect->getMovementPointsRequired())
				continue;
			for(int dy = -DOOR_ROWS; dy <= DOOR_ROWS; ++dy)
				for(int dx = -DOOR_COLUMNS; dx <= DOOR_COLUMNS; ++dx)
				{
					const int3 to = source + int3(dx, dy, 0);
					if((dx == 0 && dy == 0) || !state.cb->isInTheMap(to))
						continue;
					const TerrainTile * tile = game.getTile(to);
					if(!tile || tile->blocked() || tile->visitable() || tile->isWater() || !tile->entrableTerrain())
						continue;
					offer(from, to, false, StepKind::DIMENSION_DOOR, std::min(cost, origin.movement),
						SPELL_SURCHARGE + DOOR_TILE_SURCHARGE * std::max(std::abs(dx), std::abs(dy)), 0, false, false, id.getNum(), origin.paidGuard);
				}
		}
		else if(kind == TravelSpell::SUMMON_BOAT)
		{
			for(int dy = -1; dy <= 1; ++dy)
				for(int dx = -1; dx <= 1; ++dx)
				{
					const int3 to = source + int3(dx, dy, 0);
					if(!state.cb->isInTheMap(to))
						continue;
					const TerrainTile * tile = game.getTile(to);
					if(!tile || !tile->isWater() || tile->blocked() || tile->visitable())
						continue;
					offer(from, to, true, StepKind::SUMMON_BOAT, origin.movement, SPELL_SURCHARGE, 0, false, false, id.getNum(), origin.paidGuard);
				}
		}
	}

	// a boat can be built at a shipyard next to the tile
	for(int dy = -1; dy <= 1; ++dy)
		for(int dx = -1; dx <= 1; ++dx)
		{
			const int3 to = source + int3(dx, dy, 0);
			if(!state.cb->isInTheMap(to))
				continue;
			const TerrainTile * tile = game.getTile(to);
			if(!tile || !tile->isWater() || tile->blocked() || tile->visitable())
				continue;
			const auto build = [&](const CGObjectInstance * object)
			{
				const auto * shipyard = dynamic_cast<const IShipyard *>(object);
				if(!shipyard || shipyard->shipyardStatus() != IBoatGenerator::GOOD || shipyard->bestLocation() != to)
					return false;
				ResourceSet price;
				shipyard->getBoatCost(price);
				if(!state.self().resources.canAfford(price))
					return false;
				int value = 0;
				for(int r = 0; r < 7; ++r)
					value += static_cast<int>(price[GameResID(r)] * state.prices.price[r]);
				offer(from, to, true, StepKind::BUILD_BOAT, origin.movement, SPELL_SURCHARGE, -value, false, false, object->id.getNum(), origin.paidGuard);
				return true;
			};
			bool built = false;
			for(const CGTownInstance * town : state.self().getTowns())
				built = built || (town->hasBuilt(BuildingID::SHIPYARD) && build(town));
			for(const CGTownInstance * town : state.self().getTowns())
			{
				const auto dock = town->getTown()->buildings.find(BuildingID::SHIPYARD);
				if(built || town->hasBuilt(BuildingID::SHIPYARD) || dock == town->getTown()->buildings.end() || town->bestLocation() != to
					|| state.cb->canBuildStructure(town, BuildingID::SHIPYARD) != EBuildingState::ALLOWED)
					continue;
				// the dock and the boat have to be paid together
				ResourceSet price;
				town->getBoatCost(price);
				price += dock->second->resources;
				if(!state.self().resources.canAfford(price))
					continue;
				int value = 0;
				for(int r = 0; r < 7; ++r)
					value += static_cast<int>(price[GameResID(r)] * state.prices.price[r]);
				offer(from, to, true, StepKind::BUILD_BOAT, origin.movement, SPELL_SURCHARGE, -value, false, false, town->id.getNum(), origin.paidGuard);
				built = true;
			}
			for(const CGObjectInstance * owned : state.self().getOwnedObjects())
				if(!built && owned->ID == Obj::SHIPYARD)
					built = build(owned);
		}
}

void Routes::expand(int from)
{
	const RouteNode & origin = nodes[from];
	const bool start = origin.previous < 0;
	if(origin.transit)
	{
		spellSteps(from);
		return;
	}
	if(!start && origin.holds)
		return;
	walk(from);
	if(!request.noTeleports)
		teleports(from);
	if(request.spells && !request.enemy && !request.ignoreGuards)
	{
		spellSteps(from);
		travelSpells(from);
	}
}

void Routes::run()
{
	if(!state.cb->isInTheMap(request.start))
		return;
	const int index = indexOf(request.start) + (request.inBoat ? 1 : 0);
	RouteNode & start = nodes[index];
	start.reached = true;
	start.boat = request.inBoat;
	start.movement = request.movement;
	order.push_back(request.start);
	queue.insert({0, 0, index});

	while(!queue.empty())
	{
		const auto [key, cost, current] = *queue.begin();
		queue.erase(queue.begin());
		expand(current);
	}
}

}
