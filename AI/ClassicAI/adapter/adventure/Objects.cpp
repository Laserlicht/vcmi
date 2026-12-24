/*
 * Objects.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "Objects.h"

#include "../../../../lib/entities/building/CBuilding.h"

#include "../../../../lib/spells/CSpellHandler.h"

#include "../../../../lib/mapObjects/TownBuildingInstance.h"

#include "../../core/kingdom/Targeting.h"

#include "../../../../lib/CPlayerState.h"
#include "../../../../lib/StartInfo.h"
#include "../../../../lib/CCreatureHandler.h"
#include "../../../../lib/GameLibrary.h"
#include "../../../../lib/callback/CCallback.h"
#include "../../../../lib/entities/artifact/CArtifact.h"
#include "../../../../lib/entities/artifact/CArtifactInstance.h"
#include "../../../../lib/entities/hero/CHeroClass.h"
#include "../../../../lib/entities/hero/CHeroHandler.h"
#include "../../../../lib/gameState/CGameState.h"
#include "../../../../lib/mapObjects/CGCreature.h"
#include "../../../../lib/mapObjects/CGDwelling.h"
#include "../../../../lib/mapObjects/CGHeroInstance.h"
#include "../../../../lib/mapObjects/CGMarket.h"
#include "../../../../lib/mapObjects/CGResource.h"
#include "../../../../lib/mapObjects/CGTownInstance.h"
#include "../../../../lib/mapObjects/CRewardableObject.h"
#include "../../../../lib/mapObjects/MiscObjects.h"
#include "../../../../lib/mapObjects/Quest.h"
#include "../../../../lib/mapping/CMap.h"
#include "../../../../lib/mapping/CMapHeader.h"
#include "../../../../lib/mapping/TerrainTile.h"
#include "../../../../lib/spells/CSpell.h"
#include "../../../../lib/bonuses/Bonus.h"

namespace classicai
{

namespace
{
constexpr int HILL_FORT_DETOUR = 500;
constexpr int OBJECTIVE = 5000000;
constexpr int PREY = 10000;
constexpr int TOWNLESS_HERO_LOSS = -1250000;
constexpr int TOWNLESS_TOWN_LOSS = -2500000;
constexpr int ARTIFACT_MINIMUM = 10;

int saturate(long long value)
{
	return static_cast<int>(std::clamp<long long>(value, -2000000000, 2000000000));
}

/// How much the sight of an object is worth
int discoveryValue(const CGObjectInstance & object)
{
	switch(object.ID.toEnum())
	{
	case Obj::CARTOGRAPHER:
	case Obj::GRAIL:
		return 1000;
	case Obj::KEYMASTER:
		return 500;
	case Obj::PANDORAS_BOX:
	case Obj::LIBRARY_OF_ENLIGHTENMENT:
		return 400;
	case Obj::ARTIFACT:
	case Obj::HUT_OF_MAGI:
	case Obj::PRISON:
	case Obj::TOWN:
		return 200;
	case Obj::ARENA:
	case Obj::BOAT:
	case Obj::MARLETTO_TOWER:
	case Obj::GARDEN_OF_REVELATION:
	case Obj::MONOLITH_TWO_WAY:
	case Obj::MERCENARY_CAMP:
	case Obj::REDWOOD_OBSERVATORY:
	case Obj::PILLAR_OF_FIRE:
	case Obj::STAR_AXIS:
	case Obj::TREE_OF_KNOWLEDGE:
		return 100;
	case Obj::MONOLITH_ONE_WAY_ENTRANCE:
	case Obj::SCHOOL_OF_MAGIC:
	case Obj::LEARNING_STONE:
	case Obj::UNIVERSITY:
	case Obj::SCHOOL_OF_WAR:
	case Obj::WHIRLPOOL:
	case Obj::WITCH_HUT:
		return 50;
	case Obj::MINE:
	case Obj::SCHOLAR:
	case Obj::TREASURE_CHEST:
		return 20;
	case Obj::CAMPFIRE:
	case Obj::CREATURE_BANK:
	case Obj::CREATURE_GENERATOR1:
	case Obj::CREATURE_GENERATOR2:
	case Obj::CREATURE_GENERATOR3:
	case Obj::CREATURE_GENERATOR4:
	case Obj::DERELICT_SHIP:
	case Obj::DRAGON_UTOPIA:
	case Obj::LIGHTHOUSE:
	case Obj::MAGIC_SPRING:
	case Obj::MAGIC_WELL:
	case Obj::MYSTICAL_GARDEN:
	case Obj::OBELISK:
	case Obj::PYRAMID:
	case Obj::REFUGEE_CAMP:
	case Obj::RESOURCE:
	case Obj::SEA_CHEST:
	case Obj::SEER_HUT:
	case Obj::CRYPT:
	case Obj::SHIPWRECK:
	case Obj::SHIPWRECK_SURVIVOR:
	case Obj::SHRINE_OF_MAGIC_INCANTATION:
	case Obj::SHRINE_OF_MAGIC_GESTURE:
	case Obj::SHRINE_OF_MAGIC_THOUGHT:
	case Obj::SPELL_SCROLL:
	case Obj::STABLES:
	case Obj::WARRIORS_TOMB:
	case Obj::WATER_WHEEL:
	case Obj::WINDMILL:
		return 10;
	case Obj::FLOTSAM:
		return 5;
	case Obj::ALTAR_OF_SACRIFICE:
	case Obj::BUOY:
	case Obj::CLOVER_FIELD:
	case Obj::COVER_OF_DARKNESS:
	case Obj::CORPSE:
	case Obj::FAERIE_RING:
	case Obj::FOUNTAIN_OF_FORTUNE:
	case Obj::FOUNTAIN_OF_YOUTH:
	case Obj::HILL_FORT:
	case Obj::IDOL_OF_FORTUNE:
	case Obj::LEAN_TO:
	case Obj::MERMAID:
	case Obj::OASIS:
	case Obj::RALLY_FLAG:
	case Obj::TEMPLE:
	case Obj::WAGON:
	case Obj::WAR_MACHINE_FACTORY:
	case Obj::WATERING_HOLE:
		return 1;
	default:
		return 0;
	}
}
}

bool Objects::hostile(PlayerColor owner) const
{
	return !owner.isValidPlayer() || state.cb->getPlayerRelations(state.player, owner) == PlayerRelations::ENEMIES;
}

double Objects::hostility(PlayerColor owner) const
{
	if(!owner.isValidPlayer())
		return 0;
	const auto * other = state.game().getPlayerState(owner);
	static constexpr std::array<double, 5> AGAINST_COMPUTERS = {1.0, 0.5, 0.25, 0, -0.25};
	static constexpr std::array<double, 5> AGAINST_HUMANS = {-0.4, 0.5, 0.75, 1.0, 1.25};
	return (other && other->isHuman() ? AGAINST_HUMANS : AGAINST_COMPUTERS).at(state.difficulty());
}

bool Objects::victory(int condition, const CGObjectInstance & object) const
{
	bool result = false;
	for(const auto & event : state.cb->getMapHeader()->triggeredEvents)
	{
		if(event.effect.type != EventEffect::VICTORY)
			continue;
		event.trigger.test([&](const EventCondition & c)
		{
			if(c.condition == condition && (c.objectID == object.id
				|| (c.objectID == ObjectInstanceID::NONE && c.objectType.as<MapObjectID>() == object.ID)))
				result = true;
			return false;
		});
	}
	return result;
}

int Objects::averageResource(int numerator, int denominator) const
{
	return saturate(static_cast<long long>(state.prices.average) * numerator / denominator);
}

std::vector<Offer> Objects::dwellingOffers(const CGDwelling & dwelling)
{
	std::vector<Offer> result;
	for(size_t level = 0; level < dwelling.creatures.size(); ++level)
	{
		const auto & [count, types] = dwelling.creatures[level];
		if(types.empty() || count <= 0)
			continue;
		const CreatureID creature = types.back();
		const bool free = dwelling.ID != Obj::TOWN && dwelling.ID != Obj::REFUGEE_CAMP && dwelling.ID != Obj::WAR_MACHINE_FACTORY
			&& creature.toEntity(LIBRARY)->getLevel() == 1;
		result.push_back({creature, static_cast<int>(count), free, static_cast<int>(level)});
	}
	return result;
}

long long Objects::swapValue(const CGHeroInstance & hero, const CCreatureSet & other, int skillLead) const
{
	ArmySlots own = values.army(hero);
	ArmySlots neighbour = values.army(other);
	return swapTroops(own, neighbour, values.armyContext(&hero, true), std::max(0, skillLead)).value;
}

int Objects::fightValue(const CGHeroInstance & hero, const CGObjectInstance & object)
{
	if(object.ID == Obj::MONSTER)
	{
		const auto & creature = static_cast<const CGCreature &>(object);
		long long objective = victory(EventCondition::DESTROY, object) ? OBJECTIVE : 0;
		return saturate(objective + values.monsterValue(hero, creature.getCreatureID(), creature.getStackCount(SlotID(0))));
	}
	const auto * armed = dynamic_cast<const CArmedInstance *>(&object);
	if(!armed || armed->stacksCount() == 0)
		return 0;
	const auto * other = dynamic_cast<const CGHeroInstance *>(&object);
	return values.battleValue(hero, other, *armed, object.getOwner(), nullptr);
}

int Objects::revealValue(const int3 & centre, int radius) const
{
	int result = 0;
	const auto & game = state.game();
	for(int dy = -radius - 1; dy <= radius + 1; ++dy)
		for(int dx = -radius - 1; dx <= radius + 1; ++dx)
		{
			const int3 tile = centre + int3(dx, dy, 0);
			if(!state.cb->isInTheMap(tile) || std::sqrt(static_cast<double>(dx * dx + dy * dy)) > radius + 0.5 || state.cb->isVisible(tile))
				continue;
			++result;
			const TerrainTile * data = game.getTile(tile);
			if(data && data->visitable())
				result += discoveryValue(*game.getObjInstance(data->topVisitableObj()));
		}
	return result;
}

int Objects::movementRule(const CGHeroInstance & hero, int granted, int & cost) const
{
	if(cost < granted)
	{
		cost = 0;
		return 10000;
	}
	cost -= granted;
	return values.moraleValue(hero, 1);
}

int Objects::rewardValue(const CGHeroInstance & hero, const Rewardable::Reward & reward, int & cost)
{
	long long result = 0;
	for(int r = 0; r < 7; ++r)
		result += values.resource(GameResID(r), reward.resources[GameResID(r)]);

	if(!reward.guards.empty())
	{
		const int fight = guardsValue(hero, reward.guards);
		if(fight <= LETHAL_CUTOFF)
			return fight;
		result += fight;
	}

	if(reward.heroExperience > 0)
		result += values.experience(hero, hero.calculateXp(reward.heroExperience));
	result += static_cast<long long>(values.levelValue(hero)) * reward.heroLevel;

	const HeroMemory & memory = state.memory(&hero);
	const std::array<long long, 4> primaryWorth = {values.levelValue(hero), values.levelValue(hero), memory.powerValue, memory.knowledgeValue};
	for(size_t i = 0; i < reward.primary.size() && i < primaryWorth.size(); ++i)
		result += primaryWorth[i] * reward.primary[i];

	for(const auto & [skill, level] : reward.secondary)
		if(level > 0 && hero.getSecSkillLevel(skill) < 3)
		{
			const SkillHero data = values.skillHero(hero);
			if(skill.getNum() < SKILL_COUNT && (hero.getSecSkillLevel(skill) > 0 || wantsSkill(static_cast<Skill>(skill.getNum()), data)))
				result += values.secondarySkillValue(hero, skill);
		}

	if(reward.manaDiff > 0)
		result += static_cast<long long>(memory.knowledgeValue) * reward.manaDiff / 20;
	if(reward.manaPercentage >= 100)
		result += values.manaValue(hero, hero.manaLimit() * reward.manaPercentage / 100);

	const int movement = reward.movePoints + reward.movePercentage * hero.movementPointsLimit() / 100;
	if(movement > 0)
		result += movementRule(hero, movement / 2, cost);

	for(const auto & bonus : reward.heroBonuses)
	{
		if(bonus->type == BonusType::MORALE && bonus->val > 0)
			result += values.moraleValue(hero, bonus->val);
		else if(bonus->type == BonusType::LUCK && bonus->val > 0)
			result += values.luckValue(hero, bonus->val);
		else if(bonus->type == BonusType::MOVEMENT && bonus->val > 0)
			result += movementRule(hero, bonus->val / 2, cost);
	}

	for(const ArtifactID & artifact : reward.grantedArtifacts)
		result += artifact.hasValue() ? values.relicValue(*artifact.toArtifact()) : state.averageArtifact;
	for(const SpellID & spell : reward.spells)
		result += values.learningValue(hero, spell);
	for(const SpellID & scroll : reward.grantedScrolls)
		if(scroll.hasValue() && !hero.spellbookContainsSpell(scroll))
			result += values.spellWorth(hero, *scroll.toSpell());
	for(const auto & stack : reward.creatures)
		result += static_cast<long long>(stack.getType()->getAIValue()) * stack.getCount();
	for(const auto & stack : reward.takenCreatures)
		result -= static_cast<long long>(stack.getType()->getAIValue()) * stack.getCount();
	for(const ArtifactID & artifact : reward.takenArtifacts)
		if(artifact.hasValue())
			result -= values.relicValue(*artifact.toArtifact());
	if(reward.revealTiles)
		result += revealValue(hero.visitablePos(), reward.revealTiles->radius);
	return saturate(result);
}

int Objects::rewardableValue(const CGHeroInstance & hero, const CRewardableObject & object, int & cost)
{
	std::vector<ui32> available;
	if(hero.getOwner().isValidPlayer())
	{
		if(object.wasVisited(&hero))
			return 0;
		available = object.getAvailableRewards(&hero, Rewardable::EEventType::EVENT_FIRST_VISIT);
	}
	else
	{
		// a hero still waiting in a tavern: the game checks limits only for heroes of a player
		for(size_t i = 0; i < object.configuration.info.size(); ++i)
			if(object.configuration.info[i].visitType == Rewardable::EEventType::EVENT_FIRST_VISIT)
				available.push_back(static_cast<ui32>(i));
	}
	if(available.empty())
		return 0;

	const int original = cost;
	long long best = std::numeric_limits<int>::min();
	long long sum = 0;
	for(const ui32 index : available)
	{
		int reduced = original;
		const long long value = rewardValue(hero, object.configuration.info.at(index).reward, reduced);
		if(value > best)
		{
			best = value;
			cost = reduced;
		}
		sum += value;
		if(object.configuration.selectMode == Rewardable::SELECT_FIRST)
			break;
	}
	if(object.configuration.selectMode == Rewardable::SELECT_ALL)
		return saturate(sum);
	if(object.configuration.selectMode == Rewardable::SELECT_RANDOM)
		return saturate(sum / static_cast<long long>(available.size()));
	return saturate(best);
}

int Objects::heroValue(const CGHeroInstance & hero, const CGHeroInstance & other, int cost)
{
	if(hostile(other.getOwner()))
	{
		long long value = values.battleValue(hero, &other, other, other.getOwner(), nullptr);
		if(cost <= hero.movementPointsRemaining())
		{
			const auto it = state.bounty.find(other.id);
			const int bounty = it == state.bounty.end() ? 0 : it->second;
			value += static_cast<long long>((bounty + PREY) * hostility(other.getOwner()));
		}
		const CGTownInstance * town = other.getVisitedTown();
		if(!town)
			return saturate(value);
		if(value <= LETHAL_CUTOFF)
			return state.myTowns().empty() ? TOWNLESS_HERO_LOSS : saturate(value);
		return saturate(value + foreignTownValue(hero, *town, cost));
	}

	if(state.difficulty() == 0 || other.getOwner() != state.player)
		return 0;
	const int own = Values::skillSum(hero);
	const int theirs = Values::skillSum(other);
	if(own > theirs)
	{
		ArmySlots mine = values.army(hero);
		ArmySlots offered = values.army(other);
		const SwapResult swap = swapTroops(mine, offered, values.armyContext(&hero, true), own - theirs);
		if(cost >= hero.movementPointsLimit() && swap.growth < Values::worth(hero))
			return 0;
		return saturate(swap.value / 2);
	}
	if(theirs > own)
		return saturate(swapValue(other, hero, theirs - own));
	return 0;
}

int Objects::foreignTownValue(const CGHeroInstance & hero, const CGTownInstance & town, int cost)
{
	long long fight = 0;
	const CGHeroInstance * defender = town.getGarrisonHero();
	const CCreatureSet & army = defender ? static_cast<const CCreatureSet &>(*defender) : static_cast<const CCreatureSet &>(town);
	if(army.stacksCount() > 0)
		fight = values.battleValue(hero, defender, army, town.getOwner(), &town);
	if(fight <= LETHAL_CUTOFF)
		return state.myTowns().empty() ? TOWNLESS_TOWN_LOSS : saturate(fight);

	const ResourceSet income = town.dailyIncome();
	long long value = 3LL * values.resourceValue(income);

	const int day = state.cb->getCalendar().getDayOfWeek();
	const int movement = std::max(1, hero.movementPointsLimit());
	const bool nextWeek = day + (cost - hero.movementPointsRemaining()) / movement >= 7;
	for(size_t level = 0; level < town.creatures.size(); ++level)
	{
		const auto & [count, types] = town.creatures[level];
		if(types.empty())
			continue;
		long long n = count;
		if(nextWeek)
			n += town.getGrowthInfo(static_cast<int>(level)).totalGrowth();
		const CCreature * creature = types.back().toCreature();
		value += n * std::max(0, creature->getAIValue() - values.resourceValue(creature->getFullRecruitCost()));
	}
	value += static_cast<long long>(value * hostility(town.getOwner()));
	const auto towns = state.cb->getTownsInfo().size();
	int mapTowns = 0;
	for(const auto & [color, settings] : state.cb->getStartInfo()->playerInfos)
		mapTowns += state.game().howManyTowns(color);
	value += towns == 0 ? OBJECTIVE : OBJECTIVE / std::max(1, mapTowns);
	if(victory(EventCondition::CONTROL, town))
		value += OBJECTIVE;
	return saturate(value + fight);
}

int Objects::ownTownValue(const CGHeroInstance & hero, const CGTownInstance & town, int cost)
{
	long long result = 0;
	const CGHeroInstance * guard = town.getGarrisonHero();
	const CCreatureSet & garrison = guard ? static_cast<const CCreatureSet &>(*guard) : static_cast<const CCreatureSet &>(town);

	if(town.getOwner() == state.player)
	{
		ArmySlots army = values.army(hero);
		ArmySlots neighbour = values.army(garrison);
		const SwapResult swap = swapTroops(army, neighbour, values.armyContext(&hero, true),
			std::max(1, Values::skillSum(hero) - (guard ? Values::skillSum(*guard) : 0)));
		const Recruitment recruits = planRecruitment(values, &hero, army, dwellingOffers(town), state.self().resources, true, true);
		long long value = swap.value / 2 + recruits.value;
		if(cost >= 400 && swap.growth < Values::worth(hero) / 3 && recruits.value < Values::worth(hero) / 3)
			value = 0;
		result += value;

		if(hero.hasArt(ArtifactID::GRAIL) && !town.hasBuilt(BuildingID::GRAIL))
		{
			bool buildVictory = false;
			bool here = false;
			for(const auto & event : state.cb->getMapHeader()->triggeredEvents)
				if(event.effect.type == EventEffect::VICTORY)
					event.trigger.test([&](const EventCondition & condition)
					{
						if(condition.condition == EventCondition::HAVE_BUILDING && condition.objectType.as<BuildingID>() == BuildingID::GRAIL)
						{
							buildVictory = true;
							here = here || condition.objectID == town.id;
						}
						return false;
					});
			if(!buildVictory)
				result += values.relicValue(*ArtifactID(ArtifactID::GRAIL).toArtifact());
			else if(here)
				result += OBJECTIVE;
		}
		for(const auto & event : state.cb->getMapHeader()->triggeredEvents)
			if(event.effect.type == EventEffect::VICTORY)
				event.trigger.test([&](const EventCondition & condition)
				{
					if(condition.condition == EventCondition::TRANSPORT && condition.objectID == town.id && hero.hasArt(condition.objectType.as<ArtifactID>()))
						result += OBJECTIVE;
					return false;
				});
		// Legion parts left with the garrison hero raise the growth
		if(guard && guard != &hero)
			for(const auto & [position, slot] : hero.artifactsWorn)
				if(!slot.locked && slot.getArt() && slot.getArt()->hasBonusOfType(BonusType::CREATURE_GROWTH))
					result += values.artifactValue(*guard, *slot.getArt()->getType());
		if(state.difficulty() > 0 && state.myHeroes().size() > 1 && (!guard || Values::skillSum(*guard) * 5 / 4 < Values::skillSum(hero))
			&& guardsObjective(state, hero, town))
			result += OBJECTIVE;

		const auto threat = state.threats.find(town.id);
		if(threat != state.threats.end() && threat->second > 0)
			result += victory(EventCondition::CONTROL, town) ? OBJECTIVE : OBJECTIVE / std::max<size_t>(1, state.myTowns().size());
	}

	// what the visit itself brings
	for(const auto & [id, building] : town.getTown()->buildings)
	{
		if(!town.hasBuilt(id))
			continue;
		if(building->marketModes.count(EMarketMode::RESOURCE_SKILL))
		{
			for(const auto & item : town.availableItemsIds(EMarketMode::RESOURCE_SKILL))
				if(const SecondarySkill skill = item.as<SecondarySkill>(); skill.hasValue() && hero.canLearnSkill(skill) && hero.getSecSkillLevel(skill) == 0)
					result += std::max(0, values.secondarySkillValue(hero, skill));
		}
	}
	for(const auto & rewarding : town.rewardableBuildings)
	{
		if(!hero.getOwner().isValidPlayer() || rewarding.second->wasVisited(&hero))
			continue;
		for(const auto & info : rewarding.second->configuration.info)
		{
			if(info.visitType != Rewardable::EEventType::EVENT_FIRST_VISIT)
				continue;
			const Rewardable::Reward & reward = info.reward;
			if(!reward.primary.empty() && reward.primary.size() > 3)
			{
				result += reward.primary[3] * state.memory(&hero).knowledgeValue + reward.primary[2] * state.memory(&hero).powerValue;
				result += (reward.primary[0] + reward.primary[1]) * values.levelValue(hero);
			}
			if(reward.heroExperience > 0)
				result += values.experience(hero, reward.heroExperience);
		}
	}
	if(town.hasBuilt(BuildingID::MAGES_GUILD_1))
	{
		if(!hero.hasSpellbook())
		{
			if(state.self().resources[EGameResID::GOLD] >= 500)
				result += 1000;
		}
		else
		{
			for(const auto & level : town.spells)
				for(const SpellID & spell : level)
					if(!hero.spellbookContainsSpell(spell) && spell.toSpell()->getLevel() <= town.mageGuildLevel())
						result += values.learningValue(hero, spell);
		}
	}
	return saturate(result);
}

int Objects::countOf(MapObjectID type) const
{
	int result = 0;
	for(const auto & object : state.game().getMap().objects)
		if(object && object->ID == type)
			++result;
	return std::max(1, result);
}

int Objects::guardsValue(const CGHeroInstance & hero, const std::vector<CStackBasicDescriptor> & stacks) const
{
	CCreatureSet guards;
	int slot = 0;
	for(const auto & stack : stacks)
		if(slot < 7)
			guards.setCreature(SlotID(slot++), stack.getId(), stack.getCount());
	return slot == 0 ? 0 : values.battleValue(hero, nullptr, guards, PlayerColor::NEUTRAL, nullptr);
}

long long Objects::hillFortGain(const CGHeroInstance & hero) const
{
	static constexpr std::array<double, 7> GOLD_FACTOR = {0, 0.25, 0.5, 0.75, 1, 1, 1};
	ResourceSet funds = state.self().resources;
	long long gain = 0;
	for(const auto & [slot, stack] : hero.Slots())
	{
		const CCreature * present = stack->getCreature();
		if(present->upgrades.empty())
			continue;
		const CCreature * upgraded = present->upgrades.begin()->toCreature();
		const double factor = GOLD_FACTOR.at(std::clamp(present->getLevel(), 1, 7) - 1);
		ResourceSet price;
		for(int r = 0; r < 7; ++r)
		{
			const GameResID id(r);
			const int difference = std::max(0, upgraded->getFullRecruitCost()[id] - present->getFullRecruitCost()[id]);
			price[id] = static_cast<int>(difference * factor) * stack->getCount();
		}
		if(!funds.canAfford(price))
			continue;
		funds -= price;
		gain += static_cast<long long>(upgraded->getAIValue() - present->getAIValue()) * stack->getCount();
	}
	return gain;
}

int Objects::visitWorth(const CGHeroInstance & hero, const CGObjectInstance & object, int & cost)
{
	const PlayerColor owner = object.getOwner();
	const bool ours = owner == state.player;
	const bool allied = owner.isValidPlayer() && !hostile(owner);
	const auto resource = [&](EGameResID id, int amount) { return values.resource(GameResID(id), amount); };
	const auto gold = [&](int amount) { return values.goldValue(amount); };
	const auto visited = [&](bool byHero)
	{
		const auto * rewardable = dynamic_cast<const CRewardableObject *>(&object);
		if(!rewardable)
			return false;
		return byHero && hero.getOwner().isValidPlayer() ? rewardable->wasVisited(&hero) : rewardable->wasVisited(state.player);
	};
	const int art = std::max(ARTIFACT_MINIMUM, state.averageArtifact);
	const bool fullBackpack = hero.artifactsInBackpack.size() >= 64;

	switch(object.ID.toEnum())
	{
	case Obj::HERO:
		return heroValue(hero, static_cast<const CGHeroInstance &>(object), cost);
	case Obj::TOWN:
	{
		const auto & town = static_cast<const CGTownInstance &>(object);
		if(ours || allied)
			return ownTownValue(hero, town, cost);
		return foreignTownValue(hero, town, cost);
	}
	case Obj::MONSTER:
		return fightValue(hero, object);
	case Obj::GARRISON:
	case Obj::GARRISON2:
	{
		const auto & garrison = static_cast<const CGGarrison &>(object);
		if(ours && garrison.removableUnits)
			return saturate(swapValue(hero, garrison, Values::skillSum(hero)));
		return ours || allied ? 0 : fightValue(hero, object);
	}
	case Obj::MINE:
	case Obj::ABANDONED_MINE:
	{
		if(ours || allied)
			return 0;
		const auto & mine = static_cast<const CGMine &>(object);
		const int fight = fightValue(hero, object);
		if(fight <= LETHAL_CUTOFF)
			return fight;
		const int daily = static_cast<int>(mine.producedQuantity);
		long long value = values.resource(mine.producedResource, 2 * daily);
		value = static_cast<long long>(static_cast<double>(value) * (1 + hostility(owner)));
		if(victory(EventCondition::CONTROL, object))
			value += OBJECTIVE / countOf(Obj::MINE);
		return saturate(value + fight);
	}
	case Obj::CREATURE_GENERATOR1:
	case Obj::CREATURE_GENERATOR2:
	case Obj::CREATURE_GENERATOR3:
	case Obj::CREATURE_GENERATOR4:
	case Obj::REFUGEE_CAMP:
	{
		if(allied && !ours)
			return 0;
		const auto & dwelling = static_cast<const CGDwelling &>(object);
		int fight = 0;
		if(!ours)
		{
			fight = fightValue(hero, object);
			if(fight <= LETHAL_CUTOFF)
				return fight;
		}
		const Recruitment recruits = planRecruitment(values, &hero, values.army(hero), dwellingOffers(dwelling), state.self().resources, true, false);
		long long value = recruits.value;
		long long growth = 0;
		for(const Purchase & purchase : recruits.purchases)
			growth += static_cast<long long>(purchase.count) * purchase.offer.creature.toEntity(LIBRARY)->getAIValue();
		if(ours && cost >= 400 && growth < Values::worth(hero) / 3)
			value = 0;
		const bool neutralCreature = !dwelling.creatures.empty() && !dwelling.creatures.front().second.empty()
			&& !dwelling.creatures.front().second.front().toEntity(LIBRARY)->getFactionID().hasValue();
		if(!ours && !neutralCreature && victory(EventCondition::CONTROL, object))
			value += OBJECTIVE / countOf(object.ID);
		return saturate(value + fight);
	}
	case Obj::LIGHTHOUSE:
	case Obj::SHIPYARD:
		return ours || allied ? 0 : 1000;
	case Obj::RESOURCE:
	{
		const auto & pile = static_cast<const CGResource &>(object);
		return saturate(static_cast<long long>(values.resource(pile.resourceID(), static_cast<int>(pile.getAmount())))
			+ (pile.stacksCount() > 0 ? fightValue(hero, object) : 0));
	}
	case Obj::ARTIFACT:
	{
		const auto & found = static_cast<const CGArtifact &>(object);
		if(fullBackpack)
			return 0;
		const CArtifactInstance * instance = found.getArtifactInstance();
		const int worth = instance ? std::max(ARTIFACT_MINIMUM, values.relicValue(*instance->getType())) : art;
		return saturate(static_cast<long long>(worth) + (found.stacksCount() > 0 ? fightValue(hero, object) : 0));
	}
	case Obj::SPELL_SCROLL:
	{
		if(fullBackpack)
			return 0;
		const auto & scroll = static_cast<const CGArtifact &>(object);
		int value = 10 + (scroll.stacksCount() > 0 ? fightValue(hero, object) : 0);
		const CArtifactInstance * instance = scroll.getArtifactInstance();
		if(instance && instance->getScrollSpellID().hasValue() && !hero.spellbookContainsSpell(instance->getScrollSpellID()))
			value += values.spellWorth(hero, *instance->getScrollSpellID().toSpell());
		return value;
	}
	case Obj::TREASURE_CHEST:
		return std::max(values.experience(hero, 160), gold(320)) + std::max(values.experience(hero, 320), gold(480))
			+ std::max(values.experience(hero, 465), gold(620)) + art / 20;
	case Obj::CAMPFIRE:
		if(const auto * fire = dynamic_cast<const CRewardableObject *>(&object))
			return rewardableValue(hero, *fire, cost);
		return saturate(500LL * gold(1) + 5LL * state.prices.average);
	case Obj::FLOTSAM:
		return gold(175) + resource(EGameResID::WOOD, 5);
	case Obj::SEA_CHEST:
		return gold(1200) + (fullBackpack ? 0 : art / 10);
	case Obj::SHIPWRECK_SURVIVOR:
		return fullBackpack ? 0 : art;
	case Obj::CORPSE:
		return visited(false) ? 0 : fullBackpack ? gold(200) : art / 5;
	case Obj::LEAN_TO:
		return visited(false) ? 0 : averageResource(3, 1);
	case Obj::WAGON:
		return visited(false) ? 0 : art * 2 / 5 + averageResource(7, 4);
	case Obj::WARRIORS_TOMB:
		return visited(false) || fullBackpack ? 0 : art;
	case Obj::WINDMILL:
		return visited(false) ? 0 : averageResource(9, 2);
	case Obj::WATER_WHEEL:
		return visited(false) ? 0 : gold(1000);
	case Obj::MYSTICAL_GARDEN:
		return visited(false) ? 0 : (gold(500) + resource(EGameResID::GEMS, 5)) / 2;
	case Obj::LEARNING_STONE:
		return visited(true) ? 0 : values.experience(hero, 1000);
	case Obj::SCHOLAR:
		return values.levelValue(hero);
	case Obj::TREE_OF_KNOWLEDGE:
	{
		if(visited(true))
			return 0;
		const int level = values.levelValue(hero);
		const auto * tree = dynamic_cast<const CRewardableObject *>(&object);
		if(tree && tree->wasScouted(state.player) && !tree->configuration.info.empty())
		{
			// the price is known after a visit: free, gold or gems
			ResourceSet price;
			for(int r = 0; r < 7; ++r)
				price[GameResID(r)] = std::max(0, -tree->configuration.info.front().reward.resources[GameResID(r)]);
			return state.self().resources.canAfford(price) ? level - values.resourceValue(price) : 0;
		}
		return level - std::min((gold(2000) + resource(EGameResID::GEMS, 10)) / 3, level * 2 / 3);
	}
	case Obj::SCHOOL_OF_WAR:
		if(visited(true) || state.self().resources[EGameResID::GOLD] < 1000)
			return 0;
		return values.levelValue(hero) - gold(1000);
	case Obj::SCHOOL_OF_MAGIC:
		if(visited(true) || state.self().resources[EGameResID::GOLD] < 1000)
			return 0;
		return std::max(state.memory(&hero).powerValue, state.memory(&hero).knowledgeValue) - gold(1000);
	case Obj::LIBRARY_OF_ENLIGHTENMENT:
		if(visited(true) || static_cast<int>(hero.level) + 2 * hero.getSecSkillLevel(SecondarySkill::DIPLOMACY) < 10)
			return 0;
		return saturate(Values::worth(hero) * 4 / 40 + 2 * state.memory(&hero).powerValue + 2 * state.memory(&hero).knowledgeValue);
	case Obj::MAGIC_WELL:
	case Obj::MAGIC_SPRING:
	{
		const bool spring = object.ID == Obj::MAGIC_SPRING;
		if(visited(true))
			return 0;
		// a long detour is not worth it while he is heading elsewhere
		const int3 target = state.memory(&hero).target;
		if(cost > 300 && target.x >= 0)
		{
			const auto at = state.game().getVisitableObjs(target);
			if(at.empty() || (at.back()->ID != Obj::MAGIC_WELL && at.back()->ID != Obj::MAGIC_SPRING))
				return 0;
		}
		return values.manaValue(hero, hero.manaLimit() * (spring ? 2 : 1));
	}
	case Obj::STABLES:
	{
		long long value = values.horsesValue(hero);
		if(!visited(true))
		{
			const int granted = 400 * (8 - state.cb->getCalendar().getDayOfWeek()) / 2;
			if(cost < granted)
			{
				cost = 0;
				value += 10000;
			}
			else
			{
				cost -= granted;
				value += 50;
			}
		}
		return saturate(value);
	}
	case Obj::BLACK_MARKET:
	{
		if(fullBackpack)
			return 0;
		long long value = 0;
		const auto & market = static_cast<const CGBlackMarket &>(object);
		for(const auto & artifact : market.availableItemsIds(EMarketMode::RESOURCE_ARTIFACT))
		{
			const CArtifact * definition = artifact.as<ArtifactID>().toArtifact();
			if(!definition)
				continue;
			const int price = static_cast<int>(definition->getPrice() / artifactMarketEfficiency(5));
			if(state.self().resources[EGameResID::GOLD] >= price)
				value += std::max(0, values.relicValue(*definition) - gold(price));
		}
		return saturate(value);
	}
	case Obj::WAR_MACHINE_FACTORY:
	{
		if(state.difficulty() == 0)
			return 0;
		long long value = 0;
		const auto & dwelling = static_cast<const CGDwelling &>(object);
		for(const Offer & offer : dwellingOffers(dwelling))
		{
			const ResourceSet price = offer.creature.toCreature()->getFullRecruitCost();
			const ArtifactID machine = offer.creature.toCreature()->warMachine;
			if(!machine.hasValue() || hero.hasArt(machine) || !state.self().resources.canAfford(price))
				continue;
			const int worth = values.artifactValue(hero, *machine.toArtifact());
			value += std::max(0, worth - (cost <= 500 ? 0 : values.resourceValue(price)));
		}
		return saturate(value);
	}
	case Obj::HILL_FORT:
	{
		const long long gain = hillFortGain(hero);
		if(cost > HILL_FORT_DETOUR && 3 * gain < troopWorth(values.army(hero)))
			return 0;
		return saturate(gain);
	}
	case Obj::PRISON:
	{
		if(static_cast<int>(state.myHeroes().size()) >= 8)
			return 0;
		const auto & prisoner = static_cast<const CGHeroInstance &>(object);
		return saturate(Values::worth(prisoner) + gold(2500));
	}
	case Obj::KEYMASTER:
		return object.wasVisited(state.player) ? 0 : 5000;
	case Obj::OBELISK:
	{
		const auto & obelisk = static_cast<const CGObelisk &>(object);
		// nothing to learn without a buried Grail or once the guess is right
		const int3 grail = state.game().getMap().grailPos;
		if(obelisk.wasVisited(state.player) || !state.cb->isInTheMap(grail) || (state.grailGuess && *state.grailGuess == grail))
			return 0;
		const int count = std::max<int>(1, state.game().getMap().obeliskCount);
		return values.relicValue(*ArtifactID(ArtifactID::GRAIL).toArtifact()) / count;
	}
	case Obj::HUT_OF_MAGI:
		return state.hutValue;
	case Obj::REDWOOD_OBSERVATORY:
	case Obj::PILLAR_OF_FIRE:
		return revealValue(object.visitablePos(), 20);
	case Obj::SEER_HUT:
	{
		const auto * source = object.asQuestSource();
		const Quest * quest = source ? source->getActiveQuest() : nullptr;
		const auto * rewardable = dynamic_cast<const CRewardableObject *>(&object);
		if(!quest || !rewardable || rewardable->configuration.info.empty())
			return 0;
		int unused = cost;
		const int reward = rewardValue(hero, rewardable->configuration.info.front().reward, unused);
		if(!object.wasVisited(state.player))
			return std::max(20, reward);
		if(!hero.getOwner().isValidPlayer() || !quest->checkQuest(&hero))
			return 0;
		long long price = 0;
		for(const ArtifactID & artifact : quest->mission.artifacts)
			price += values.relicValue(*artifact.toArtifact());
		for(const auto & stack : quest->mission.creatures)
			price += static_cast<long long>(stack.getType()->getAIValue()) * stack.getCount();
		price += values.resourceValue(quest->mission.resources);
		return saturate(reward - price);
	}
	case Obj::SIRENS:
	{
		if(visited(true))
			return 0;
		long long lostValue = 0;
		long long lostHealth = 0;
		for(const auto & [slot, stack] : hero.Slots())
		{
			const int lost = stack->getCount() > 1 ? stack->getCount() * 3 / 10 : 0;
			lostValue += static_cast<long long>(lost) * stack->getCreature()->getAIValue();
			lostHealth += static_cast<long long>(lost) * stack->getMaxHealth();
		}
		return saturate(values.experience(hero, lostHealth) - lostValue * (Values::skillSum(hero) + 40) / 40);
	}
	case Obj::FOUNTAIN_OF_FORTUNE:
	case Obj::IDOL_OF_FORTUNE:
		// the original forgets to scale the share of the army value, so these are never sought
		return 0;
	case Obj::CLOVER_FIELD:
	{
		if(visited(true) || cost > hero.movementPointsRemaining() || cost + 200 < hero.movementPointsRemaining())
			return 0;
		cost = hero.movementPointsRemaining();
		return values.luckValue(hero, 2);
	}
	case Obj::UNIVERSITY:
	{
		const auto * university = dynamic_cast<const IMarket *>(&object);
		if(!university || state.self().resources[EGameResID::GOLD] < 2000 || static_cast<int>(hero.secSkills.size()) >= 8)
			return 0;
		const SkillHero data = values.skillHero(hero);
		long long value = 0;
		for(const auto & item : university->availableItemsIds(EMarketMode::RESOURCE_SKILL))
		{
			const SecondarySkill skill = item.as<SecondarySkill>();
			if(skill.hasValue() && skill.getNum() < SKILL_COUNT && hero.getSecSkillLevel(skill) == 0 && data.learnable[skill.getNum()]
				&& wantsSkill(static_cast<Skill>(skill.getNum()), data))
				value += values.secondarySkillValue(hero, skill);
		}
		return saturate(value);
	}
	case Obj::PYRAMID:
	{
		const auto * pyramid = dynamic_cast<const CRewardableObject *>(&object);
		if(!pyramid || (pyramid->wasScouted(state.player) && pyramid->wasVisited(state.player)) || pyramid->configuration.info.empty())
			return 0;
		const auto & guards = pyramid->configuration.info.front().reward.guards;
		const int fight = guardsValue(hero, guards);
		if(fight <= LETHAL_CUTOFF)
			return fight;
		long long sum = 0;
		int count = 0;
		if(hero.getSecSkillLevel(SecondarySkill::WISDOM) >= 3)
			for(const auto & spell : LIBRARY->spellh->getObjects())
				if(spell && spell->getLevel() == 5 && state.game().isAllowed(spell->getId()))
				{
					sum += values.learningValue(hero, spell->getId());
					++count;
				}
		return saturate(fight + (count > 0 ? sum / count : 0));
	}
	case Obj::WITCH_HUT:
	{
		const auto * hut = dynamic_cast<const CRewardableObject *>(&object);
		if(hut && !hut->wasScouted(state.player))
			return values.levelValue(hero);
		break;
	}
	case Obj::ALTAR_OF_SACRIFICE:
	case Obj::CARTOGRAPHER:
	case Obj::TAVERN:
	case Obj::TRADING_POST:
	case Obj::TRADING_POST_SNOW:
	case Obj::DEN_OF_THIEVES:
	case Obj::FREELANCERS_GUILD:
	case Obj::SANCTUARY:
	case Obj::SIGN:
	case Obj::OCEAN_BOTTLE:
	case Obj::BOAT:
		return 0;
	default:
		break;
	}

	// everything else is valued by the rewards the game would give
	if(const auto * rewardable = dynamic_cast<const CRewardableObject *>(&object))
	{
		const bool temporary = object.ID == Obj::BUOY || object.ID == Obj::TEMPLE || object.ID == Obj::FAERIE_RING
			|| object.ID == Obj::MERMAID || object.ID == Obj::CLOVER_FIELD;
		if(temporary && cost > hero.movementPointsRemaining())
			return 0;
		return rewardableValue(hero, *rewardable, cost);
	}
	return 0;
}

}
