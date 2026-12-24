/*
 * ClassicBattleAI.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "ClassicBattleAI.h"

#include "BattleReader.h"
#include "../core/BattleDecider.h"

#include "../../../lib/CRandomGenerator.h"
#include "../../../lib/CStack.h"
#include "../../../lib/CPlayerState.h"
#include "../../../lib/battle/BattleAction.h"
#include "../../../lib/battle/CPlayerBattleCallback.h"
#include "../../../lib/battle/Unit.h"
#include "../../../lib/callback/CBattleCallback.h"
#include "../../../lib/callback/IGameInfoCallback.h"
#include "../../../lib/entities/artifact/CArtifact.h"
#include "../../../lib/entities/artifact/CArtifactInstance.h"
#include "../../../lib/mapObjects/CGHeroInstance.h"
#include "../../../lib/mapObjects/CGTownInstance.h"

namespace classicai
{

namespace
{
constexpr int TACTIC_PASSES = 3;
}

int GameRandom::range(int low, int high)
{
	return generator->nextInt(low, high);
}

ClassicBattleAI::ClassicBattleAI()
	: random(std::make_unique<GameRandom>(std::make_unique<CRandomGenerator>()))
{
}

ClassicBattleAI::~ClassicBattleAI() = default;

void ClassicBattleAI::initBattleInterface(std::shared_ptr<Environment> ENV, std::shared_ptr<CBattleCallback> CB)
{
	env = std::move(ENV);
	cb = std::move(CB);
}

void ClassicBattleAI::initBattleInterface(std::shared_ptr<Environment> ENV, std::shared_ptr<CBattleCallback> CB, AutocombatPreferences preferences)
{
	initBattleInterface(std::move(ENV), std::move(CB));
	useTactics = preferences.enableTacticsUsage;
}

void ClassicBattleAI::battleStart(const BattleID & battleID, const CCreatureSet *, const CCreatureSet *, int3, const CGHeroInstance *, const CGHeroInstance *, BattleSide side, bool)
{
	sides[battleID] = side;
}

void ClassicBattleAI::activeStack(const BattleID & battleID, const CStack * stack)
{
	BattleReader reader(cb->getBattle(battleID), *env);
	const int mover = reader.indexOf(stack);
	if(mover < 0)
	{
		cb->battleMakeUnitAction(battleID, BattleAction::makeDefend(stack));
		return;
	}
	// the active stack has waited: the waiting phase of the round has begun
	reader.field.waitingPhase = stack->waited(0);

	CombatModel model(reader.field, reader);
	BattleDecider decider(model, *random);

	Decision decision;
	const Stack & s = reader.field.stacks.at(mover);
	if(s.machine == Machine::CATAPULT)
	{
		const auto * hero = cb->getBattle(battleID)->battleGetOwnerHero(stack);
		decision = decider.catapult(mover, hero && hero->getSecSkillLevel(SecondarySkill::BALLISTICS) > 0);
	}
	else
	{
		if(s.machine != Machine::FIRST_AID_TENT && s.machine != Machine::ARROW_TOWER)
		{
			if(const auto retreat = considerRetreat(battleID, reader, mover))
			{
				cb->battleMakeUnitAction(battleID, *retreat);
				return;
			}
		}
		decision = decider.decide(mover);
	}

	cb->battleMakeUnitAction(battleID, toAction(battleID, reader, mover, decision));
}

BattleAction ClassicBattleAI::toAction(const BattleID & battleID, BattleReader & reader, int mover, const Decision & decision) const
{
	const battle::Unit * unit = reader.unit(mover);
	const Stack & s = reader.field.stacks.at(mover);
	const auto battle = cb->getBattle(battleID);

	const auto wait = [&]()
	{
		return unit->waited(0) ? BattleAction::makeDefend(unit) : BattleAction::makeWait(unit);
	};

	switch(decision.kind)
	{
	case Decision::Kind::WAIT:
	case Decision::Kind::NONE:
		return wait();
	case Decision::Kind::DEFEND:
		break;
	case Decision::Kind::HEAL:
		return BattleAction::makeHeal(unit, reader.unit(decision.target));
	case Decision::Kind::SHOOT:
		if(battle->battleCanShoot(unit, BattleHex(decision.hex)))
			return BattleAction::makeRangedAttack(unit, BattleHex(decision.hex));
		break;
	case Decision::Kind::SHOOT_WALL:
	{
		static constexpr std::array<EWallPart, 8> parts = {EWallPart::UPPER_WALL, EWallPart::OVER_GATE, EWallPart::BELOW_GATE,
			EWallPart::BOTTOM_WALL, EWallPart::GATE, EWallPart::KEEP, EWallPart::UPPER_TOWER, EWallPart::BOTTOM_TOWER};
		if(decision.wall < 0 || !battle->isWallPartAttackable(parts.at(decision.wall)))
			break;
		BattleAction action = BattleAction::makeCatapultShot(unit);
		action.aimToHex(battle->wallPartToBattleHex(parts.at(decision.wall)));
		return action;
	}
	case Decision::Kind::MOVE:
	case Decision::Kind::ATTACK:
	{
		const BattleHex destination(BattleReader::gamePosition(s, decision.hex));
		const BattleHexArray available = battle->battleGetAvailableHexes(unit, false);
		const bool stays = destination == unit->getPosition();
		const bool reachable = stays || available.contains(destination);

		if(decision.kind == Decision::Kind::ATTACK && reachable)
		{
			const Stack & target = reader.field.stacks.at(decision.target);
			for(int direction = 0; direction < (s.wide ? 8 : 6); ++direction)
			{
				const Hex contact = contactHex(decision.hex, s.wide, s.side, direction);
				if(target.occupies(contact))
					return BattleAction::makeMeleeAttack(unit, BattleHex(contact), destination);
			}
			break;
		}
		if(stays)
			return wait();
		if(reachable)
			return BattleAction::makeMove(unit, destination);

		// the game does not allow the whole way: take the part of it that it does allow
		CombatModel model(reader.field, reader);
		const auto way = model.searchPaths(mover, s.speed, 127).pathTo(decision.hex);
		for(auto it = way.rbegin(); it != way.rend(); ++it)
		{
			const BattleHex step(BattleReader::gamePosition(s, *it));
			if(available.contains(step))
				return BattleAction::makeMove(unit, step);
		}
		break;
	}
	}
	return BattleAction::makeDefend(unit);
}

std::optional<BattleAction> ClassicBattleAI::considerRetreat(const BattleID & battleID, BattleReader & reader, int mover)
{
	const auto battle = cb->getBattle(battleID);
	const int side = reader.field.stacks.at(mover).controller();
	const auto battleSide = static_cast<BattleSide>(side);

	// an automatically played human side is never made to flee, and neutral armies have nowhere to go
	if(!reader.field.computer.at(side) || !playerID.isValidPlayer())
		return std::nullopt;

	const CGHeroInstance * hero = battle->battleGetFightingHero(battleSide);
	const PlayerState * player = env->game()->getPlayerState(playerID);
	if(!hero || !player || !battle->battleCanFlee())
		return std::nullopt;

	RetreatInfo info;
	info.hasHero = true;
	const CGTownInstance * defended = battle->battleGetDefendedTown();
	for(const auto * town : player->getTowns())
		if(town->hasBuilt(BuildingID::TAVERN))
			++info.townsWithTavern;
	info.onlyTownBesieged = battleSide == BattleSide::DEFENDER && info.townsWithTavern == 1
		&& defended && defended->hasBuilt(BuildingID::TAVERN);

	for(const auto & [slot, artifact] : hero->artifactsWorn)
		info.artifactValue += artifact.getArt()->getType()->getPrice() / 2;
	for(const auto & slot : hero->artifactsInBackpack)
		info.artifactValue += slot.getArt()->getType()->getPrice() / 2;
	info.experience = hero->exp;
	info.gold = player->resources[EGameResID::GOLD];
	info.ransom = std::max(0, battle->battleGetSurrenderCost());

	CombatModel model(reader.field, reader);
	BattleDecider decider(model, *random);
	const bool retreat = decider.shouldRetreat(side, info);
	for(auto & stack : reader.field.stacks)
		stack.forecastDamage = 0;

	if(!retreat)
		return std::nullopt;
	return BattleAction::makeRetreat(battleSide);
}

void ClassicBattleAI::yourTacticPhase(const BattleID & battleID, int distance)
{
	auto & state = tactics[battleID];
	state = Tactics{};
	state.active = true;
	if(useTactics && distance > 0)
		fillTacticQueue(battleID);
	continueTactics(battleID);
}

void ClassicBattleAI::fillTacticQueue(const BattleID & battleID)
{
	auto & state = tactics[battleID];
	const BattleSide side = sides.at(battleID);
	for(const auto * unit : cb->getBattle(battleID)->battleGetUnitsIf([side](const battle::Unit * u)
	{
		return u->alive() && u->unitSide() == side && !u->isTurret() && u->getMovementRange(0) > 0;
	}))
		state.queue.push_back(unit->unitId());
}

void ClassicBattleAI::continueTactics(const BattleID & battleID)
{
	auto & state = tactics[battleID];
	const BattleSide side = sides.at(battleID);

	while(state.active)
	{
		if(state.queue.empty())
		{
			if(!state.moved || ++state.pass >= TACTIC_PASSES)
				break;
			state.moved = false;
			fillTacticQueue(battleID);
			continue;
		}

		const uint32_t id = state.queue.front();
		state.queue.pop_front();

		const auto * unit = cb->getBattle(battleID)->battleGetUnitByID(id);
		if(!unit || !unit->alive())
			continue;

		BattleReader reader(cb->getBattle(battleID), *env);
		const int mover = reader.indexOf(unit);
		if(mover < 0)
			continue;

		const Stack & s = reader.field.stacks.at(mover);
		const BattleHexArray available = cb->getBattle(battleID)->battleGetAvailableHexes(unit, false);
		for(const auto & hex : available)
		{
			const Hex base = s.wide ? BattleReader::baseOf(unit) - unit->getPosition().toInt() + hex.toInt() : hex.toInt();
			if(onField(base))
				reader.field.placementZone.set(base);
		}
		reader.field.placementZone.set(s.position);

		CombatModel model(reader.field, reader);
		BattleDecider decider(model, *random);
		const Decision decision = decider.placement(mover);

		// attacks of the melee routine become moves to the hex they would be made from
		if(decision.kind != Decision::Kind::MOVE && decision.kind != Decision::Kind::ATTACK)
			continue;
		const BattleHex destination(BattleReader::gamePosition(s, decision.hex));
		if(destination == unit->getPosition() || !available.contains(destination))
			continue;

		state.moved = true;
		cb->battleMakeTacticAction(battleID, BattleAction::makeMove(unit, destination));
		return;
	}

	if(state.active)
	{
		state.active = false;
		cb->battleMakeTacticAction(battleID, BattleAction::makeEndTacticsPhase(side));
	}
}

void ClassicBattleAI::actionFinished(const BattleID & battleID, const BattleAction &)
{
	const auto it = tactics.find(battleID);
	if(it != tactics.end() && it->second.active && cb->getBattle(battleID)->battleTacticDist() > 0)
		continueTactics(battleID);
}

}
