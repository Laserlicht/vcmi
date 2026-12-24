/*
 * Explorer.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "Explorer.h"

#include "../../../../lib/CPlayerState.h"
#include "../../../../lib/StartInfo.h"
#include "../../../../lib/GameLibrary.h"
#include "../../../../lib/callback/CCallback.h"
#include "../../../../lib/entities/artifact/CArtifact.h"
#include "../../../../lib/gameState/CGameState.h"
#include "../../../../lib/mapObjects/CGDwelling.h"
#include "../../../../lib/mapObjects/CGHeroInstance.h"
#include "../../../../lib/mapObjects/CGTownInstance.h"
#include "../../../../lib/mapObjects/MiscObjects.h"
#include "../../../../lib/mapping/CMap.h"
#include "../../../../lib/mapping/CMapHeader.h"
#include "../../../../lib/mapping/TerrainTile.h"
#include "../../../../lib/pathfinder/CGPathNode.h"
#include "../../../../lib/pathfinder/CPathfinder.h"
#include "../../../../lib/pathfinder/PathfinderOptions.h"

namespace classicai
{

namespace
{
constexpr int LETHAL = LETHAL_CUTOFF;
constexpr int ENEMY_EXTRA = 300;
constexpr int INFLUENCE_WINDOW = 5;
constexpr int INFLUENCE_LIMIT = 500;
constexpr int UNEXPLORED_VALUE = 100;
constexpr int EXPLORATION_VALUE = 100000;
constexpr int HUT_VALUE = 1000000;
constexpr int PATROL_COST = 200;
constexpr int NEAR_PERCENT = 21;
constexpr int ATTEMPTS = 5;
constexpr int LOOK_STEPS = 8;
constexpr int LOOK_MINIMUM = 350;

int saturate(long long value)
{
	return static_cast<int>(std::clamp<long long>(value, -2000000000, 2000000000));
}

/// Object types that a friend reserves by being nearer, the list of the original
bool singleUse(const CGObjectInstance * object)
{
	if(!object)
		return true;
	switch(object->ID.toEnum())
	{
	case Obj::CURSED_GROUND1:
	case Obj::CURSED_GROUND2:
	case Obj::ALTAR_OF_SACRIFICE:
	case Obj::ARENA:
	case Obj::ARTIFACT:
	case Obj::PANDORAS_BOX:
	case Obj::BLACK_MARKET:
	case Obj::BOAT:
	case Obj::BORDERGUARD:
	case Obj::KEYMASTER:
	case Obj::BUOY:
	case Obj::CAMPFIRE:
	case Obj::CARTOGRAPHER:
	case Obj::CLOVER_FIELD:
	case Obj::COVER_OF_DARKNESS:
	case Obj::CREATURE_BANK:
	case Obj::CREATURE_GENERATOR1:
	case Obj::CREATURE_GENERATOR2:
	case Obj::CREATURE_GENERATOR3:
	case Obj::CREATURE_GENERATOR4:
	case Obj::CORPSE:
	case Obj::MARLETTO_TOWER:
	case Obj::DERELICT_SHIP:
	case Obj::DRAGON_UTOPIA:
	case Obj::EVENT:
	case Obj::EYE_OF_MAGI:
	case Obj::FAERIE_RING:
	case Obj::FLOTSAM:
	case Obj::FOUNTAIN_OF_FORTUNE:
	case Obj::FOUNTAIN_OF_YOUTH:
	case Obj::GARDEN_OF_REVELATION:
	case Obj::GARRISON:
	case Obj::GARRISON2:
	case Obj::HERO:
	case Obj::HILL_FORT:
	case Obj::GRAIL:
		return true;
	default:
		return false;
	}
}

bool passableTrigger(const CGObjectInstance * object)
{
	return object && !object->isBlockedVisitable() && object->ID != Obj::MONSTER && object->ID != Obj::HERO && object->ID != Obj::BOAT;
}
}

int Explorer::tileIndex(const int3 & tile) const
{
	const int3 size = state.cb->getMapSize();
	return (tile.z * size.y + tile.y) * size.x + tile.x;
}

const CGObjectInstance * Explorer::objectAt(const int3 & tile, const CGHeroInstance * self) const
{
	const TerrainTile * data = state.game().getTile(tile);
	if(!data)
		return nullptr;
	for(auto it = data->visitableObjects.rbegin(); it != data->visitableObjects.rend(); ++it)
	{
		const CGObjectInstance * object = state.game().getObjInstance(*it);
		if(object && object != self)
			return object;
	}
	return nullptr;
}

bool Explorer::inPatrol(const CGHeroInstance & hero, const int3 & tile) const
{
	if(!hero.patrol.patrolling || hero.patrol.patrolRadius == CGHeroInstance::NO_PATROLLING)
		return true;
	const int3 centre = hero.convertToVisitablePos(hero.patrol.initialPos);
	return tile.z == hero.visitablePos().z && std::abs(tile.x - centre.x) + std::abs(tile.y - centre.y) <= static_cast<int>(hero.patrol.patrolRadius);
}

int Explorer::guardValue(const CGHeroInstance & hero, const CGObjectInstance & guard)
{
	const auto key = std::make_pair(hero.id.getNum(), guard.visitablePos());
	const auto it = guardCache.find(key);
	if(it != guardCache.end())
		return it->second;
	const int value = objects.fightValue(hero, guard);
	guardCache[key] = value;
	return value;
}

RouteRequest Explorer::request(const CGHeroInstance & hero, int limit, bool spells)
{
	RouteRequest result;
	result.hero = &hero;
	result.start = hero.visitablePos();
	result.limit = limit;
	result.movement = hero.movementPointsRemaining();
	result.dayMovement = std::max(1, hero.movementPointsLimit());
	result.inBoat = hero.inBoat();
	result.spells = spells;
	result.danger = &danger;
	const CGHeroInstance * mover = &hero;
	result.guardValue = [this, mover](const CGObjectInstance * guard) { return guardValue(*mover, *guard); };
	return result;
}

void Explorer::buildDanger(const CGHeroInstance & hero)
{
	const int3 size = state.cb->getMapSize();
	danger.assign(static_cast<size_t>(size.x) * size.y * size.z, 0);
	dangerFor = hero.id;
	if(state.difficulty() == 0 && !state.alliedWithHuman())
		return;

	for(const auto & [color, settings] : state.cb->getStartInfo()->playerInfos)
	{
		const auto * other = state.game().getPlayerState(color);
		if(!other || state.cb->getPlayerRelations(state.player, color) != PlayerRelations::ENEMIES)
			continue;
		for(const auto * enemy : other->getHeroes())
		{
			const int value = values.battleValue(hero, enemy, *enemy, color, nullptr);
			if(value >= 0)
				continue;

			RouteRequest search;
			search.hero = enemy;
			search.start = enemy->visitablePos();
			search.dayMovement = enemy->movementPointsLimit() + ENEMY_EXTRA;
			search.movement = search.dayMovement;
			search.limit = search.dayMovement;
			search.firstDayOnly = true;
			search.enemy = true;
			search.spells = false;
			search.inBoat = enemy->inBoat();
			const Routes routes(state, search);

			for(const int3 & tile : routes.discovered())
			{
				int & entry = danger[tileIndex(tile)];
				if(value >= LETHAL)
					entry = saturate(std::max<long long>(LETHAL_DANGER, static_cast<long long>(entry) + value));
				else
					entry = LETHAL_DANGER;
			}
		}
	}
}

std::vector<int> Explorer::friendlyReach(const CGHeroInstance & hero, const Routes & routes) const
{
	const int3 size = state.cb->getMapSize();
	std::vector<int> result(static_cast<size_t>(size.x) * size.y * size.z, 65535);
	for(const auto * other : state.myHeroes())
	{
		if(other == &hero || !routes.reached(other->visitablePos()))
			continue;
		const auto it = state.heroes.find(other->id);
		const bool hasTarget = it != state.heroes.end() && it->second.target.x >= 0;
		const int3 start = hasTarget ? it->second.target : other->visitablePos();
		const int distance = hasTarget ? it->second.targetDistance : 0;
		const int left = other->movementPointsRemaining();
		// the original compares the wrong way round: targets within reach wrap to a huge number
		const int extra = !hasTarget || distance > left ? 0 : static_cast<uint16_t>(distance - left);

		RouteRequest search;
		search.hero = other;
		search.start = start;
		search.dayMovement = std::max(1, other->movementPointsLimit());
		search.movement = search.dayMovement;
		search.limit = search.dayMovement;
		search.firstDayOnly = true;
		search.spells = false;
		search.ignoreGuards = true;
		search.noTeleports = true;
		const TerrainTile * tile = state.game().getTile(start);
		search.inBoat = tile && tile->isWater();
		const Routes reach(state, search);

		for(const int3 & position : reach.discovered())
		{
			if(!inPatrol(*other, position))
				continue;
			int & entry = result[tileIndex(position)];
			entry = std::min(entry, (reach.node(position).realCost + extra) % 65536);
		}
	}
	return result;
}

std::vector<Destination> Explorer::destinations(const CGHeroInstance & hero, const Routes & routes)
{
	std::vector<Destination> result;
	const CGTownInstance * standing = hero.getVisitedTown();
	int threats = 0;
	if(standing)
		if(const auto it = state.threats.find(standing->id); it != state.threats.end())
			threats = it->second;
	const bool guarding = threats > 0;
	if(threats > 1)
		return result;

	const std::vector<int> friendly = friendlyReach(hero, routes);
	const bool townless = state.myTowns().empty();
	const int currentDanger = danger.at(tileIndex(hero.visitablePos()));

	const auto & order = routes.discovered();
	for(auto it = order.rbegin(); it != order.rend(); ++it)
	{
		const int3 tile = *it;
		if(tile == hero.visitablePos() || !inPatrol(hero, tile))
			continue;
		const CGObjectInstance * object = objectAt(tile, &hero);
		const bool explored = state.cb->isVisible(tile);
		if(!object && (explored || townless))
			continue;

		const RouteNode & node = routes.node(tile);
		if(guarding)
		{
			if(!object || object->ID != Obj::HERO || state.cb->getPlayerRelations(state.player, object->getOwner()) != PlayerRelations::ENEMIES
				|| node.realCost > hero.movementPointsRemaining())
				continue;
		}
		if(explored && singleUse(object) && node.realCost > friendly[tileIndex(tile)])
			continue;
		if(!explored && !object && node.realCost > friendly[tileIndex(tile)])
			continue;

		Destination destination;
		destination.tile = tile;
		destination.cost = node.adjustedCost;
		destination.realCost = node.realCost;
		destination.critical = guarding;
		if(!explored)
			destination.value = state.exploring && !townless ? EXPLORATION_VALUE : UNEXPLORED_VALUE;
		else
			destination.value = objects.visitWorth(hero, *object, destination.cost);
		if(destination.value > 0 || (destination.value == 0 && currentDanger < 0))
			result.push_back(destination);
	}

	if(!guarding && state.grailGuess && routes.reached(*state.grailGuess) && inPatrol(hero, *state.grailGuess))
	{
		const int3 tile = *state.grailGuess;
		const RouteNode & node = routes.node(tile);
		const CGObjectInstance * object = objectAt(tile, &hero);
		if((!object || object->ID != Obj::HERO) && node.realCost <= friendly[tileIndex(tile)])
		{
			Destination destination;
			destination.tile = tile;
			destination.realCost = node.realCost;
			destination.cost = std::max(node.adjustedCost, hero.movementPointsRemaining() + hero.movementPointsLimit());
			destination.value = values.relicValue(*ArtifactID(ArtifactID::GRAIL).toArtifact());
			for(const auto & event : state.cb->getMapHeader()->triggeredEvents)
				if(event.effect.type == EventEffect::VICTORY)
					event.trigger.test([&](const EventCondition & condition)
					{
						if(condition.condition == EventCondition::HAVE_BUILDING && condition.objectType.as<BuildingID>() == BuildingID::GRAIL)
							destination.value = 5000000;
						return false;
					});
			result.push_back(destination);
		}
	}
	return result;
}

std::vector<int> Explorer::influence(const CGHeroInstance & hero, const std::vector<Destination> & prizes)
{
	const int3 size = state.cb->getMapSize();
	std::vector<int> result(static_cast<size_t>(size.x) * size.y * size.z, 0);
	const auto add = [&](const int3 & tile, int value)
	{
		int & entry = result[tileIndex(tile)];
		entry = saturate(static_cast<long long>(entry) + value);
	};

	for(const Destination & prize : prizes)
	{
		if(!state.cb->isVisible(prize.tile))
		{
			add(prize.tile, prize.value);
			continue;
		}
		const CGObjectInstance * object = objectAt(prize.tile, &hero);
		const bool holds = object && !passableTrigger(object);

		RouteRequest search;
		search.hero = &hero;
		search.start = prize.tile;
		search.dayMovement = 100000;
		search.movement = 100000;
		search.limit = INFLUENCE_LIMIT;
		search.spells = false;
		search.noTeleports = true;
		search.ignoreGuards = true;
		search.window = INFLUENCE_WINDOW;
		if(holds)
			search.removed = prize.tile;
		const TerrainTile * data = state.game().getTile(prize.tile);
		search.inBoat = data && data->isWater();
		const Routes spread(state, search);

		int near = 0;
		if(!passableTrigger(object))
			for(int dy = -1; dy <= 1; ++dy)
				for(int dx = -1; dx <= 1; ++dx)
				{
					const int3 around = prize.tile + int3(dx, dy, 0);
					if(spread.reached(around))
						near = std::max(near, spread.node(around).realCost);
				}

		for(const int3 & tile : spread.discovered())
		{
			const int cost = spread.node(tile).realCost;
			if(cost <= INFLUENCE_LIMIT)
				add(tile, influenceShare(prize.value, cost, near));
		}
	}
	return result;
}

Choice Explorer::choose(const CGHeroInstance & hero, int limit, bool spells, const Choice & previous, bool & limitReached)
{
	const Routes routes(state, request(hero, limit, spells));
	limitReached = routes.limitReached();
	const std::vector<Destination> prizes = destinations(hero, routes);
	const std::vector<int> spread = influence(hero, prizes);
	const HeroMemory & memory = state.memory(&hero);
	const int day = std::max(1, hero.movementPointsLimit());
	const bool townless = state.myTowns().empty();

	Choice holder = previous;
	if(!holder.some)
	{
		const int tileDanger = danger.at(tileIndex(hero.visitablePos()));
		holder.candidate = TargetCandidate{};
		holder.candidate.score = tileDanger;
		holder.candidate.value = tileDanger < 0 ? 0 : 1;
		holder.candidate.realCost = 32767;
		holder.tile = hero.visitablePos();
		holder.cost = 32767;

		// a hero standing on a teleporter or the like steps aside
		const CGObjectInstance * under = objectAt(hero.visitablePos(), &hero);
		if(tileDanger >= 0 && !limitReached && under && under->ID != Obj::SANCTUARY
			&& !(under->ID == Obj::TOWN && under->getOwner() == state.player))
		{
			int cheapest = std::numeric_limits<int>::max();
			for(int dy = -1; dy <= 1; ++dy)
				for(int dx = -1; dx <= 1; ++dx)
				{
					const int3 tile = hero.visitablePos() + int3(dx, dy, 0);
					if((dx == 0 && dy == 0) || !routes.reached(tile) || objectAt(tile, &hero) || danger.at(tileIndex(tile)) < 0
						|| state.game().guardingCreaturePosition(tile).isValid() || routes.node(tile).realCost >= cheapest)
						continue;
					cheapest = routes.node(tile).realCost;
					holder.some = true;
					holder.tile = tile;
					holder.candidate.realCost = cheapest;
					holder.cost = cheapest;
				}
		}
	}

	for(const Destination & prize : prizes)
	{
		const auto way = routes.route(prize.tile);
		if(way.empty())
			continue;
		const CGObjectInstance * object = objectAt(prize.tile, &hero);
		const bool explored = state.cb->isVisible(prize.tile);
		const bool holds = explored && object && !passableTrigger(object);

		// the decision falls at the tile before an object that holds the hero
		int3 where = prize.tile;
		int cost = prize.cost;
		int realCost = prize.realCost;
		if(holds)
		{
			where = way.size() > 1 ? way[way.size() - 2].first : hero.visitablePos();
			const int last = way.back().second.realCost - (way.size() > 1 ? way[way.size() - 2].second.realCost : 0);
			cost = std::max(0, cost - last);
			realCost = std::max(0, realCost - last);
		}
		const RouteNode & node = way.back().second;

		NetInput input;
		input.influence = spread.at(tileIndex(where));
		input.barrier = holds && way.size() > 1 ? way[way.size() - 2].second.barrier : node.barrier;
		input.danger = holds && way.size() > 1 ? way[way.size() - 2].second.danger : node.danger;
		if(!holds)
		{
			const int3 guard = state.game().guardingCreaturePosition(prize.tile);
			if(guard.isValid())
			{
				const CGObjectInstance * monster = objectAt(guard, &hero);
				if(monster && node.paidGuard != monster->id)
					input.monsterValue = guardValue(hero, *monster);
			}
		}
		input.currentTarget = memory.target == prize.tile;
		const int net = netValue(input, 75 + state.random->range(1, 25));

		Choice challenger;
		challenger.some = true;
		challenger.tile = prize.tile;
		challenger.cost = cost;
		challenger.candidate.value = prize.value;
		challenger.candidate.score = targetScore(net, cost);
		challenger.candidate.realCost = realCost;
		challenger.candidate.critical = prize.critical || (input.currentTarget && memory.critical);

		const bool firstStepTrigger = way.size() == 1 && object;
		const bool close = realCost <= day * NEAR_PERCENT / 100 && cost <= day * NEAR_PERCENT / 100;
		challenger.candidate.near = (firstStepTrigger || close) && node.adjustedCost <= node.realCost
			&& challenger.candidate.score >= 0 && !townless;

		if(holder.some && holder.tile == challenger.tile)
			holder = challenger;
		else if(challengerWins(holder.candidate, challenger.candidate))
		{
			holder = challenger;
			if(challenger.candidate.critical)
				break;
		}
	}
	return holder;
}

bool Explorer::step(const CGHeroInstance & hero, const int3 & tile, const RouteNode & node)
{
	if(!state.owns(hero.id))
		return false;
	const int3 before = hero.visitablePos();
	const int movement = hero.movementPointsRemaining();

	switch(node.step)
	{
	case StepKind::TOWN_PORTAL:
	{
		const auto * town = dynamic_cast<const CGTownInstance *>(state.game().getObjInstance(ObjectInstanceID(node.source)));
		if(!town)
			return false;
		plan.town = town->id;
		for(const SpellID & id : hero.getSpellsInSpellbook())
			if(travelSpell(*id.toSpell()) == TravelSpell::TOWN_PORTAL)
			{
				state.cb->castSpell(&hero, id, town->visitablePos());
				afterAction();
				break;
			}
		plan.town = ObjectInstanceID();
		return false;
	}
	case StepKind::CASTLE_GATE:
	{
		const auto * town = dynamic_cast<const CGTownInstance *>(state.game().getObjInstance(ObjectInstanceID(node.source)));
		if(town)
		{
			state.cb->teleportHero(&hero, town);
			afterAction();
		}
		return false;
	}
	case StepKind::DIMENSION_DOOR:
	case StepKind::FLY:
	case StepKind::WATER_WALK:
	case StepKind::SUMMON_BOAT:
	{
		for(const SpellID & id : hero.getSpellsInSpellbook())
		{
			const TravelSpell kind = travelSpell(*id.toSpell());
			const bool wanted = (node.step == StepKind::DIMENSION_DOOR && kind == TravelSpell::DIMENSION_DOOR)
				|| (node.step == StepKind::FLY && kind == TravelSpell::FLY)
				|| (node.step == StepKind::WATER_WALK && kind == TravelSpell::WATER_WALK)
				|| (node.step == StepKind::SUMMON_BOAT && kind == TravelSpell::SUMMON_BOAT);
			if(!wanted)
				continue;
			const bool active = (kind == TravelSpell::FLY && hero.hasBonusOfType(BonusType::FLYING_MOVEMENT))
				|| (kind == TravelSpell::WATER_WALK && hero.hasBonusOfType(BonusType::WATER_WALKING));
			if(!active)
			{
				state.cb->castSpell(&hero, id, kind == TravelSpell::DIMENSION_DOOR ? tile : int3(-1, -1, -1));
				afterAction();
			}
			break;
		}
		if(node.step == StepKind::DIMENSION_DOOR)
			return false;
		break;
	}
	case StepKind::BUILD_BOAT:
	{
		const auto * object = state.game().getObjInstance(ObjectInstanceID(node.source));
		if(const auto * shipyard = dynamic_cast<const IShipyard *>(object))
		{
			state.cb->buildBoat(shipyard);
			afterAction();
		}
		break;
	}
	case StepKind::TELEPORT:
		// entering the object opens the question where to leave it
		plan.teleportExit = tile;
		state.cb->moveHero(&hero, hero.pos, false, EPathfindingLayer::AUTO);
		afterAction();
		plan.teleportExit = int3(-1, -1, -1);
		return hero.visitablePos() == tile;
	case StepKind::WALK:
		break;
	}

	// flights and walks over water go tile by tile
	int3 next = tile;
	if(before.z == tile.z && std::max(std::abs(tile.x - before.x), std::abs(tile.y - before.y)) > 1)
		next = before + int3(std::clamp(tile.x - before.x, -1, 1), std::clamp(tile.y - before.y, -1, 1), 0);
	const int steps = std::max(1, std::max(std::abs(tile.x - before.x), std::abs(tile.y - before.y)));
	for(int i = 0; i < steps; ++i)
	{
		const int3 current = hero.visitablePos();
		if(current == tile)
			break;
		next = current + int3(std::clamp(tile.x - current.x, -1, 1), std::clamp(tile.y - current.y, -1, 1), 0);
		// the request names how the hero crosses the tile
		const TerrainTile * target = state.game().getTile(next);
		EPathfindingLayer layer = hero.inBoat() && target && target->isWater() ? EPathfindingLayer::SAIL : EPathfindingLayer::LAND;
		if(!hero.inBoat() && target)
		{
			const bool boat = std::any_of(target->visitableObjects.begin(), target->visitableObjects.end(), [this](const ObjectInstanceID & object)
			{
				const auto * present = state.game().getObjInstance(object);
				return present && present->ID == Obj::BOAT;
			});
			if(hero.hasBonusOfType(BonusType::FLYING_MOVEMENT) && (target->blocked() || target->isWater()) && !boat)
				layer = EPathfindingLayer::AIR;
			else if(target->isWater() && !boat && hero.hasBonusOfType(BonusType::WATER_WALKING))
				layer = EPathfindingLayer::WATER;
		}
		// spells and boats may have failed: the server rejects water without a boat and unpaid steps
		if(target && target->isWater() && !hero.inBoat() && layer == EPathfindingLayer::LAND
			&& std::none_of(target->visitableObjects.begin(), target->visitableObjects.end(), [this](const ObjectInstanceID & object)
			{
				const auto * present = state.game().getObjInstance(object);
				return present && present->isCoastVisitable();
			}))
			return false;
		const PathfinderOptions options(state.game());
		CPathfinderHelper helper(state.game(), &hero, options);
		if(helper.getMovementCost(current, next, layer, hero.movementPointsRemaining(), false) > hero.movementPointsRemaining())
			return false;
		if(const auto * dwelling = dynamic_cast<const CGDwelling *>(objectAt(next, &hero)); dwelling && dwelling->ID != Obj::TOWN)
			kingdom.tradeForRecruits(*dwelling);
		state.cb->moveHero(&hero, hero.convertFromVisitablePos(next), false, layer);
		afterAction();
		if(!state.owns(hero.id))
			return false;
		if(hero.visitablePos() != next)
			return false;
	}
	return hero.visitablePos() == tile && (hero.visitablePos() != before || hero.movementPointsRemaining() != movement);
}

void Explorer::walk(const CGHeroInstance & hero, Choice choice, int limit)
{
	const ObjectInstanceID id = hero.id;
	const auto alive = [&]() { return state.owns(id); };

	for(int guard = 0; guard < 64 && alive(); ++guard)
	{
		if(state.grailGuess && hero.visitablePos() == *state.grailGuess && choice.tile == *state.grailGuess)
		{
			if(hero.movementPointsRemaining() >= hero.movementPointsLimit())
			{
				state.cb->dig(&hero);
				afterAction();
				state.grailGuess.reset();
			}
			return;
		}

		const Routes routes(state, request(hero, std::max(limit, 32000), true));
		const auto way = routes.route(choice.tile);
		if(way.empty())
			return;

		const int look = std::max(LOOK_MINIMUM, std::min(way[std::min<size_t>(LOOK_STEPS, way.size()) - 1].second.realCost, hero.movementPointsRemaining()));
		bool changed = false;
		for(size_t i = 0; i < way.size() && !changed; ++i)
		{
			const auto & [tile, node] = way[i];
			if(hero.movementPointsRemaining() <= 0 && node.step != StepKind::TOWN_PORTAL)
				return;
			if(!step(hero, tile, node) || !alive())
				return;

			HeroMemory & memory = state.memory(&hero);
			memory.targetDistance = std::max(0, choice.candidate.realCost - hero.movementPointsRemaining());

			if(i + 1 >= way.size())
				return;
			const RouteNode & following = way[i + 1].second;
			if(following.realCost - node.realCost > hero.movementPointsRemaining())
				return;
			// look again from a tile the hero can stop on
			if(!objectAt(hero.visitablePos(), &hero) && hero.movementPointsRemaining() >= 100 && !choice.candidate.critical)
			{
				bool reached = false;
				const Choice again = choose(hero, look, false, choice, reached);
				if(again.some && again.tile != choice.tile)
				{
					choice = again;
					memory.target = choice.tile;
					changed = true;
				}
			}
		}
		if(!changed)
			return;
	}
}

void Explorer::stayOrSleep(const CGHeroInstance & hero)
{
	state.memory(&hero).asleep = true;
	state.memory(&hero).target = int3(-1, -1, -1);
}

void Explorer::moveOnce(const CGHeroInstance & hero, bool lastHero)
{
	const ObjectInstanceID id = hero.id;
	HeroMemory & memory = state.memory(&hero);

	if(const CGTownInstance * town = hero.getVisitedTown(); town && town->getOwner() == state.player)
	{
		kingdom.visitTown(hero, *town);
		if(!state.owns(id))
			return;
	}
	if(hero.patrol.patrolling && hero.patrol.patrolRadius == 0)
	{
		stayOrSleep(hero);
		return;
	}
	if(hero.movementPointsRemaining() <= 0)
	{
		memory.asleep = true;
		return;
	}

	values.refresh(hero);
	guardCache.clear();
	buildDanger(hero);

	const bool hasTarget = memory.target.x >= 0;
	SearchRange range = searchRange(hasTarget, memory.targetDistance, hero.movementPointsRemaining(), lastHero);
	if(hero.patrol.patrolling && hero.patrol.patrolRadius != CGHeroInstance::NO_PATROLLING)
	{
		const int3 centre = hero.convertToVisitablePos(hero.patrol.initialPos);
		range.bound = (std::abs(hero.visitablePos().x - centre.x) + std::abs(hero.visitablePos().y - centre.y) + static_cast<int>(hero.patrol.patrolRadius)) * PATROL_COST;
		range.first = std::min(range.first, range.bound);
	}

	Choice choice;
	int limit = range.first;
	for(int attempt = 0; attempt < ATTEMPTS; ++attempt)
	{
		bool reached = false;
		choice = choose(hero, limit, true, choice, reached);
		if((choice.some && (choice.candidate.score >= 0 || choice.candidate.critical)) || !reached || limit >= range.bound)
			break;
		limit = std::min(range.bound, limit * 2);
	}

	// on the last day of the week a poor target keeps him in town for the new recruits
	const bool waits = state.cb->getCalendar().getDayOfWeek() == 7 && hero.getVisitedTown() && choice.candidate.score < 75;
	if(!choice.some || waits)
	{
		stayOrSleep(hero);
		return;
	}

	memory.target = choice.tile;
	memory.critical = choice.candidate.critical;
	memory.targetDistance = std::max(0, choice.candidate.realCost - hero.movementPointsRemaining());

	logAi->debug("ClassicAI hero %d at %s heads for %s: value %d, score %d, %d movement left", hero.id.getNum(), hero.visitablePos().toString(),
		choice.tile.toString(), choice.candidate.value, choice.candidate.score, hero.movementPointsRemaining());

	const bool unexplored = !state.cb->isVisible(choice.tile);
	const int3 before = hero.visitablePos();
	const int movement = hero.movementPointsRemaining();
	walk(hero, choice, limit);
	if(!state.owns(id))
		return;
	kingdom.equip(hero);

	if(state.exploring && unexplored && state.cb->isVisible(choice.tile))
	{
		state.exploring = false;
		state.hutValue = hutValue();
		for(auto & [other, data] : state.heroes)
			data.asleep = false;
	}
	if(hero.visitablePos() == choice.tile)
		memory.target = int3(-1, -1, -1);
	if(hero.visitablePos() == before && hero.movementPointsRemaining() == movement)
		stayOrSleep(hero);

	// he ends the day in an own town
	const CGTownInstance * town = hero.getVisitedTown();
	const bool done = hero.movementPointsRemaining() <= 0 || state.memory(&hero).asleep;
	if(done && town && town->getOwner() == state.player && town->getVisitingHero() == &hero)
	{
		const CGHeroInstance * guard = town->getGarrisonHero();
		bool enter = false;
		if(!guard)
			enter = hero.canBeMergedWith(*town);
		else
			enter = (guard->movementPointsRemaining() > 0 && !state.memory(guard).asleep)
				|| (guard->stacksCount() > 0 && troopWorth(values.army(*guard)) < troopWorth(values.army(hero)));
		if(enter)
		{
			state.cb->swapGarrisonHero(town);
			afterAction();
		}
	}
}

int Explorer::hutValue() const
{
	if(state.difficulty() == 0 || state.myTowns().empty())
		return 0;
	long long sum = 0;
	for(const auto & object : state.game().getMap().objects)
		if(object && object->ID == Obj::EYE_OF_MAGI)
			sum += objects.revealValue(object->visitablePos(), 10);
	return sum > 0 ? HUT_VALUE : 0;
}

void Explorer::updateGrailGuess()
{
	state.grailGuess.reset();
	const auto & map = state.game().getMap();
	const int3 grail = map.grailPos;
	if(!state.cb->isInTheMap(grail) || map.obeliskCount == 0)
		return;
	for(const auto * hero : state.myHeroes())
		if(hero->hasArt(ArtifactID::GRAIL))
			return;

	const auto team = state.cb->getPlayerTeam(state.player);
	const auto visited = map.obelisksVisited.find(team ? team->id : TeamID());
	const int v = visited == map.obelisksVisited.end() ? 0 : visited->second;
	const int n = map.obeliskCount;
	int pieces = 48;
	if(v < n)
	{
		const double x = static_cast<double>(v) / n;
		pieces = std::min(48, static_cast<int>(v + (48 - n) * (x * x + x) / 2));
	}
	if(pieces <= 0)
		return;
	static constexpr std::array<double, 5> THRESHOLD = {1.1, 0.5, 0.25, 0, 0};
	if(static_cast<double>(pieces) / 48 < THRESHOLD.at(state.difficulty()))
		return;

	// The game keeps no picture of the puzzle to compare: the uncovered share of the area around
	// the grail stands for the known tiles, which have to be explored to be recognised.
	int matching = 0;
	int known = 0;
	for(int dy = -8; dy <= 8; ++dy)
		for(int dx = -9; dx <= 9; ++dx)
		{
			const int3 tile = grail + int3(dx, dy, 0);
			if(!state.cb->isInTheMap(tile))
				continue;
			++known;
			if(state.cb->isVisible(tile))
				++matching;
		}
	if(known > 0 && matching * 48 >= known * (48 - pieces) && matching > 0)
		state.grailGuess = grail;
}

}
