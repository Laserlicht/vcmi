/*
 * Kingdom.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "Kingdom.h"

#include "../../../../lib/gameState/UpgradeInfo.h"

#include "../../core/kingdom/Targeting.h"
#include "../ArtifactReader.h"

#include "../../../../lib/CPlayerState.h"
#include "../../../../lib/CCreatureHandler.h"
#include "../../../../lib/GameLibrary.h"
#include "../../../../lib/StartInfo.h"
#include "../../../../lib/battle/QuickBattleSetup.h"
#include "../../../../lib/callback/CCallback.h"
#include "../../../../lib/entities/artifact/CArtHandler.h"
#include "../../../../lib/entities/artifact/CArtifact.h"
#include "../../../../lib/entities/building/CBuilding.h"
#include "../../../../lib/entities/faction/CTown.h"
#include "../../../../lib/entities/faction/CTownHandler.h"
#include "../../../../lib/entities/hero/CHeroClass.h"
#include "../../../../lib/gameState/CGameState.h"
#include "../../../../lib/mapObjects/CGDwelling.h"
#include "../../../../lib/mapObjects/CGHeroInstance.h"
#include "../../../../lib/mapObjects/CGTownInstance.h"
#include "../../../../lib/mapping/CMapHeader.h"
#include "../../../../lib/networkPacks/TradeItem.h"

namespace classicai
{

namespace
{
constexpr int HERO_PRICE = 2500;
constexpr int BOUNTY = 5000000;
constexpr int UNIVERSITY_FEE = 2000;
constexpr int BOOK_PRICE = 500;
constexpr int ENEMY_REACH = 800;

CreatureID topCreature(const std::pair<uint32_t, std::vector<CreatureID>> & dwelling)
{
	return dwelling.second.empty() ? CreatureID(CreatureID::NONE) : dwelling.second.back();
}
}

Resources toResources(const ResourceSet & set)
{
	Resources result{};
	for(int r = 0; r < 7; ++r)
		result[r] = set[GameResID(r)];
	return result;
}

Resources Kingdom::stock() const
{
	return toResources(state.self().resources);
}

bool Kingdom::canAfford(const Resources & cost) const
{
	const Resources have = stock();
	for(int r = 0; r < 7; ++r)
		if(cost[r] > have[r])
			return false;
	return true;
}

Resources Kingdom::incomeOf(const PlayerState & player)
{
	Resources result{};
	for(const auto * object : player.getOwnedObjects())
	{
		const auto * ownable = object->asOwnable();
		if(!ownable)
			continue;
		const ResourceSet income = ownable->dailyIncome();
		for(int r = 0; r < 7; ++r)
			result[r] += income[GameResID(r)];
	}
	return result;
}

Resources Kingdom::dailyIncome() const
{
	return incomeOf(state.self());
}

std::vector<const CGTownInstance *> Kingdom::buildableMarkets() const
{
	std::vector<const CGTownInstance *> result;
	const Resources income = dailyIncome();
	const bool woodShort = state.self().resources[EGameResID::WOOD] < 5 && income[0] <= 0;
	if(woodShort || income[0] <= 0)
		return result;
	for(const auto * town : state.myTowns())
		if(!town->hasBuilt(BuildingID::MARKETPLACE) && town->built < 1
			&& state.cb->canBuildStructure(town, BuildingID::MARKETPLACE) == EBuildingState::ALLOWED)
			result.push_back(town);
	return result;
}

int Kingdom::marketCount(bool possible) const
{
	int count = 0;
	for(const auto * town : state.myTowns())
		if(town->hasBuilt(BuildingID::MARKETPLACE))
			++count;
	if(possible)
		count += static_cast<int>(buildableMarkets().size());
	return std::min(count, 10);
}

Resources Kingdom::demandOf(const PlayerState & player, int & couldTrade) const
{
	// the highest amount a single open project asks for, plus three creature pools
	Resources demand{};
	std::map<CreatureID, long long> waiting;
	const auto towns = player.getTowns();
	const bool hasCapitol = std::any_of(towns.begin(), towns.end(), [](const CGTownInstance * town) { return town->hasCapitol(); });
	const int day = state.cb->getCalendar().getDayOfWeek();

	for(const auto * town : towns)
	{
		if(town->getTown()->buildings.count(BuildingID::MARKETPLACE))
			++couldTrade;
		for(const auto & [id, building] : town->getTown()->buildings)
		{
			if(town->hasBuilt(id) || id == BuildingID::GRAIL || (id == BuildingID::CAPITOL && hasCapitol))
				continue;
			const EBuildingState buildState = state.game().canBuildStructure(town, id);
			if(buildState != EBuildingState::ALLOWED && buildState != EBuildingState::NO_RESOURCES && buildState != EBuildingState::CANT_BUILD_TODAY)
				continue;
			const Resources cost = toResources(building->resources);
			for(int r = 0; r < 7; ++r)
				demand[r] = std::max(demand[r], cost[r]);
		}

		for(size_t level = 0; level < town->creatures.size(); ++level)
		{
			const CreatureID creature = topCreature(town->creatures[level]);
			if(!creature.hasValue())
				continue;
			long long count = town->creatures[level].first;
			if(day >= 5)
				count += town->getGrowthInfo(static_cast<int>(level)).totalGrowth();
			waiting[creature] += count;
		}
	}

	std::vector<std::pair<long long, CreatureID>> pools;
	for(const auto & [creature, count] : waiting)
		pools.emplace_back(count * creature.toEntity(LIBRARY)->getAIValue(), creature);
	std::sort(pools.begin(), pools.end(), [](const auto & a, const auto & b)
	{
		return a.first != b.first ? a.first > b.first : a.second.getNum() < b.second.getNum();
	});
	for(size_t i = 0; i < std::min<size_t>(3, pools.size()); ++i)
	{
		const Resources cost = toResources(pools[i].second.toCreature()->getFullRecruitCost());
		for(int r = 0; r < 7; ++r)
			demand[r] += static_cast<int>(std::min<long long>(cost[r] * waiting[pools[i].second], 100000000));
	}
	return demand;
}

void Kingdom::updatePrices()
{
	const Resources income = dailyIncome();
	const Resources have = stock();
	Resources supply{};
	for(int r = 0; r < 7; ++r)
		supply[r] = have[r] + 2 * income[r];

	int couldTrade = 0;
	const Resources demand = demandOf(state.self(), couldTrade);
	state.prices = resourcePrices(supply, demand, couldTrade);
}

void Kingdom::updateReserve()
{
	state.reserve = {};
	for(const auto * town : state.myTowns())
	{
		std::vector<WaitingStack> waiting;
		for(const auto & dwelling : town->creatures)
		{
			const CreatureID creature = topCreature(dwelling);
			if(!creature.hasValue() || dwelling.first == 0)
				continue;
			waiting.push_back({static_cast<int>(dwelling.first), creature.toEntity(LIBRARY)->getAIValue(), toResources(creature.toCreature()->getFullRecruitCost())});
		}
		const Resources needed = townReserve(std::move(waiting));
		for(int r = 0; r < 7; ++r)
			state.reserve[r] = std::max(state.reserve[r], needed[r]);
	}
}

void Kingdom::lowerReserve()
{
	const Resources income = dailyIncome();
	for(int r = 0; r < 7; ++r)
		state.reserve[r] = std::max(0, state.reserve[r] - income[r]);
}

void Kingdom::updateAverageArtifact()
{
	long long sum = 0;
	int count = 0;
	for(const auto & artifact : LIBRARY->arth->getObjects())
	{
		// ordinary artifacts that can appear in this game
		if(!artifact || artifact->getId() == ArtifactID::GRAIL || artifact->getId() == ArtifactID::SPELL_SCROLL
			|| artifact->getId() == ArtifactID::SPELLBOOK || artifact->isBig() || artifact->getPrice() == 0
			|| !state.game().isAllowed(artifact->getId()))
			continue;
		sum += values.relicValue(*artifact);
		++count;
	}
	state.averageArtifact = count > 0 ? static_cast<int>(sum / count) : 0;
}

// ---- trading ----------------------------------------------------------------------------------

bool Kingdom::tradeFor(const Resources & cost, int units, bool dryRun)
{
	const CGTownInstance * market = nullptr;
	for(const auto * town : state.myTowns())
		if(town->hasBuilt(BuildingID::MARKETPLACE))
			market = town;

	const auto plan = [&](int markets)
	{
		TradeInput in;
		in.cost = cost;
		in.units = units;
		in.stock = stock();
		in.reserve = state.reserve;
		const Resources income = dailyIncome();
		for(int r = 0; r < 7; ++r)
			in.supply[r] = in.stock[r] + 2 * income[r];
		// what is not spare for demand is not traded away
		int couldTrade = 0;
		in.demand = demandOf(state.self(), couldTrade);
		in.markets = markets;
		in.rate = [&](int give, int get, int)
		{
			int price = 0;
			int batch = 0;
			if(market)
				market->getOffer(give, get, price, batch, EMarketMode::RESOURCE_RESOURCE);
			else
			{
				// the rates a single marketplace built now would give
				const double value = static_cast<double>(MARKET_WEIGHT[get]) / (MARKET_WEIGHT[give] * marketEfficiency(markets));
				price = static_cast<int>(value + 0.999);
				batch = 1;
			}
			return std::make_pair(price, batch);
		};
		return planTrade(in);
	};

	std::vector<Trade> trades = plan(marketCount(true));
	if(dryRun)
		return !trades.empty();
	if(trades.empty())
		return false;

	bool builtMarket = false;
	for(const auto * town : buildableMarkets())
	{
		if(!canAfford(toResources(town->getTown()->buildings.at(BuildingID::MARKETPLACE)->resources)))
			continue;
		if(build(*town, BuildingID::MARKETPLACE))
		{
			builtMarket = true;
			market = town;
		}
	}
	if(!market)
		return builtMarket;

	trades = plan(marketCount(false));
	for(const Trade & trade : trades)
	{
		if(state.self().resources[GameResID(trade.give)] < trade.amount)
			continue;
		state.cb->trade(market->id, EMarketMode::RESOURCE_RESOURCE, GameResID(trade.give), GameResID(trade.get), trade.amount, nullptr);
		afterAction();
	}
	updatePrices();
	return builtMarket;
}

// ---- armies -----------------------------------------------------------------------------------

void Kingdom::exchangeArmies(const CGHeroInstance & hero, const CArmedInstance & neighbour, int skillLead)
{
	ArmySlots own = values.army(hero);
	ArmySlots other = values.army(neighbour);
	const SwapResult swap = swapTroops(own, other, values.armyContext(&hero, true), skillLead);

	perform(hero, neighbour, swap.moves);
	arrange(hero, &hero);
}

void Kingdom::perform(const CArmedInstance & army, const CArmedInstance & neighbour, const std::vector<ArmyMove> & moves)
{
	// a hero keeps one stack, so a move that would leave none waits for the move that brings the replacement
	std::vector<ArmyMove> waiting = moves;
	bool progress = true;
	while(progress && !waiting.empty())
	{
		progress = false;
		for(auto it = waiting.begin(); it != waiting.end();)
		{
			const CArmedInstance & from = it->fromNeighbour ? neighbour : army;
			const CArmedInstance & to = it->toNeighbour ? neighbour : army;
			const SlotID source(it->source);
			if(!from.hasStackAtSlot(source))
			{
				it = waiting.erase(it);
				continue;
			}
			const int present = from.getStackCount(source);
			const bool whole = it->count >= present;
			SlotID destination(it->destination);
			if(to.hasStackAtSlot(destination) && to.getCreature(destination) != from.getCreature(source))
			{
				destination = to.getFreeSlot();
				for(const auto & [slot, stack] : to.Slots())
					if(stack->getCreature() == from.getCreature(source))
						destination = slot;
			}
			if(destination == SlotID() || (whole && &from != &to && from.stacksCount() <= 1 && from.needsLastStack()))
			{
				++it;
				continue;
			}

			if(!to.hasStackAtSlot(destination))
			{
				if(whole)
					state.cb->swapCreatures(&from, &to, source, destination);
				else
					state.cb->splitStack(&from, &to, source, destination, it->count);
			}
			else if(whole)
				state.cb->mergeStacks(&from, &to, source, destination);
			else
				state.cb->splitStack(&from, &to, source, destination, to.getStackCount(destination) + it->count);
			afterAction();
			progress = true;
			it = waiting.erase(it);
		}
	}
}

void Kingdom::arrange(const CArmedInstance & army, const CGHeroInstance * hero)
{
	// the order of the specification 6.6 against an enemy that is not known yet
	quickbattle::ArrangeInput input;
	input.ownStrength = quickbattle::heroStrength(hero);
	quickbattle::Army slots = quickbattle::armyFromGame(army);
	for(const auto & operation : quickbattle::arrangeArmy(slots, input))
	{
		const SlotID from(operation.from);
		const SlotID to(operation.to);
		if(!army.hasStackAtSlot(from))
			continue;
		switch(operation.kind)
		{
		case quickbattle::ArmyOperation::Kind::MERGE:
			if(army.hasStackAtSlot(to))
				state.cb->mergeStacks(&army, &army, from, to);
			break;
		case quickbattle::ArmyOperation::Kind::SPLIT:
			state.cb->splitStack(&army, &army, from, to, operation.count);
			break;
		case quickbattle::ArmyOperation::Kind::SWAP:
			state.cb->swapCreatures(&army, &army, from, to);
			break;
		}
		afterAction();
	}
}

void Kingdom::tradeForRecruits(const CGDwelling & dwelling)
{
	// the funds count as if everything spare was sold first
	for(const Offer & offer : Objects::dwellingOffers(dwelling))
		if(!offer.free && offer.creature.hasValue())
			tradeFor(toResources(offer.creature.toCreature()->getFullRecruitCost()), offer.count);
}

void Kingdom::recruitAt(const CGDwelling & dwelling, const CArmedInstance & destination, const CGHeroInstance * hero, int morale, bool trade)
{
	const bool inTown = dwelling.ID == Obj::TOWN;
	std::set<int> bought;
	for(int round = 0; round < 16; ++round)
	{
		std::vector<Offer> offers = Objects::dwellingOffers(dwelling);
		ResourceSet funds = state.self().resources;
		if(trade)
		{
			tradeForRecruits(dwelling);
			funds = state.self().resources;
		}

		ArmySlots army = values.army(destination);
		ArmyContext context = values.armyContext(hero, true);
		if(morale >= 0)
			context.heroMorale = morale;
		const Recruitment plan = planRecruitment(values, hero, army, offers, funds, !inTown, true);
		if(plan.purchases.empty())
			break;

		const Purchase & purchase = plan.purchases.front();
		if(bought.count(purchase.offer.creature.getNum()))
			break;
		bought.insert(purchase.offer.creature.getNum());

		// make room if the offer replaces a stack
		SlotID slot(purchase.slot);
		if(destination.hasStackAtSlot(slot) && destination.getCreature(slot)->getId() != purchase.offer.creature)
		{
			if(destination.getFreeSlot() == SlotID())
				state.cb->dismissCreature(&destination, slot);
			else
				break;
			afterAction();
		}
		state.cb->recruitCreatures(&dwelling, &destination, purchase.offer.creature, purchase.count, purchase.offer.level);
		afterAction();
		trade = false;
	}
}

// ---- town visit -------------------------------------------------------------------------------

bool Kingdom::build(const CGTownInstance & town, BuildingID building)
{
	if(state.cb->canBuildStructure(&town, building) != EBuildingState::ALLOWED)
		return false;
	state.cb->buildBuilding(&town, building);
	afterAction();
	return town.hasBuilt(building);
}

void Kingdom::payAndBuild(const CGTownInstance & town, BuildingID building)
{
	const auto it = town.getTown()->buildings.find(building);
	if(it == town.getTown()->buildings.end())
		return;
	const Resources cost = toResources(it->second->resources);
	const EBuildingState buildState = state.cb->canBuildStructure(&town, building);
	if(buildState != EBuildingState::ALLOWED && buildState != EBuildingState::NO_RESOURCES)
		return;
	if(tradeFor(cost, 1) || !canAfford(cost))
		return;
	build(town, building);
}

void Kingdom::upgradeTroops(const CGTownInstance & town, const CGHeroInstance & hero)
{
	for(size_t level = 0; level < town.creatures.size(); ++level)
	{
		if(town.creatures[level].second.size() < 2)
			continue;
		const CreatureID upgraded = town.creatures[level].second.back();
		for(int i = 0; i < 7; ++i)
		{
			const SlotID slot(i);
			if(!hero.hasStackAtSlot(slot))
				continue;
			const CCreature * present = hero.getCreature(slot);
			if(!present->upgrades.count(upgraded))
				continue;
			ResourceSet price = upgraded.toCreature()->getFullRecruitCost() - present->getFullRecruitCost();
			price *= hero.getStackCount(slot);
			for(int r = 0; r < 7; ++r)
				price[GameResID(r)] = std::max(0, price[GameResID(r)]);
			if(!state.self().resources.canAfford(price))
				continue;
			UpgradeInfo upgrade(present->getId());
			state.cb->fillUpgradeInfo(&hero, slot, upgrade);
			if(!vstd::contains(upgrade.getAvailableUpgrades(), upgraded))
				continue;
			state.cb->upgradeCreature(&hero, slot, upgraded);
			afterAction();
		}
	}
}

void Kingdom::mageGuild(const CGTownInstance & town, const CGHeroInstance & hero)
{
	const int level = town.mageGuildLevel();
	const int wisdom = hero.getSecSkillLevel(SecondarySkill::WISDOM);
	if(level >= 5 || level >= wisdom + 2)
		return;
	const bool caster = hero.getPrimSkillLevel(PrimarySkill::SPELL_POWER) >= 3 && hero.getPrimSkillLevel(PrimarySkill::KNOWLEDGE) >= 3;
	const bool nothingBasic = !hero.spellbookContainsSpell(SpellID::CURE) && !hero.spellbookContainsSpell(SpellID::DISPEL);
	if(!caster && !(level == 0 && nothingBasic))
		return;

	const BuildingID next(BuildingID::MAGES_GUILD_1 + level);
	const bool scarce = state.prices.price[0] > MARKET_WEIGHT[0] || state.prices.price[2] > MARKET_WEIGHT[2];
	if(level > 0 || scarce)
		for(const auto * other : state.myTowns())
			if(other != &town && other->mageGuildLevel() > level && other->mageGuildLevel() < wisdom + 2
				&& state.cb->canBuildStructure(other, BuildingID(BuildingID::MAGES_GUILD_1 + other->mageGuildLevel())) == EBuildingState::ALLOWED)
				return;
	payAndBuild(town, next);
}

void Kingdom::buySpecials(const CGTownInstance & town, const CGHeroInstance & hero)
{
	if(town.built >= 1)
		return;
	const HeroMemory & memory = state.memory(&hero);
	for(const BuildingID building : {BuildingID(BuildingID::SPECIAL_1), BuildingID(BuildingID::SPECIAL_2), BuildingID(BuildingID::SPECIAL_3), BuildingID(BuildingID::SPECIAL_4)})
	{
		const auto it = town.getTown()->buildings.find(building);
		if(it == town.getTown()->buildings.end() || town.hasBuilt(building))
			continue;
		if(it->second->marketModes.count(EMarketMode::RESOURCE_SKILL))
		{
			const bool useful = std::any_of(it->second->marketOffer.begin(), it->second->marketOffer.end(), [&](const TradeItemBuy & item)
			{
				const SecondarySkill skill = item.as<SecondarySkill>();
				return skill.hasValue() && values.secondarySkillValue(hero, skill) > 0;
			});
			if(useful)
				payAndBuild(town, building);
			continue;
		}
		if(it->second->rewardableObjectInfo.getParameters().isNull())
			continue;
		// buildings that reward a visiting hero are worth what they give him
		const auto & parameters = it->second->rewardableObjectInfo.getParameters();
		long long worthToHero = 0;
		for(const auto & reward : parameters["rewards"].Vector())
		{
			if(!reward["primary"]["knowledge"].isNull())
				worthToHero += memory.knowledgeValue;
			if(!reward["primary"]["spellpower"].isNull())
				worthToHero += memory.powerValue;
			if(!reward["heroExperience"].isNull())
				worthToHero += values.experience(hero, reward["heroExperience"].Integer());
			if(!reward["heroLevel"].isNull() || !reward["primary"]["attack"].isNull() || !reward["primary"]["defence"].isNull())
				worthToHero += values.levelValue(hero);
		}
		if(worthToHero > values.resourceValue(it->second->resources))
			payAndBuild(town, building);
	}
}

void Kingdom::buyArtifacts(const CGTownInstance & town, const CGHeroInstance & hero)
{
	const BuildingID merchants = BuildingID::SPECIAL_1;
	const auto it = town.getTown()->buildings.find(merchants);
	if(it == town.getTown()->buildings.end() || !it->second->marketModes.count(EMarketMode::RESOURCE_ARTIFACT))
		return;

	const int markets = marketCount(false);
	const auto offered = [&]()
	{
		std::vector<ArtifactID> result;
		for(const auto & item : town.availableItemsIds(EMarketMode::RESOURCE_ARTIFACT))
			if(item.as<ArtifactID>().hasValue())
				result.push_back(item.as<ArtifactID>());
		return result;
	};
	const double efficiency = std::max(0.2, artifactMarketEfficiency(markets));

	if(!town.hasBuilt(merchants))
	{
		long long net = 0;
		for(const ArtifactID & artifact : offered())
			net += std::max<long long>(0, values.relicValue(*artifact.toArtifact())
				- values.goldValue(static_cast<int>(artifact.toArtifact()->getPrice() / efficiency)));
		if(!canAfford(toResources(it->second->resources)) || net < values.resourceValue(it->second->resources))
			return;
		if(!build(town, merchants))
			return;
	}

	for(int purchase = 0; purchase < 7 && hero.artifactsInBackpack.size() < 64; ++purchase)
	{
		ArtifactID best = ArtifactID::NONE;
		long long bestNet = 0;
		int bestPrice = 0;
		GameResID bestResource = GameResID(EGameResID::GOLD);
		for(const ArtifactID & artifact : offered())
		{
			const int price = static_cast<int>(artifact.toArtifact()->getPrice() / efficiency);
			// gold, unless twice the price in another resource in stock is worth no more
			GameResID payment = GameResID(EGameResID::GOLD);
			int amount = price;
			long long paid = values.goldValue(price);
			for(int r = 0; r < GOLD; ++r)
			{
				const int units = 2 * price / MARKET_WEIGHT[r];
				if(state.self().resources[GameResID(r)] >= units && values.resource(GameResID(r), units) <= paid)
				{
					payment = GameResID(r);
					amount = units;
					paid = values.resource(GameResID(r), units);
				}
			}
			if(state.self().resources[payment] < amount)
				continue;
			const long long net = values.relicValue(*artifact.toArtifact()) - paid;
			if(net > bestNet)
			{
				best = artifact;
				bestNet = net;
				bestPrice = amount;
				bestResource = payment;
			}
		}
		if(best == ArtifactID::NONE)
			break;
		int rate = 0;
		int batch = 0;
		town.getOffer(bestResource.getNum(), best.getNum(), rate, batch, EMarketMode::RESOURCE_ARTIFACT);
		// the server charges its own rate
		bestPrice = rate;
		if(state.self().resources[bestResource] < bestPrice)
			break;
		state.cb->trade(town.id, EMarketMode::RESOURCE_ARTIFACT, bestResource, best, bestPrice, &hero);
		afterAction();
	}
	equip(hero);
}

namespace
{
std::vector<int> carried(const CGHeroInstance & hero)
{
	std::vector<int> result;
	for(const auto & [position, slot] : hero.artifactsWorn)
		if(slot.getArt())
			result.push_back(slot.getArt()->getId().getNum());
	for(const auto & slot : hero.artifactsInBackpack)
		result.push_back(slot.getArt()->getId().getNum());
	std::sort(result.begin(), result.end());
	return result;
}
}

void Kingdom::leaveEquipment(const CGHeroInstance & hero)
{
	state.memory(&hero).equipped = carried(hero);
}

void Kingdom::equip(const CGHeroInstance & hero)
{
	// trying the items out takes requests, so only after the artifacts of the hero changed
	if(state.memory(&hero).equipped == carried(hero))
		return;
	equipment.equip(hero);
	leaveEquipment(hero);
}

void Kingdom::buyWarMachines(const CGTownInstance & town, const CGHeroInstance & hero)
{
	std::vector<std::pair<BuildingID, ArtifactID>> machines;
	const auto smith = town.getTown()->buildings.find(BuildingID::BLACKSMITH);
	if(smith != town.getTown()->buildings.end() && smith->second->warMachine != ArtifactID::NONE)
		machines.emplace_back(BuildingID::BLACKSMITH, smith->second->warMachine);
	for(const auto & [id, building] : town.getTown()->buildings)
		if(id != BuildingID::BLACKSMITH && building->warMachine == ArtifactID::BALLISTA && town.hasBuilt(id))
			machines.emplace_back(id, building->warMachine);

	for(const auto & [building, machine] : machines)
	{
		const int price = static_cast<int>(machine.toArtifact()->getPrice());
		if(hero.hasArt(machine) || values.artifactValue(hero, *machine.toArtifact()) <= 0 || state.self().resources[EGameResID::GOLD] < price)
			continue;
		if(!town.hasBuilt(building))
			payAndBuild(town, building);
		if(town.hasBuilt(building) && state.self().resources[EGameResID::GOLD] >= price)
		{
			state.cb->buyArtifact(&hero, machine);
			afterAction();
		}
	}
}

void Kingdom::recruitInTown(const CGTownInstance & town, const CGHeroInstance * hero)
{
	// the visitor first takes over troops of the garrison, then recruits into his own army
	if(const CGHeroInstance * guard = town.getGarrisonHero(); guard && guard != hero)
		exchangeArmies(*hero, *guard, std::max(0, Values::skillSum(*hero) - Values::skillSum(*guard)));
	else if(!guard)
		exchangeArmies(*hero, town, 40);

	const CArmedInstance & destination = *hero;
	recruitAt(town, destination, hero, -1, true);

	if(town.built >= 1 || (state.difficulty() == 0 && !state.alliedWithHuman()))
		return;

	BuildingID best = BuildingID::NONE;
	long long bestValue = 0;
	for(size_t level = 0; level < town.getTown()->creatures.size(); ++level)
	{
		const BuildingID building = BuildingID::getDwellingFromLevel(static_cast<int>(level), 0);
		const auto it = town.getTown()->buildings.find(building);
		if(it == town.getTown()->buildings.end() || town.hasBuilt(building)
			|| state.cb->canBuildStructure(&town, building) != EBuildingState::ALLOWED || town.getTown()->creatures[level].empty())
			continue;
		const CreatureID creature = town.getTown()->creatures[level].front();
		ResourceSet funds = state.self().resources - it->second->resources;
		const Recruitment plan = planRecruitment(values, hero, values.army(destination),
			{{creature, creature.toEntity(LIBRARY)->getGrowth(), false, static_cast<int>(level)}}, funds, false, true);
		if(plan.value > bestValue)
		{
			best = building;
			bestValue = plan.value;
		}
	}
	if(best != BuildingID::NONE && build(town, best))
		recruitAt(town, destination, hero, -1, false);
}

void Kingdom::visitTown(const CGHeroInstance & hero, const CGTownInstance & town)
{
	const bool owned = town.getOwner() == state.player;
	const bool moves = hero.movementPointsRemaining() > 0;
	if(!owned || !state.owns(hero.id))
		return;

	if(hero.hasArt(ArtifactID::GRAIL) && !town.hasBuilt(BuildingID::GRAIL))
		build(town, BuildingID::GRAIL);

	// a hero who has to hold an objective town stays and takes the troops
	const bool guards = moves && guardsObjective(state, hero, town);
	if(guards)
	{
		state.memory(&hero).asleep = true;
		if(const CGHeroInstance * guard = town.getGarrisonHero(); guard && guard != &hero)
			exchangeArmies(hero, *guard, std::max(0, Values::skillSum(hero) - Values::skillSum(*guard)));
		else if(!guard)
			exchangeArmies(hero, town, 40);
	}

	if(moves)
	{
		recruitInTown(town, &hero);
		mageGuild(town, hero);
	}

	if(town.hasBuilt(BuildingID::MAGES_GUILD_1) && !hero.hasSpellbook() && state.self().resources[EGameResID::GOLD] >= BOOK_PRICE)
	{
		state.cb->buyArtifact(&hero, ArtifactID::SPELLBOOK);
		afterAction();
	}
	if(!moves)
		return;

	upgradeTroops(town, hero);
	buySpecials(town, hero);
	buyArtifacts(town, hero);

	if(state.difficulty() > 0)
	{
		if(const CGHeroInstance * guard = town.getGarrisonHero(); guard && guard != &hero)
		{
			equipment.swapArtifacts(*guard, hero);
			equipment.swapArtifacts(hero, *guard);
		}
		buyWarMachines(town, hero);
	}
	study(town, hero);
}

void Kingdom::study(const CGTownInstance & town, const CGHeroInstance & hero)
{
	const auto university = town.getTown()->buildings.find(BuildingID::SPECIAL_2);
	if(university == town.getTown()->buildings.end() || !university->second->marketModes.count(EMarketMode::RESOURCE_SKILL) || !town.hasBuilt(BuildingID::SPECIAL_2))
		return;
	for(const auto & item : town.availableItemsIds(EMarketMode::RESOURCE_SKILL))
	{
		const SecondarySkill skill = item.as<SecondarySkill>();
		if(!skill.hasValue() || state.self().resources[EGameResID::GOLD] < UNIVERSITY_FEE || !hero.canLearnSkill(skill)
			|| hero.getSecSkillLevel(skill) > 0 || values.secondarySkillValue(hero, skill) <= 0)
			continue;
		state.cb->trade(town.id, EMarketMode::RESOURCE_SKILL, GameResID(EGameResID::GOLD), skill, 1, &hero);
		afterAction();
	}
}

// ---- building ---------------------------------------------------------------------------------

std::set<CreatureID> Kingdom::prohibitedCreatures() const
{
	const Resources income = dailyIncome();
	std::array<long long, 7> balance{};
	for(int r = 0; r < 7; ++r)
		balance[r] = 7LL * income[r];

	long long ownGrowth = 0;
	for(const auto * town : state.myTowns())
		for(size_t level = 0; level < town->creatures.size(); ++level)
		{
			const CreatureID creature = topCreature(town->creatures[level]);
			if(!creature.hasValue())
				continue;
			const int growth = town->getGrowthInfo(static_cast<int>(level)).totalGrowth();
			const Resources cost = toResources(creature.toCreature()->getFullRecruitCost());
			for(int r = 0; r < 7; ++r)
				balance[r] -= static_cast<long long>(growth) * cost[r];
			ownGrowth += static_cast<long long>(growth) * creature.toEntity(LIBRARY)->getAIValue();
		}

	long long humanGrowth = 0;
	for(const auto & [color, settings] : state.cb->getStartInfo()->playerInfos)
	{
		const auto * other = state.game().getPlayerState(color);
		if(!other || !other->isHuman())
			continue;
		for(const auto * town : other->getTowns())
			for(size_t level = 0; level < town->creatures.size(); ++level)
			{
				const CreatureID creature = topCreature(town->creatures[level]);
				if(creature.hasValue())
					humanGrowth = std::max<long long>(humanGrowth,
						static_cast<long long>(town->getGrowthInfo(static_cast<int>(level)).totalGrowth()) * creature.toEntity(LIBRARY)->getAIValue());
			}
	}

	std::set<CreatureID> result;
	const bool easy = state.difficulty() == 0 && !state.alliedWithHuman();
	for(const auto * town : state.myTowns())
		for(const auto & level : town->getTown()->creatures)
			for(const CreatureID & creature : level)
			{
				const Resources cost = toResources(creature.toCreature()->getFullRecruitCost());
				for(int r = 0; r < GOLD; ++r)
					if(cost[r] > 0 && balance[r] <= 0)
						result.insert(creature);
				const auto * entity = creature.toEntity(LIBRARY);
				if(easy && (entity->getLevel() >= 7 || ownGrowth + static_cast<long long>(entity->getGrowth()) * entity->getAIValue() > humanGrowth))
					result.insert(creature);
			}
	return result;
}

long long Kingdom::buildingValue(const CGTownInstance & town, const CBuilding & building, Resources & extra, const std::set<CreatureID> & prohibited) const
{
	extra = {};
	const BuildingID id = building.bid;
	const auto threat = state.threats.find(town.id);
	const bool threatened = threat != state.threats.end() && threat->second > 0;
	const int day = state.cb->getCalendar().getDayOfWeek();
	const CTown & kind = *town.getTown();

	const auto costOf = [](const CreatureID & creature, long long count)
	{
		Resources result = toResources(creature.toCreature()->getFullRecruitCost());
		for(int r = 0; r < 7; ++r)
			result[r] = static_cast<int>(std::min<long long>(result[r] * count, 100000000));
		return result;
	};

	if(id.isDwelling())
	{
		const int level = BuildingID::getLevelIndexFromDwelling(id);
		const int upgrade = BuildingID::getUpgradeNoFromDwelling(id);
		if(level >= static_cast<int>(kind.creatures.size()) || upgrade >= static_cast<int>(kind.creatures[level].size()))
			return 0;
		const CreatureID creature = kind.creatures[level][upgrade];
		const auto * entity = creature.toEntity(LIBRARY);
		if(threatened)
			return -1;
		if(upgrade == 0)
		{
			if(prohibited.count(creature))
				return -1;
			long long growth = entity->getGrowth();
			if(day >= 5)
				growth = 2 * growth + (town.fortLevel() == CGTownInstance::CASTLE ? growth : town.fortLevel() == CGTownInstance::CITADEL ? growth / 2 : 0);
			extra = costOf(creature, growth);
			return growth * entity->getAIValue();
		}
		const CreatureID basic = kind.creatures[level].front();
		long long waiting = level < static_cast<int>(town.creatures.size()) ? town.creatures[level].first : 0;
		if(day >= 5)
			waiting += town.getGrowthInfo(level).totalGrowth();
		extra = costOf(creature, waiting);
		const Resources basicCost = costOf(basic, waiting);
		for(int r = 0; r < 7; ++r)
			extra[r] = std::max(0, extra[r] - basicCost[r]);
		return static_cast<long long>(entity->getAIValue() - basic.toEntity(LIBRARY)->getAIValue()) * waiting;
	}

	const bool horde = id == BuildingID::HORDE_1 || id == BuildingID::HORDE_2;
	const bool upgradedHorde = id == BuildingID::HORDE_1_UPGR || id == BuildingID::HORDE_2_UPGR;
	if(horde || upgradedHorde)
	{
		const int slot = id == BuildingID::HORDE_2 || id == BuildingID::HORDE_2_UPGR ? 1 : 0;
		const auto it = kind.hordeLvl.find(slot);
		if(it == kind.hordeLvl.end() || it->second < 0 || it->second >= static_cast<int>(kind.creatures.size()))
			return 0;
		const CreatureID creature = upgradedHorde ? kind.creatures[it->second].back() : kind.creatures[it->second].front();
		const auto * entity = creature.toEntity(LIBRARY);
		const bool basicStands = town.hasBuilt(BuildingID(slot == 1 ? BuildingID::HORDE_2 : BuildingID::HORDE_1));
		if(threatened || prohibited.count(creature) || (upgradedHorde && basicStands))
			return -1;
		extra = costOf(creature, entity->getHorde());
		return static_cast<long long>(entity->getHorde()) * entity->getAIValue();
	}

	// a victory condition may name a fort or hall level
	const bool hall = id == BuildingID::TOWN_HALL || id == BuildingID::CITY_HALL || id == BuildingID::CAPITOL || id == BuildingID::VILLAGE_HALL;
	bool wanted = false;
	for(const auto & event : state.cb->getMapHeader()->triggeredEvents)
		if(event.effect.type == EventEffect::VICTORY)
			event.trigger.test([&](const EventCondition & condition)
			{
				if(condition.condition != EventCondition::HAVE_BUILDING)
					return false;
				const int named = condition.objectType.as<BuildingID>().getNum();
				if(hall ? id.getNum() >= named : id.getNum() <= named)
					wanted = true;
				return false;
			});

	if(id == BuildingID::CITADEL || id == BuildingID::CASTLE)
	{
		long long value = wanted ? BOUNTY : 0;
		if(day >= 5)
			for(const auto & dwelling : town.creatures)
			{
				const CreatureID creature = topCreature(dwelling);
				if(!creature.hasValue())
					continue;
				value += creature.toEntity(LIBRARY)->getAIValue();
				const Resources one = costOf(creature, 1);
				for(int r = 0; r < 7; ++r)
					extra[r] += one[r];
			}
		return value;
	}
	if(id == BuildingID::TOWN_HALL || id == BuildingID::CITY_HALL || id == BuildingID::CAPITOL)
	{
		if(threatened && !wanted)
			return -1;
		const int weight = id == BuildingID::CAPITOL ? 14000 : id == BuildingID::CITY_HALL ? 7000 : 3500;
		return static_cast<long long>(weight * state.prices.price[GOLD]) + (wanted ? BOUNTY : 0);
	}
	if(id == BuildingID::RESOURCE_SILO)
		return threatened ? -1 : 7LL * values.resourceValue(building.produce);

	switch(building.subId)
	{
	case BuildingSubID::TREASURY:
		return day == 7 ? static_cast<long long>(state.self().resources[EGameResID::GOLD] * state.prices.price[GOLD] / 10) : 0;
	case BuildingSubID::MYSTIC_POND:
		return 2LL * state.prices.average;
	default:
		break;
	}
	if(id != BuildingID::GRAIL)
	{
		const auto gives = [&building](BonusType type)
		{
			return std::any_of(building.buildingBonuses.begin(), building.buildingBonuses.end(), [type](const auto & bonus) { return bonus->type == type; });
		};
		if(gives(BonusType::SIGHT_RADIUS))
			return 100;
		if(gives(BonusType::BATTLE_CAN_FLEE))
			return threatened && town.getGarrisonHero() ? 5000 : 0;
		if(gives(BonusType::UNDEAD_RAISE_PERCENTAGE))
		{
			long long necromancers = 0;
			for(const auto * hero : state.myHeroes())
				if(hero->getHeroClass()->faction == FactionID::NECROPOLIS)
					++necromancers;
			return 1000 * necromancers;
		}
		if(gives(BonusType::DARKNESS))
			return 10;
		// Blood Obelisk and Glyphs of Fear
		if(town.getFactionID() == FactionID::FORTRESS && gives(BonusType::PRIMARY_SKILL))
			return threatened ? Values::worth(*town.getUpperArmy()) / 20 : 0;
	}
	return 0;
}

void Kingdom::buyBuildings()
{
	const std::set<CreatureID> prohibited = prohibitedCreatures();
	const bool everyOtherDay = state.difficulty() < 2 && !state.alliedWithHuman();

	for(int purchases = 0; purchases < 16; ++purchases)
	{
		struct Candidate
		{
			const CGTownInstance * town = nullptr;
			BuildingID building = BuildingID::NONE;
			long long credit = 0;
		};
		Candidate best;

		for(const auto * town : state.myTowns())
		{
			if(town->built >= 1 || (everyOtherDay && state.townsWaitingToBuild.count(town->id)))
				continue;

			const auto & buildings = town->getTown()->buildings;
			const auto legal = [&](const BuildingID & id)
			{
				const EBuildingState result = state.cb->canBuildStructure(town, id);
				return result != EBuildingState::FORBIDDEN && result != EBuildingState::NO_WATER
					&& result != EBuildingState::HAVE_CAPITAL && result != EBuildingState::BUILDING_ERROR && result != EBuildingState::MISSING_BASE;
			};
			std::map<BuildingID, long long> credit;
			for(const auto & [id, building] : buildings)
			{
				if(town->hasBuilt(id) || id == BuildingID::GRAIL || !legal(id))
					continue;
				Resources extra{};
				const long long value = buildingValue(*town, *building, extra, prohibited);
				if(value <= 0)
					continue;

				// the building with all its unbuilt prerequisites
				std::vector<BuildingID> chain = {id};
				bool possible = true;
				for(size_t i = 0; i < chain.size() && possible && chain.size() < 40; ++i)
				{
					const auto & current = buildings.at(chain[i]);
					current->requirements.test([&](const BuildingID & required)
					{
						if(!town->hasBuilt(required) && buildings.count(required) && std::find(chain.begin(), chain.end(), required) == chain.end())
						{
							if(!legal(required))
								possible = false;
							chain.push_back(required);
						}
						return true;
					});
				}
				if(!possible)
					continue;

				Resources cost = extra;
				for(const BuildingID & part : chain)
				{
					const Resources partCost = toResources(buildings.at(part)->resources);
					for(int r = 0; r < 7; ++r)
						cost[r] = static_cast<int>(std::min<long long>(static_cast<long long>(cost[r]) + partCost[r], 100000000));
				}
				const Resources income = dailyIncome();
				const Resources have = stock();
				bool unproduced = false;
				for(int r = 0; r < 7; ++r)
					unproduced = unproduced || (cost[r] > have[r] && income[r] <= 0);
				if(unproduced && !tradeFor(cost, 1, true))
					continue;

				// the multiplication of the original is done in 32 bits and wraps
				const int scaled = static_cast<int>(static_cast<uint32_t>(std::min<long long>(value, 2000000000)) * 1000U);
				const long long score = scaled / std::max(1, classicai::resourceValue(cost, state.prices));
				for(const BuildingID & part : chain)
					credit[part] += score;
			}

			for(const auto & [id, value] : credit)
				if(value > best.credit && !town->hasBuilt(id))
				{
					const EBuildingState buildState = state.cb->canBuildStructure(town, id);
					if(buildState == EBuildingState::ALLOWED || buildState == EBuildingState::NO_RESOURCES)
						best = {town, id, value};
				}
		}
		if(!best.town)
			break;

		const Resources cost = toResources(best.town->getTown()->buildings.at(best.building)->resources);
		// a marketplace built for the trade may have used up the day of this town
		if(tradeFor(cost, 1) && best.town->built >= 1)
			break;

		const bool needsNoReserve = best.building == BuildingID::VILLAGE_HALL || best.building == BuildingID::TOWN_HALL
			|| best.building == BuildingID::CITY_HALL || best.building == BuildingID::CAPITOL
			|| best.building == BuildingID::MARKETPLACE || best.building == BuildingID::RESOURCE_SILO;
		const Resources have = stock();
		bool enough = true;
		for(int r = 0; r < 7; ++r)
			if(have[r] < cost[r] + (needsNoReserve ? 0 : state.reserve[r]))
				enough = false;
		if(!enough || !build(*best.town, best.building))
			break;
		state.townsWaitingToBuild.insert(best.town->id);
		updatePrices();
	}
}

// ---- threats, hiring, gifts -------------------------------------------------------------------

void Kingdom::assessThreats(bool firstPass)
{
	state.threats.clear();
	state.bounty.clear();
	const auto towns = state.myTowns();
	if(towns.empty())
		return;

	for(const auto & [color, settings] : state.cb->getStartInfo()->playerInfos)
	{
		const auto * other = state.game().getPlayerState(color);
		if(!other || color == state.player || state.cb->getPlayerRelations(state.player, color) != PlayerRelations::ENEMIES)
			continue;
		for(const auto * enemy : other->getHeroes())
		{
			RouteRequest request;
			request.hero = enemy;
			request.start = enemy->visitablePos();
			request.dayMovement = enemy->movementPointsLimit();
			request.movement = request.dayMovement + ENEMY_REACH;
			request.limit = request.dayMovement + ENEMY_REACH;
			request.firstDayOnly = true;
			request.enemy = true;
			request.spells = false;
			request.inBoat = enemy->inBoat();
			const Routes routes(state, request);

			for(const auto * town : towns)
			{
				if(!routes.reached(town->visitablePos()))
					continue;
				const CArmedInstance & defenders = *town->getUpperArmy();
				quickbattle::Battle battle = quickbattle::fromGame(*enemy, enemy, defenders, nullptr, town);
				battle.sides[quickbattle::ATTACKER].modifier = 1.25;
				battle.sides[quickbattle::DEFENDER].modifier = 0.75;
				quickbattle::setUp(battle);
				if(!battle.sides[quickbattle::DEFENDER].stacks.empty())
				{
					quickbattle::resolve(battle);
					if(!quickbattle::attackerWins(battle))
						continue;
				}
				state.bounty[enemy->id] = BOUNTY / static_cast<int>(towns.size());
				++state.threats[town->id];
			}
		}
	}

	if(firstPass)
		for(const auto * town : towns)
			if(state.threats.count(town->id))
				recruitAt(*town, *town->getUpperArmy(), town->getGarrisonHero(), 3, true);
}

long long Kingdom::expedition(const CGTownInstance & town, const CGHeroInstance & candidate, const Resources & funds)
{
	ResourceSet money;
	for(int r = 0; r < 7; ++r)
		money[GameResID(r)] = funds[r];
	money[EGameResID::GOLD] -= HERO_PRICE;

	ArmySlots army = values.army(candidate);
	ArmySlots garrison = values.army(*town.getUpperArmy());
	swapTroops(army, garrison, values.armyContext(&candidate, true), 40);
	planRecruitment(values, &candidate, army, Objects::dwellingOffers(town), money, false, true);

	RouteRequest request;
	request.hero = &candidate;
	request.start = town.visitablePos();
	request.dayMovement = std::max(1500, candidate.movementPointsLimit());
	request.movement = request.dayMovement;
	request.limit = 32767;
	request.spells = false;
	const Routes routes(state, request);

	long long sum = 0;
	int friends = 0;
	long long meeting = 0;
	std::map<int, long long> accounts;
	const auto account = [&](int guard) -> long long *
	{
		const auto found = accounts.find(guard);
		if(found != accounts.end())
			return &found->second;
		const auto * object = state.game().getObjInstance(ObjectInstanceID(guard));
		if(!object || !routes.reached(object->visitablePos()))
			return nullptr;
		return &(accounts[guard] = routes.node(object->visitablePos()).barrier);
	};

	std::vector<const CGHeroInstance *> met;
	for(const int3 & tile : routes.discovered())
	{
		const auto visitable = state.game().getVisitableObjs(tile);
		if(visitable.empty())
			continue;
		const CGObjectInstance * object = visitable.back();
		if(object->ID == Obj::HERO && object->getOwner() == state.player)
		{
			met.push_back(static_cast<const CGHeroInstance *>(object));
			continue;
		}
		if(object == &town)
			continue;
		int cost = 10000;
		const int value = objects.visitWorth(candidate, *object, cost);
		if(value <= 0)
			continue;
		const RouteNode & node = routes.node(tile);
		if(node.barrier >= 0)
			sum += value;
		else if(long long * owed = account(node.paidGuard.getNum()))
			*owed += value;
	}

	for(const auto * other : state.myHeroes())
	{
		const int3 tile = other->visitablePos();
		if(tile.z != town.visitablePos().z || !routes.reached(tile) || tile == town.visitablePos())
			continue;
		++friends;
		const RouteNode & node = routes.node(tile);
		long long value = node.barrier;
		if(std::find(met.begin(), met.end(), other) != met.end())
		{
			int cost = 10000;
			value = objects.visitWorth(candidate, *other, cost);
		}
		if(node.barrier < 0)
			if(const long long * owed = account(node.paidGuard.getNum()))
				value += std::min<long long>(0, *owed);
		meeting = std::max(meeting, value);
	}
	for(const auto & [guard, value] : accounts)
		sum += std::max<long long>(0, value);
	return (sum + meeting) / (1 + friends);
}

void Kingdom::hireHero()
{
	static constexpr std::array<int, 5> PER_PLAYER = {2, 3, 4, 5, 6};
	static constexpr std::array<int, 5> ALL_PLAYERS = {8, 11, 14, 17, 20};

	int own = 0;
	for(const auto * hero : state.myHeroes())
		if(!hero->isGarrisoned())
			++own;
	int computers = 0;
	for(const auto & [color, settings] : state.cb->getStartInfo()->playerInfos)
	{
		const auto * other = state.game().getPlayerState(color);
		if(other && !other->isHuman())
			for(const auto * hero : other->getHeroes())
				if(!hero->isGarrisoned())
					++computers;
	}
	if(own >= 8 || state.self().resources[EGameResID::GOLD] < HERO_PRICE || own >= PER_PLAYER.at(state.difficulty())
		|| (own >= 1 && computers >= ALL_PLAYERS.at(state.difficulty())))
		return;

	const auto towns = state.myTowns();
	if(towns.empty())
		return;
	const CGTownInstance * any = towns.front();
	for(const auto * town : towns)
		if(town->hasBuilt(BuildingID::TAVERN))
			any = town;

	const auto artifactValue = [&](const CGHeroInstance & hero)
	{
		long long total = 0;
		for(const auto & [position, slot] : hero.artifactsWorn)
			if(!slot.locked && slot.getArt())
				total += values.relicValue(*slot.getArt()->getType());
		return total;
	};

	const CGHeroInstance * candidate = nullptr;
	for(const auto * hero : state.cb->getAvailableHeroes(any))
	{
		if(!hero)
			continue;
		if(!candidate || artifactValue(*hero) > artifactValue(*candidate)
			|| (artifactValue(*hero) == artifactValue(*candidate) && Values::skillSum(*hero) > Values::skillSum(*candidate)))
			candidate = hero;
	}
	if(!candidate)
		return;

	long long troops = 0;
	for(const auto & [slot, stack] : candidate->Slots())
		troops += static_cast<long long>(stack->getCount()) * values.resourceValue(stack->getCreature()->getFullRecruitCost());
	const long long ownValue = artifactValue(*candidate) + troops;
	const long long need = static_cast<long long>(state.prices.price[GOLD] * HERO_PRICE * own);
	if(need > ownValue && state.self().resources[EGameResID::GOLD] < HERO_PRICE * own)
		return;

	const CGTownInstance * best = nullptr;
	long long bestValue = need;
	for(const auto * town : towns)
	{
		if(town->getVisitingHero())
			continue;
		long long value = ownValue;
		if(!town->hasBuilt(BuildingID::TAVERN))
		{
			const auto it = town->getTown()->buildings.find(BuildingID::TAVERN);
			if(it == town->getTown()->buildings.end() || state.cb->canBuildStructure(town, BuildingID::TAVERN) != EBuildingState::ALLOWED)
				continue;
			value -= values.resourceValue(it->second->resources);
		}
		value += expedition(*town, *candidate, stock());
		if(value > bestValue)
		{
			best = town;
			bestValue = value;
		}
	}
	if(!best)
		return;

	if(!best->hasBuilt(BuildingID::TAVERN) && !build(*best, BuildingID::TAVERN))
		return;
	if(state.self().resources[EGameResID::GOLD] < HERO_PRICE)
		return;
	state.cb->recruitHero(best, candidate);
	afterAction();
}

void Kingdom::sendGifts()
{
	const CGTownInstance * market = nullptr;
	for(const auto * town : state.myTowns())
		if(town->hasBuilt(BuildingID::MARKETPLACE))
			market = town;
	if(!market)
		return;

	const Resources income = dailyIncome();
	// computer allies first, then human ones
	for(const bool human : {false, true})
		for(const auto & [color, settings] : state.cb->getStartInfo()->playerInfos)
		{
			const auto * ally = state.game().getPlayerState(color);
			if(!ally || color == state.player || ally->isHuman() != human
				|| state.cb->getPlayerRelations(state.player, color) != PlayerRelations::ALLIES
				|| state.cb->getPlayerStatus(color) != EPlayerStatus::INGAME)
				continue;

			updatePrices();
			GiftInput in;
			in.stock = stock();
			in.reserve = state.reserve;
			int markets = 0;
			in.demand = demandOf(state.self(), markets);
			in.allyStock = toResources(ally->resources);
			in.allyIsComputer = !human;
			in.allyDemand = demandOf(*ally, markets);
			const Resources allyIncome = incomeOf(*ally);
			for(int r = 0; r < 7; ++r)
			{
				in.supply[r] = in.stock[r] + 2 * income[r];
				in.allySupply[r] = in.allyStock[r] + 2 * allyIncome[r];
			}
			const Resources gift = giftTo(in);
			for(int r = 0; r < 7; ++r)
				if(gift[r] > 0)
				{
					state.cb->trade(market->id, EMarketMode::RESOURCE_PLAYER, GameResID(r), color, gift[r], nullptr);
					afterAction();
				}
		}
}

}
