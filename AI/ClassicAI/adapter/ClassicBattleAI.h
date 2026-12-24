/*
 * ClassicBattleAI.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../core/Random.h"

#include "../../../lib/callback/CBattleGameInterface.h"

#include <vstd/RNG.h>

#include <deque>

class BattleAction;
class CBattleCallback;

namespace classicai
{

class BattleReader;
struct Decision;

class GameRandom : public IRandom
{
public:
	explicit GameRandom(std::unique_ptr<vstd::RNG> generator) : generator(std::move(generator)) {}
	int range(int low, int high) override;

private:
	std::unique_ptr<vstd::RNG> generator;
};

/// Battle AI that follows the rules of the computer opponent specification
class ClassicBattleAI : public CBattleGameInterface
{
public:
	ClassicBattleAI();
	~ClassicBattleAI() override;

	void initBattleInterface(std::shared_ptr<Environment> ENV, std::shared_ptr<CBattleCallback> CB) override;
	void initBattleInterface(std::shared_ptr<Environment> ENV, std::shared_ptr<CBattleCallback> CB, AutocombatPreferences preferences) override;

	void activeStack(const BattleID & battleID, const CStack * stack) override;
	void yourTacticPhase(const BattleID & battleID, int distance) override;
	void actionFinished(const BattleID & battleID, const BattleAction & action) override;
	void battleStart(const BattleID & battleID, const CCreatureSet * army1, const CCreatureSet * army2, int3 tile, const CGHeroInstance * hero1, const CGHeroInstance * hero2, BattleSide side, bool replayAllowed) override;

private:
	struct Tactics
	{
		bool active = false;
		int pass = 0;
		bool moved = false;
		std::deque<uint32_t> queue;
	};

	std::shared_ptr<Environment> env;
	std::shared_ptr<CBattleCallback> cb;
	std::unique_ptr<GameRandom> random;
	std::unique_ptr<vstd::RNG> spellDie;
	std::map<BattleID, BattleSide> sides;
	std::map<BattleID, Tactics> tactics;
	bool useTactics = true;

	bool useSpells = true;

	bool castSpell(const BattleID & battleID, BattleReader & reader, const CStack * stack, int mover);
	BattleAction toAction(const BattleID & battleID, BattleReader & reader, int mover, const Decision & decision) const;
	std::optional<BattleAction> considerRetreat(const BattleID & battleID, BattleReader & reader, int mover);
	std::optional<BattleAction> creatureCast(const BattleID & battleID, BattleReader & reader, int mover, const Decision & decision) const;
	void fillTacticQueue(const BattleID & battleID);
	void continueTactics(const BattleID & battleID);
};

}
