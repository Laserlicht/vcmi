/*
 * ClassicAdventureAI.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "Explorer.h"

#include "../../../../lib/callback/CAdventureAI.h"

#include <condition_variable>
#include <deque>
#include <thread>

class CGCreature;

namespace classicai
{

/// Kingdom AI of the computer opponent specification
class ClassicAdventureAI : public CAdventureAI
{
public:
	ClassicAdventureAI();
	~ClassicAdventureAI() override;

	std::string getBattleAIName() const override;

	void initGameInterface(std::shared_ptr<Environment> ENV, std::shared_ptr<CCallback> CB) override;
	void finish() override;

	void yourTurn(QuestionID questionID) override;
	void heroGotLevel(const CGHeroInstance * hero, PrimarySkill pskill, const std::vector<SecondarySkill> & skills, bool moreLevelsFollow, QuestionID questionID) override;
	void commanderGotLevel(const CCommanderInstance * commander, std::vector<ui32> skills, bool moreLevelsFollow, QuestionID questionID) override;
	void showBlockingDialog(const std::string & text, const std::vector<Component> & components, QuestionID questionID, const int soundID, bool selection, bool cancel, bool safeToAutoaccept) override;
	void showGarrisonDialog(const CArmedInstance * up, const CGHeroInstance * down, QuestionID questionID, const MetaString & customTitle) override;
	void showTeleportDialog(const CGHeroInstance * hero, TeleportChannelID channel, TTeleportExitsList exits, bool impassable, QuestionID questionID) override;
	void showMapObjectSelectDialog(QuestionID questionID, const Component & icon, const MetaString & title, const MetaString & description, const std::vector<ObjectInstanceID> & objects) override;
	void showRecruitmentDialog(const CGDwelling * dwelling, const CArmedInstance * dst, int level, QuestionID questionID) override;
	void showUniversityWindow(const IMarket * market, const CGHeroInstance * visitor, QuestionID questionID) override;
	void showMarketWindow(const IMarket * market, const CGHeroInstance * visitor, QuestionID questionID) override;
	void showTavernWindow(const CGObjectInstance * object, const CGHeroInstance * visitor, QuestionID questionID) override;
	void showHillFortWindow(const CGObjectInstance * object, const CGHeroInstance * visitor) override;
	void heroExchangeStarted(ObjectInstanceID hero1, ObjectInstanceID hero2, QuestionID questionID) override;
	void askToAssembleArtifact(const ArtifactLocation & location) override;
	void heroVisit(const CGHeroInstance * visitor, const CGObjectInstance * visitedObj, bool start) override;
	std::optional<BattleAction> makeSurrenderRetreatDecision(const BattleID & battleID, const BattleStateInfoForRetreat & battleState) override;

	void battleStart(const BattleID & battleID, const CCreatureSet * army1, const CCreatureSet * army2, int3 tile,
		const CGHeroInstance * hero1, const CGHeroInstance * hero2, BattleSide side, bool replayAllowed) override;
	void battleEnd(const BattleID & battleID, const BattleResult * br, QuestionID questionID) override;
	/// The battle is over for the turn only once its casualties are applied
	void battleEnded() override;

private:
	struct Interrupted {};

	AiState state;
	std::unique_ptr<Values> values;
	std::unique_ptr<Objects> objects;
	std::unique_ptr<Kingdom> kingdom;
	std::unique_ptr<Explorer> explorer;

	std::mutex mutex;
	std::condition_variable changed;
	std::deque<std::pair<QuestionID, std::function<int()>>> questions;
	int openQuestions = 0;
	bool inBattle = false;
	bool eventful = false; ///< something happened that further dialogs may follow
	bool stopping = false;
	std::thread turnThread;
	std::thread answerThread;
	const CGObjectInstance * visited = nullptr;
	ObjectInstanceID visitor;

	/// Answers are computed and sent by a thread of their own, the turn may be waiting for them
	void answer(QuestionID question, std::function<int()> decide);
	/// Work for the answering thread that no question belongs to
	void later(std::function<void()> task);
	void answerLoop();
	/// Waits until no dialog is open and no battle runs; the turn thread releases the game state meanwhile
	void settle();
	bool levelUpPending() const;
	void makeTurn();
	void movementPhase();
	int blockingAnswer(const std::string & text, const std::vector<Component> & components, bool selection, const CGObjectInstance * object, const CGHeroInstance * hero);
	bool monsterAnswer(const std::string & text, const std::vector<Component> & components, const CGHeroInstance & hero, const CGCreature & monster);
};

}
