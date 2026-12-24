/*
 * ComputerBattles.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "BattleProcessor.h"

// optional rules for battles of computer players, enabled by game settings

#include "BattleResultProcessor.h"
#include "../CGameHandler.h"

#include "../../lib/CPlayerState.h"
#include "../../lib/CStack.h"
#include "../../lib/IGameSettings.h"
#include "../../lib/battle/BattleInfo.h"
#include "../../lib/battle/CUnitState.h"
#include "../../lib/battle/QuickBattleSetup.h"
#include "../../lib/callback/IGameInfoCallback.h"
#include "../../lib/entities/artifact/CArtifact.h"
#include "../../lib/entities/artifact/CArtifactInstance.h"
#include "../../lib/gameState/CGameState.h"
#include "../../lib/mapObjects/CGHeroInstance.h"
#include "../../lib/mapObjects/CGTownInstance.h"
#include "../../lib/networkPacks/PacksForClient.h"
#include "../../lib/networkPacks/PacksForClientBattle.h"
#include "../../lib/networkPacks/StackLocation.h"

#include <vstd/RNG.h>

bool BattleProcessor::isComputer(PlayerColor player) const
{
	if(!player.isValidPlayer())
		return true;
	const auto * state = gameHandler->gameInfo().getPlayerState(player);
	return !state->isHuman();
}

bool BattleProcessor::resolvesQuickly(PlayerColor attacker, PlayerColor defender) const
{
	return gameHandler->gameInfo().getSettings().getBoolean(EGameSettings::COMBAT_AI_BATTLES_QUICK_RESOLVE)
		&& isComputer(attacker) && isComputer(defender);
}

void BattleProcessor::arrangeComputerArmies(const BattleSideArray<const CArmedInstance *> & armies, const BattleSideArray<const CGHeroInstance *> & heroes)
{
	if(!gameHandler->gameInfo().getSettings().getBoolean(EGameSettings::COMBAT_AI_ARRANGES_ARMY))
		return;

	for(const BattleSide side : {BattleSide::ATTACKER, BattleSide::DEFENDER})
	{
		const BattleSide other = side == BattleSide::ATTACKER ? BattleSide::DEFENDER : BattleSide::ATTACKER;
		const PlayerColor owner = armies[side]->getOwner();
		const PlayerColor opponent = armies[other]->getOwner();
		// neutral armies are not players, and only a human is worth the effort
		if(!owner.isValidPlayer() || !isComputer(owner) || !opponent.isValidPlayer() || isComputer(opponent))
			continue;
		if(side == BattleSide::DEFENDER)
		{
			const auto tactics = [](const CGHeroInstance * hero) { return hero ? hero->getSecSkillLevel(SecondarySkill::TACTICS) : 0; };
			if(!heroes[side] || tactics(heroes[side]) <= tactics(heroes[other]))
				continue;
		}

		quickbattle::ArrangeInput input;
		input.ownStrength = quickbattle::heroStrength(heroes[side]);
		input.enemyStrength = quickbattle::heroStrength(heroes[other]);
		input.enemy = quickbattle::armyFromGame(*armies[other]);
		quickbattle::Army army = quickbattle::armyFromGame(*armies[side]);

		const ObjectInstanceID id = armies[side]->id;
		for(const auto & operation : quickbattle::arrangeArmy(army, input))
		{
			const StackLocation from(id, SlotID(operation.from));
			const StackLocation to(id, SlotID(operation.to));
			switch(operation.kind)
			{
			case quickbattle::ArmyOperation::Kind::MERGE:
				gameHandler->moveStack(from, to, -1);
				break;
			case quickbattle::ArmyOperation::Kind::SPLIT:
				gameHandler->moveStack(from, to, operation.count);
				break;
			case quickbattle::ArmyOperation::Kind::SWAP:
				gameHandler->swapStacks(from, to);
				break;
			}
		}
	}
}

void BattleProcessor::resolveQuickly(const BattleID & battleID)
{
	const BattleInfo * battle = gameHandler->gameState().getBattle(battleID);
	auto & random = gameHandler->getRandomGenerator();

	const auto * attackerHero = battle->battleGetFightingHero(BattleSide::ATTACKER);
	const auto * defenderHero = battle->battleGetFightingHero(BattleSide::DEFENDER);
	quickbattle::Battle model = quickbattle::fromGame(
		*battle->battleGetArmyObject(BattleSide::ATTACKER), attackerHero,
		*battle->battleGetArmyObject(BattleSide::DEFENDER), defenderHero,
		battle->battleGetDefendedTown());

	for(auto & side : model.sides)
		side.modifier = (75 + random.nextInt(0, 50)) / 100.0;
	quickbattle::setUp(model);
	quickbattle::resolve(model);

	BattleUnitsChanged changes;
	changes.battleID = battleID;
	for(const CStack * stack : battle->battleGetAllStacks(true))
	{
		const int slot = stack->unitSlot().getNum();
		if(slot < 0)
			continue;
		const auto & side = model.sides[static_cast<int>(stack->unitSide())];
		int count = 0;
		for(const auto & s : side.stacks)
			if(s.slot == slot)
				count = s.count;

		auto state = stack->acquireState();
		int64_t difference = state->getAvailableHealth() - static_cast<int64_t>(count) * state->getMaxHealth();
		if(difference == 0 || (difference < 0 && stack->alive() && count <= state->getCount()))
			continue;
		int64_t healthDelta = -difference;
		if(difference > 0)
			state->damage(difference);
		else
		{
			int64_t amount = -difference;
			state->heal(amount, EHealLevel::RESURRECT, EHealPower::PERMANENT);
			healthDelta = amount;
		}
		UnitChanges change(stack->unitId(), UnitChanges::EOperation::UPDATE);
		change.data = state->save();
		change.healthDelta = healthDelta;
		changes.changedStacks.push_back(change);
	}
	if(!changes.changedStacks.empty())
		gameHandler->sendAndApply(changes);

	for(const BattleSide side : {BattleSide::ATTACKER, BattleSide::DEFENDER})
	{
		const auto * hero = side == BattleSide::ATTACKER ? attackerHero : defenderHero;
		if(!hero)
			continue;
		SetMana mana(hero->id, model.sides[static_cast<int>(side)].hero.mana, ChangeValueMode::ABSOLUTE);
		gameHandler->sendAndApply(mana);
	}

	const BattleSide winner = quickbattle::attackerWins(model) ? BattleSide::ATTACKER : BattleSide::DEFENDER;
	const auto * winnerHero = winner == BattleSide::ATTACKER ? attackerHero : defenderHero;
	const auto * loserHero = winner == BattleSide::ATTACKER ? defenderHero : attackerHero;

	// a defeated hero mostly counts as having fled: he keeps his artifacts and can be hired again
	EBattleResult result = EBattleResult::NORMAL;
	if(winnerHero && loserHero)
	{
		if(random.nextInt(0, 100) < 60)
			result = EBattleResult::ESCAPE;

		if(gameHandler->gameInfo().getSettings().getBoolean(EGameSettings::COMBAT_QUICK_RESOLVE_LOSER_TAKES_ARTIFACTS))
		{
			// the original hands the loot to the defeated hero, who leaves the map with it
			BulkMoveArtifacts pack(winnerHero->getOwner(), winnerHero->id, loserHero->id, false);
			auto free = static_cast<int>(loserHero->artifactsInBackpack.size());
			const int capacity = static_cast<int>(gameHandler->gameInfo().getSettings().getInteger(EGameSettings::HEROES_BACKPACK_CAP));
			const auto take = [&](const ArtifactPosition & position, const CArtifactInstance * artifact)
			{
				const ArtifactID type = artifact->getTypeId();
				if(type == ArtifactID::GRAIL || type == ArtifactID::SPELLBOOK || artifact->getType()->isBig() || (capacity >= 0 && free >= capacity))
					return;
				pack.artsPack0.emplace_back(position, ArtifactPosition(ArtifactPosition::BACKPACK_START + free++));
			};
			for(const auto & [position, slot] : winnerHero->artifactsWorn)
				if(!slot.locked)
					take(position, slot.getArt());
			for(const auto & slot : winnerHero->artifactsInBackpack)
				take(winnerHero->getArtPos(slot.getArt()), slot.getArt());
			if(!pack.artsPack0.empty())
				gameHandler->sendAndApply(pack);
			result = EBattleResult::ESCAPE;
		}
	}
	setBattleResult(*battle, result, winner);
}
