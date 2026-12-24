/*
 * ClassicAdventureAI.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "ClassicAdventureAI.h"

#include "../ArtifactReader.h"

#include "../../../../lib/CPlayerState.h"
#include "../../../../lib/CRandomGenerator.h"
#include "../../../../lib/CStack.h"
#include "../../../../lib/GameLibrary.h"
#include "../../../../lib/UnlockGuard.h"
#include "../../../../lib/entities/artifact/ArtifactUtils.h"
#include "../../../../lib/StartInfo.h"
#include "../../../../lib/battle/BattleAction.h"
#include "../../../../lib/callback/CCallback.h"
#include "../../../../lib/entities/artifact/CArtifact.h"
#include "../../../../lib/entities/artifact/CArtifactInstance.h"
#include "../../../../lib/gameState/CGameState.h"
#include "../../../../lib/gameState/UpgradeInfo.h"
#include "../../../../lib/mapObjects/CGDwelling.h"
#include "../../../../lib/mapObjects/CGHeroInstance.h"
#include "../../../../lib/mapObjects/CGMarket.h"
#include "../../../../lib/mapObjects/CGTownInstance.h"
#include "../../../../lib/mapObjects/MiscObjects.h"
#include "../../../../lib/ConditionalWait.h"
#include "../../../../lib/CConfigHandler.h"
#include "../../../../lib/CCreatureHandler.h"
#include "../../../../lib/mapObjects/CGCreature.h"
#include "../../../../lib/texts/CGeneralTextHandler.h"
#include "../../../../lib/texts/MetaString.h"
#include "../../../../lib/networkPacks/Component.h"
#include "../../../../lib/networkPacks/TradeItem.h"

#include <shared_mutex>

namespace classicai
{

namespace
{
constexpr int HERO_LIMIT = 8;

/// swapArtifacts of the specification 12.6: an item moves if the taker gains more than the giver loses
void exchangeArtifacts(CCallback & cb, const PlayerState & player, const CGHeroInstance & giver, const CGHeroInstance & taker)
{
	std::vector<ArtifactPosition> offered;
	for(const auto & [position, slot] : giver.artifactsWorn)
		if(!slot.locked && ArtifactUtils::isSlotEquipment(position) && position != ArtifactPosition::SPELLBOOK
			&& position != ArtifactPosition::MACH4 && position != ArtifactPosition::MISC5)
			offered.push_back(position);

	for(const ArtifactPosition & position : offered)
	{
		const CArtifactInstance * item = giver.getArt(position);
		if(!item || taker.artifactsInBackpack.size() >= 64)
			continue;
		const CArtifact & artifact = *item->getType();
		const auto possible = artifact.getPossibleSlots().find(ArtBearer::HERO);
		if(possible == artifact.getPossibleSlots().end())
			continue;

		const int loss = artifactWorth(artifact, giver, player, true, false);
		int best = loss;
		ArtifactPosition target = ArtifactPosition::PRE_FIRST;
		bool returns = false;
		for(const ArtifactPosition & slot : possible->second)
		{
			if(slot == ArtifactPosition::MISC5 || !artifact.canBePutAt(&taker, slot, true))
				continue;
			const CArtifactInstance * present = taker.getArt(slot);
			int gain = artifactWorth(artifact, taker, player, false, false);
			bool back = false;
			if(present)
			{
				gain -= artifactWorth(*present->getType(), taker, player, true, false);
				const int value = artifactWorth(*present->getType(), giver, player, false, false);
				back = value > 0 && present->getType()->canBePutAt(&giver, position, true);
				if(back)
					gain += value;
			}
			if(gain > best)
			{
				best = gain;
				target = slot;
				returns = back;
			}
			if(!present)
				break;
		}
		if(target == ArtifactPosition::PRE_FIRST)
			continue;

		const CArtifactInstance * displaced = taker.getArt(target);
		const ArtifactInstanceID displacedId = displaced ? displaced->getId() : ArtifactInstanceID();
		cb.swapArtifacts(ArtifactLocation(giver.id, position), ArtifactLocation(taker.id, target));
		if(returns)
		{
			const ArtifactPosition stored = taker.getArtPos(taker.getArtByInstanceId(displacedId));
			if(stored != ArtifactPosition::PRE_FIRST)
				cb.swapArtifacts(ArtifactLocation(taker.id, stored), ArtifactLocation(giver.id, position));
		}
	}
}
}

ClassicAdventureAI::ClassicAdventureAI()
{
	state.random = std::make_unique<GameRandom>(std::make_unique<CRandomGenerator>());
}

ClassicAdventureAI::~ClassicAdventureAI()
{
	finish();
}

std::string ClassicAdventureAI::getBattleAIName() const
{
	if(settings["ai"]["combatEnemyAI"].getType() == JsonNode::JsonType::DATA_STRING)
		return settings["ai"]["combatEnemyAI"].String();
	return "ClassicAI";
}

void ClassicAdventureAI::initGameInterface(std::shared_ptr<Environment> ENV, std::shared_ptr<CCallback> CB)
{
	env = ENV;
	cbc = CB;
	state.cb = CB;
	state.player = *CB->getPlayerID();
	playerID = state.player;
	CB->waitTillRealize = true;

	const auto wait = [this]() { settle(); };
	values = std::make_unique<Values>(state);
	objects = std::make_unique<Objects>(state, *values);
	kingdom = std::make_unique<Kingdom>(state, *values, *objects, wait);
	explorer = std::make_unique<Explorer>(state, *values, *objects, *kingdom, wait);

	// one personality out of three explores further
	state.explorer = state.random->range(1, 3) == 3;
	answerThread = std::thread([this]() { answerLoop(); });
}

void ClassicAdventureAI::finish()
{
	{
		std::unique_lock lock(mutex);
		stopping = true;
		changed.notify_all();
	}
	if(turnThread.joinable())
		turnThread.join();
	if(answerThread.joinable())
		answerThread.join();
}

// ---- threads ----------------------------------------------------------------------------------

void ClassicAdventureAI::answer(QuestionID question, std::function<int()> decide)
{
	std::unique_lock lock(mutex);
	if(question == QuestionID(-1))
		return;
	++openQuestions;
	questions.emplace_back(question, std::move(decide));
	changed.notify_all();
}

void ClassicAdventureAI::answerLoop()
{
	for(;;)
	{
		std::pair<QuestionID, std::function<int()>> next;
		{
			std::unique_lock lock(mutex);
			changed.wait(lock, [this]() { return stopping || !questions.empty(); });
			if(stopping)
				return;
			next = std::move(questions.front());
			questions.pop_front();
		}
		{
			std::shared_lock gsLock(CGameState::mutex);
			try
			{
				const int choice = next.second();
				state.cb->selectionMade(choice, next.first);
			}
			catch(const Interrupted &)
			{
				return;
			}
			catch(const TerminationRequestedException &)
			{
				// the game ends while a request waits for the server
				return;
			}
		}
		std::unique_lock lock(mutex);
		--openQuestions;
		changed.notify_all();
	}
}

bool ClassicAdventureAI::levelUpPending() const
{
	std::shared_lock gsLock(CGameState::mutex);
	// an enemy hero that is still choosing skills cannot be attacked either
	for(const auto & [color, settings] : state.cb->getStartInfo()->playerInfos)
	{
		const auto * other = state.game().getPlayerState(color);
		if(!other)
			continue;
		const auto heroes = other->getHeroes();
		if(std::any_of(heroes.begin(), heroes.end(), [](const CGHeroInstance * hero) { return hero->gainsLevel(); }))
			return true;
	}
	return false;
}

void ClassicAdventureAI::settle()
{
	// the answering thread must not wait for itself
	if(std::this_thread::get_id() != turnThread.get_id())
		return;
	auto unlock = vstd::makeUnlockSharedGuard(CGameState::mutex);
	// a level up of the last battle or visit reaches the client a moment after it, so wait for that dialog too
	for(int attempt = 0; attempt < 200; ++attempt)
	{
		{
			std::unique_lock lock(mutex);
			changed.wait(lock, [this]() { return stopping || (openQuestions == 0 && !inBattle); });
			if(stopping)
				throw Interrupted();
		}
		if(!levelUpPending())
		{
			std::unique_lock lock(mutex);
			if(openQuestions == 0 && !inBattle)
				return;
			continue;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
}

// ---- turn -------------------------------------------------------------------------------------

void ClassicAdventureAI::yourTurn(QuestionID questionID)
{
	answer(questionID, []() { return 0; });
	if(turnThread.joinable())
		turnThread.join();
	turnThread = std::thread([this]()
	{
		std::shared_lock gsLock(CGameState::mutex);
		try
		{
			settle();
			makeTurn();
		}
		catch(const Interrupted &)
		{
			logAi->debug("ClassicAI turn interrupted");
		}
		catch(const TerminationRequestedException &)
		{
			logAi->debug("ClassicAI turn ended with the game");
		}
	});
}

void ClassicAdventureAI::makeTurn()
{
	for(auto & [id, memory] : state.heroes)
	{
		memory.asleep = false;
		memory.critical = false;
	}
	state.hutValue = explorer->hutValue();
	kingdom->updatePrices();
	kingdom->assessThreats(true);
	kingdom->updateReserve();
	kingdom->updatePrices();
	kingdom->updateAverageArtifact();
	explorer->updateGrailGuess();
	for(const auto * hero : state.myHeroes())
		values->refresh(*hero);

	movementPhase();

	kingdom->assessThreats(false);
	kingdom->lowerReserve();
	kingdom->buyBuildings();
	kingdom->hireHero();
	kingdom->updatePrices();
	kingdom->sendGifts();

	movementPhase();

	kingdom->assessThreats(false);
	// towns that built today wait a day where the rule holds
	std::set<ObjectInstanceID> waiting;
	for(const auto * town : state.myTowns())
		if(town->built > 0)
			waiting.insert(town->id);
	state.townsWaitingToBuild = waiting;

	settle();
	if(state.cb->getPlayerStatus(state.player) == EPlayerStatus::INGAME)
		state.cb->endTurn();
}

void ClassicAdventureAI::movementPhase()
{
	state.exploring = state.difficulty() > 0 && !state.myTowns().empty();
	// the guard bounds a hero who keeps moving back and forth
	for(int moves = 0; moves < 64; ++moves)
	{
		if(state.cb->getPlayerStatus(state.player) != EPlayerStatus::INGAME)
			return;

		const CGHeroInstance * next = nullptr;
		int candidates = 0;
		const auto rank = [](const CGHeroInstance * hero)
		{
			return std::make_pair(hero->patrol.patrolling ? 1 : 0, Values::skillSum(*hero));
		};
		for(const auto * hero : state.myHeroes())
		{
			if(hero->isGarrisoned() || hero->movementPointsRemaining() <= 0 || state.memory(hero).asleep)
				continue;
			++candidates;
			if(!next || rank(hero) < rank(next))
				next = hero;
		}

		if(!next)
		{
			if(static_cast<int>(state.myHeroes().size()) - 0 >= HERO_LIMIT && state.cb->getHeroesInfo().size() >= HERO_LIMIT)
				return;
			// a garrison hero with troops leaves the town if nobody else is there
			const CGTownInstance * source = nullptr;
			for(const auto * town : state.myTowns())
			{
				const CGHeroInstance * guard = town->getGarrisonHero();
				if(guard && !town->getVisitingHero() && guard->stacksCount() > 0 && guard->movementPointsRemaining() > 0 && !state.memory(guard).asleep
					&& state.threats.count(town->id) == 0)
				{
					source = town;
					break;
				}
			}
			if(!source)
				return;
			const ObjectInstanceID hero = source->getGarrisonHero()->id;
			state.cb->swapGarrisonHero(source);
			settle();
			const auto * freed = state.game().getHero(hero);
			if(!freed || freed->isGarrisoned())
				return;
			continue;
		}

		const ObjectInstanceID id = next->id;
		const int3 before = next->visitablePos();
		const int movement = next->movementPointsRemaining();
		explorer->moveOnce(*next, candidates == 1);
		settle();

		const auto * after = state.owns(id) ? state.game().getHero(id) : nullptr;
		if(!after)
		{
			state.heroes.erase(id);
			continue;
		}
		values->refresh(*after);
		if(after->visitablePos() == before && after->movementPointsRemaining() == movement)
			state.memory(after).asleep = true;
	}
}

// ---- dialogs ----------------------------------------------------------------------------------

void ClassicAdventureAI::heroGotLevel(const CGHeroInstance * hero, PrimarySkill, const std::vector<SecondarySkill> & skills, bool, QuestionID questionID)
{
	const ObjectInstanceID id = hero->id;
	answer(questionID, [this, id, skills]()
	{
		const auto * present = state.game().getHero(id);
		if(!present || skills.size() < 2)
			return 0;
		std::vector<Skill> offered;
		for(const SecondarySkill & skill : skills)
			if(skill.getNum() >= 0 && skill.getNum() < SKILL_COUNT)
				offered.push_back(static_cast<Skill>(skill.getNum()));
		if(offered.size() != skills.size())
			return 0;
		return chooseSkill(offered, values->skillHero(*present));
	});
}

void ClassicAdventureAI::commanderGotLevel(const CCommanderInstance *, std::vector<ui32>, bool, QuestionID questionID)
{
	answer(questionID, []() { return 0; });
}

bool ClassicAdventureAI::monsterAnswer(const std::string & text, const std::vector<Component> & components, const CGHeroInstance & hero, const CGCreature & monster)
{
	// accept a free offer, weigh a paid one against the fight, and pursue only if the fight is worth it (11.3)
	for(const Component & component : components)
	{
		if(component.type != ComponentType::RESOURCE)
			continue;
		const int price = component.value.value_or(0);
		const long long troops = static_cast<long long>(monster.getStackCount(SlotID(0))) * monster.getCreatureID().toCreature()->getAIValue();
		return state.self().resources[EGameResID::GOLD] >= price && troops - values->goldValue(price) > objects->fightValue(hero, monster);
	}

	MetaString flee;
	flee.appendTextID("core.advevent.91");
	flee.replaceName(monster.getCreatureID(), monster.getStackCount(SlotID(0)));
	if(text != flee.toString(LIBRARY->generaltexth.get()))
		return true;
	int cost = 0;
	return objects->visitWorth(hero, monster, cost) > 0;
}

int ClassicAdventureAI::blockingAnswer(const std::string & text, const std::vector<Component> & components, bool selection,
	const CGObjectInstance * object, const CGHeroInstance * hero)
{
	if(!selection)
	{
		// every offer to fight, open or enter is taken only if the visit is worth it
		if(!object || !hero)
			return 1;
		if(const auto * monster = dynamic_cast<const CGCreature *>(object))
			return monsterAnswer(text, components, *hero, *monster) ? 1 : 0;
		int cost = 0;
		return objects->visitWorth(*hero, *object, cost) > 0 ? 1 : 0;
	}
	if(components.empty())
		return 0;
	if(!hero)
		return static_cast<int>(components.size());

	// gold or experience: keep the resource if it is worth strictly more
	std::vector<long long> worth;
	for(const Component & component : components)
	{
		long long value = 0;
		if(component.type == ComponentType::RESOURCE || component.type == ComponentType::RESOURCE_PER_DAY)
			value = values->resource(component.subType.as<GameResID>(), component.value.value_or(0));
		else if(component.type == ComponentType::EXPERIENCE)
			value = values->experience(*hero, component.value.value_or(0));
		else if(component.type == ComponentType::PRIM_SKILL)
		{
			const auto skill = component.subType.as<PrimarySkill>();
			const auto & memory = state.memory(hero);
			if(skill == PrimarySkill::SPELL_POWER)
				value = memory.powerValue * 2 + 1;
			else if(skill == PrimarySkill::KNOWLEDGE)
				value = memory.knowledgeValue * 2;
			else // the lower of attack and defense, attack on ties
				value = 100000 - hero->getPrimSkillLevel(skill) * 2 + (skill == PrimarySkill::ATTACK ? 1 : 0);
		}
		worth.push_back(value);
	}
	// experience is taken on ties
	size_t best = 0;
	for(size_t i = 1; i < worth.size(); ++i)
		if(worth[i] > worth[best] || (worth[i] == worth[best] && components[i].type == ComponentType::EXPERIENCE))
			best = i;
	return static_cast<int>(best) + 1;
}

void ClassicAdventureAI::showBlockingDialog(const std::string & text, const std::vector<Component> & components, QuestionID questionID, const int, bool selection, bool, bool)
{
	const ObjectInstanceID objectId = visited ? visited->id : ObjectInstanceID();
	const ObjectInstanceID heroId = visitor;
	answer(questionID, [this, text, components, selection, objectId, heroId]()
	{
		const auto * object = objectId.hasValue() ? state.cb->getObjInstance(objectId) : nullptr;
		const auto * hero = state.owns(heroId) ? state.game().getHero(heroId) : nullptr;
		return blockingAnswer(text, components, selection, object, hero);
	});
}

void ClassicAdventureAI::showGarrisonDialog(const CArmedInstance * up, const CGHeroInstance * down, QuestionID questionID, const MetaString &)
{
	const ObjectInstanceID source = up->id;
	const ObjectInstanceID heroId = down->id;
	answer(questionID, [this, source, heroId]()
	{
		const auto * hero = state.game().getHero(heroId);
		const auto * army = dynamic_cast<const CArmedInstance *>(state.cb->getObjInstance(source));
		if(hero && army)
			kingdom->exchangeArmies(*hero, *army, 40);
		return 0;
	});
}

void ClassicAdventureAI::showTeleportDialog(const CGHeroInstance *, TeleportChannelID, TTeleportExitsList exits, bool, QuestionID questionID)
{
	answer(questionID, [this, exits]()
	{
		for(size_t i = 0; i < exits.size(); ++i)
			if(exits[i].second == explorer->plan.teleportExit)
				return static_cast<int>(i);
		return -1;
	});
}

void ClassicAdventureAI::showMapObjectSelectDialog(QuestionID questionID, const Component &, const MetaString &, const MetaString &, const std::vector<ObjectInstanceID> & offered)
{
	answer(questionID, [this, offered]()
	{
		if(vstd::contains(offered, explorer->plan.town))
			return static_cast<int>(explorer->plan.town.getNum());
		return offered.empty() ? 0 : static_cast<int>(offered.front().getNum());
	});
}

void ClassicAdventureAI::showRecruitmentDialog(const CGDwelling * dwelling, const CArmedInstance * dst, int, QuestionID questionID)
{
	const ObjectInstanceID source = dwelling->id;
	const ObjectInstanceID destination = dst->id;
	answer(questionID, [this, source, destination]()
	{
		const auto * from = dynamic_cast<const CGDwelling *>(state.cb->getObjInstance(source));
		const auto * to = dynamic_cast<const CArmedInstance *>(state.cb->getObjInstance(destination));
		if(from && to)
			// the open recruitment window allows no trades, they were made before entering
			kingdom->recruitAt(*from, *to, dynamic_cast<const CGHeroInstance *>(to), -1, false);
		return 0;
	});
}

void ClassicAdventureAI::showUniversityWindow(const IMarket * market, const CGHeroInstance * visitor, QuestionID questionID)
{
	const ObjectInstanceID marketId = market->getObjInstanceID();
	const ObjectInstanceID heroId = visitor->id;
	const auto offered = market->availableItemsIds(EMarketMode::RESOURCE_SKILL);
	answer(questionID, [this, marketId, heroId, offered]()
	{
		// buy the most valuable wanted skill while the fee is at hand
		for(int i = 0; i < 4; ++i)
		{
			const auto * hero = state.game().getHero(heroId);
			if(!hero || state.self().resources[EGameResID::GOLD] < 2000)
				break;
			const SkillHero data = values->skillHero(*hero);
			SecondarySkill best = SecondarySkill::NONE;
			int bestValue = 0;
			for(const auto & item : offered)
			{
				const SecondarySkill skill = item.as<SecondarySkill>();
				if(!skill.hasValue() || hero->getSecSkillLevel(skill) > 0 || skill.getNum() >= SKILL_COUNT
					|| !data.learnable[skill.getNum()] || !wantsSkill(static_cast<Skill>(skill.getNum()), data))
					continue;
				const int value = values->secondarySkillValue(*hero, skill);
				if(value >= bestValue && value > 0)
				{
					best = skill;
					bestValue = value;
				}
			}
			if(best == SecondarySkill::NONE)
				break;
			state.cb->trade(marketId, EMarketMode::RESOURCE_SKILL, GameResID(EGameResID::GOLD), best, 1, hero);
		}
		return 0;
	});
}

void ClassicAdventureAI::showMarketWindow(const IMarket *, const CGHeroInstance *, QuestionID questionID)
{
	answer(questionID, []() { return 0; });
}

void ClassicAdventureAI::showTavernWindow(const CGObjectInstance *, const CGHeroInstance *, QuestionID questionID)
{
	answer(questionID, []() { return 0; });
}

void ClassicAdventureAI::showHillFortWindow(const CGObjectInstance * object, const CGHeroInstance * visitor)
{
	// upgrades need no answer; they are requested in slot order
	for(int i = 0; i < 7; ++i)
	{
		const SlotID slot(i);
		if(!visitor->hasStackAtSlot(slot))
			continue;
		UpgradeInfo upgrade(visitor->getCreature(slot)->getId());
		state.cb->fillUpgradeInfo(visitor, slot, upgrade);
		if(!upgrade.hasUpgrades())
			continue;
		const CreatureID target = upgrade.getUpgrade();
		if(state.self().resources.canAfford(upgrade.getUpgradeCostsFor(target) * visitor->getStackCount(slot)))
			state.cb->upgradeCreature(visitor, slot, target);
	}
}

void ClassicAdventureAI::heroExchangeStarted(ObjectInstanceID hero1, ObjectInstanceID hero2, QuestionID questionID)
{
	answer(questionID, [this, hero1, hero2]()
	{
		const auto * first = state.game().getHero(hero1);
		const auto * second = state.game().getHero(hero2);
		if(!first || !second || first->getOwner() != state.player || second->getOwner() != state.player || state.difficulty() == 0)
			return 0;
		// the hero with the higher skill sum takes the troops
		const bool firstLeads = Values::skillSum(*first) >= Values::skillSum(*second);
		const CGHeroInstance & strong = firstLeads ? *first : *second;
		const CGHeroInstance & weak = firstLeads ? *second : *first;
		kingdom->exchangeArmies(strong, weak, Values::skillSum(strong) - Values::skillSum(weak));
		exchangeArtifacts(*state.cb, state.self(), weak, strong);
		exchangeArtifacts(*state.cb, state.self(), strong, weak);
		return 0;
	});
}

void ClassicAdventureAI::heroVisit(const CGHeroInstance * hero, const CGObjectInstance * visitedObj, bool start)
{
	if(start)
	{
		visited = visitedObj;
		visitor = hero->id;
	}
}

std::optional<BattleAction> ClassicAdventureAI::makeSurrenderRetreatDecision(const BattleID &, const BattleStateInfoForRetreat &)
{
	// the battle AI decides about retreats itself
	return std::nullopt;
}

void ClassicAdventureAI::battleStart(const BattleID & battleID, const CCreatureSet * army1, const CCreatureSet * army2, int3 tile,
	const CGHeroInstance * hero1, const CGHeroInstance * hero2, BattleSide side, bool replayAllowed)
{
	{
		std::unique_lock lock(mutex);
		inBattle = true;
	}
	CAdventureAI::battleStart(battleID, army1, army2, tile, hero1, hero2, side, replayAllowed);
}

void ClassicAdventureAI::battleEnd(const BattleID & battleID, const BattleResult * br, QuestionID questionID)
{
	CAdventureAI::battleEnd(battleID, br, questionID);
	if(questionID != QuestionID::NONE && state.self().isHuman())
		answer(questionID, []() { return 0; });
}

void ClassicAdventureAI::battleEnded()
{
	std::unique_lock lock(mutex);
	inBattle = false;
	changed.notify_all();
}

}
