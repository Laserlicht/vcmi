/*
 * ClassicBattleAITest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "../server/battles/BattleTestFixture.h"

#include "AI/ClassicAI/adapter/ClassicBattleAI.h"
#include "lib/CPlayerState.h"
#include "lib/StartInfo.h"
#include "lib/battle/BattleAction.h"
#include "lib/battle/CPlayerBattleCallback.h"
#include "lib/callback/CBattleCallback.h"
#include "lib/mapObjects/CGHeroInstance.h"
#include "lib/mapObjects/CGTownInstance.h"
#include "server/CGameHandler.h"
#include "server/activities/ActivityProcessor.h"
#include "server/activities/BattleActivities.h"
#include "server/battles/BattleProcessor.h"

namespace test
{

/// Keeps what the AI asks for, so that the test can hand it to the server and see whether it is accepted
class RecordingCallback : public CBattleCallback
{
public:
	std::vector<BattleAction> actions;

	explicit RecordingCallback(PlayerColor player) : CBattleCallback(player, nullptr) {}

	void battleMakeSpellAction(const BattleID &, const BattleAction & action) override { actions.push_back(action); }
	void battleMakeUnitAction(const BattleID &, const BattleAction & action) override { actions.push_back(action); }
	void battleMakeTacticAction(const BattleID &, const BattleAction & action) override { actions.push_back(action); }
};

class ClassicBattleAITest : public BattleTestFixture
{
public:
	struct Player
	{
		std::shared_ptr<RecordingCallback> callback;
		std::shared_ptr<classicai::ClassicBattleAI> ai;
	};

	std::array<Player, 2> players;
	std::vector<BattleAction> history;

	void SetUp() override
	{
		BattleTestFixture::SetUp();
		startGame();
	}

	void field()
	{
		startBattle();
		battle()->stacks.clear();
	}

	void connect()
	{
		// the server ends a battle through the activity that started it
		gameHandler->activities->addActivity(std::make_shared<BattleActivity>(gameHandler.get(), battle()));

		for(const BattleSide side : {BattleSide::ATTACKER, BattleSide::DEFENDER})
		{
			const PlayerColor color = battle()->sideToPlayer(side);
			Player & player = players[static_cast<int>(side)];
			player.callback = std::make_shared<RecordingCallback>(color);
			player.callback->onBattleStarted(battle());
			player.ai = std::make_shared<classicai::ClassicBattleAI>();
			player.ai->playerID = color;
			player.ai->initBattleInterface(gameHandler, player.callback);
			player.ai->battleStart(BattleID(0), nullptr, nullptr, int3(), nullptr, nullptr, side, false);
		}
	}

	/// Lets the AI of the active stack act once; the server has to accept what it asks for
	BattleAction step()
	{
		const auto * active = battle()->battleActiveUnit();
		EXPECT_NE(active, nullptr);
		if(!active)
			return {};

		Player & player = players[static_cast<int>(battle()->playerToSide(battle()->battleGetOwner(active)))];
		player.callback->actions.clear();
		player.ai->activeStack(BattleID(0), battle()->getStack(active->unitId()));

		EXPECT_EQ(player.callback->actions.size(), 1U);
		if(player.callback->actions.empty())
			return {};

		const BattleAction action = player.callback->actions.front();
		history.push_back(action);
		if(std::getenv("CLASSIC_AI_TRACE"))
			std::cout << action.toString() << std::endl;
		EXPECT_TRUE(act(action)) << "server rejected " << action.toString();
		return action;
	}

	/// Makes the stack the active one and lets its AI act
	BattleAction stepWith(const CStack * stack)
	{
		battle()->activeStack = stack->unitId();
		return step();
	}

	void playToTheEnd(int limit = 600)
	{
		for(int i = 0; i < limit && server.battleResults.empty() && !HasFailure(); ++i)
			step();
		EXPECT_FALSE(server.battleResults.empty()) << "battle did not end";
	}

	bool castByHero(const SpellID & spell) const
	{
		return std::any_of(history.begin(), history.end(), [&](const BattleAction & action)
		{
			return action.actionType == BattleActionID::HERO_SPELL && action.spell == spell;
		});
	}

	CStack * put(BattleSide side, const std::string & creature, int x, int y, int count)
	{
		return addStack(side, creatureByName("core:" + creature), BattleHex(x, y), count);
	}

	void teach(CGHeroInstance * hero, std::initializer_list<SpellID> spells, int mastery, int power)
	{
		for(const SpellID & spell : spells)
			teachSpell(hero, spell);
		setMagicMastery(hero, mastery);
		hero->setPrimarySkill(PrimarySkill::SPELL_POWER, power, ChangeValueMode::ABSOLUTE);
		hero->setPrimarySkill(PrimarySkill::KNOWLEDGE, 20, ChangeValueMode::ABSOLUTE);
	}
};

TEST_F(ClassicBattleAITest, plays_a_mixed_field_battle_with_many_spells)
{
	const std::initializer_list<SpellID> spells = {
		SpellID::MAGIC_ARROW, SpellID::LIGHTNING_BOLT, SpellID::CHAIN_LIGHTNING, SpellID::FIREBALL, SpellID::FROST_RING,
		SpellID::HASTE, SpellID::SLOW, SpellID::BLESS, SpellID::CURSE, SpellID::SHIELD, SpellID::STONE_SKIN,
		SpellID::BLIND, SpellID::DISPEL, SpellID::CURE, SpellID::RESURRECTION, SpellID::TELEPORT, SpellID::SACRIFICE,
		SpellID::HYPNOTIZE, SpellID::ANTI_MAGIC, SpellID::PRAYER, SpellID::CLONE, SpellID::SUMMON_FIRE_ELEMENTAL,
		SpellID::COUNTERSTRIKE, SpellID::DISRUPTING_RAY, SpellID::FORGETFULNESS, SpellID::MAGIC_MIRROR};
	teach(attackerSideHero, spells, 3, 8);
	teach(defenderSideHero, spells, 2, 6);
	field();
	put(BattleSide::ATTACKER, "archer", 1, 1, 40);
	put(BattleSide::ATTACKER, "griffin", 1, 3, 20);
	put(BattleSide::ATTACKER, "swordsman", 1, 5, 25);
	put(BattleSide::ATTACKER, "archangel", 2, 7, 3);
	put(BattleSide::ATTACKER, "enchanter", 1, 9, 6);
	put(BattleSide::DEFENDER, "lich", 15, 1, 15);
	put(BattleSide::DEFENDER, "cerberus", 15, 3, 20);
	put(BattleSide::DEFENDER, "hydra", 15, 5, 6);
	put(BattleSide::DEFENDER, "pitLord", 15, 7, 8);
	put(BattleSide::DEFENDER, "masterGenie", 15, 9, 10);
	beginCombat();
	connect();

	playToTheEnd();
}

TEST_F(ClassicBattleAITest, plays_wide_flying_and_breathing_creatures)
{
	field();
	put(BattleSide::ATTACKER, "blackDragon", 1, 1, 3);
	put(BattleSide::ATTACKER, "fairieDragon", 1, 3, 6);
	put(BattleSide::ATTACKER, "ogreMage", 1, 5, 15);
	put(BattleSide::ATTACKER, "harpy", 1, 7, 30);
	put(BattleSide::ATTACKER, "champion", 1, 9, 6);
	put(BattleSide::DEFENDER, "magmaElemental", 15, 1, 12);
	put(BattleSide::DEFENDER, "giant", 15, 3, 4);
	put(BattleSide::DEFENDER, "unicorn", 15, 5, 8);
	put(BattleSide::DEFENDER, "efreetSultan", 15, 7, 10);
	put(BattleSide::DEFENDER, "cyclop", 15, 9, 8);
	beginCombat();
	connect();

	playToTheEnd();
}

TEST_F(ClassicBattleAITest, besieges_a_town)
{
	teach(attackerSideHero, {SpellID::EARTHQUAKE, SpellID::TELEPORT, SpellID::HASTE}, 3, 5);
	startSiege();
	battle()->stacks.erase(std::remove_if(battle()->stacks.begin(), battle()->stacks.end(), [](const auto & stack)
	{
		return stack->unitSlot().getNum() >= 0;
	}), battle()->stacks.end());
	put(BattleSide::ATTACKER, "archer", 1, 1, 60);
	put(BattleSide::ATTACKER, "swordsman", 1, 3, 60);
	put(BattleSide::ATTACKER, "champion", 1, 7, 15);
	put(BattleSide::ATTACKER, "cyclopKing", 1, 9, 8);
	put(BattleSide::DEFENDER, "marksman", 14, 3, 30);
	put(BattleSide::DEFENDER, "royalGriffin", 14, 7, 10);
	beginCombat();
	connect();

	playToTheEnd();
	EXPECT_FALSE(server.catapultAttacks.empty());
}

TEST_F(ClassicBattleAITest, fights_for_a_human_in_automatic_combat)
{
	gameState()->getStartInfo()->getIthPlayersSettings(PlayerColor(0)).connectedPlayerIDs.insert(PlayerConnectionID(1));
	teach(attackerSideHero, {SpellID::MAGIC_ARROW, SpellID::HASTE}, 1, 3);
	field();
	put(BattleSide::ATTACKER, "swordsman", 1, 3, 25);
	put(BattleSide::ATTACKER, "firstAidTent", 1, 7, 1);
	put(BattleSide::DEFENDER, "swordsman", 15, 3, 10);
	beginCombat();
	connect();

	playToTheEnd();
}

TEST_F(ClassicBattleAITest, arranges_its_stacks_in_the_tactics_phase)
{
	field();
	put(BattleSide::ATTACKER, "archer", 1, 1, 40);
	put(BattleSide::ATTACKER, "swordsman", 1, 3, 25);
	put(BattleSide::DEFENDER, "cerberus", 15, 3, 20);
	battle()->tacticDistance = 7;
	battle()->tacticsSide = BattleSide::ATTACKER;
	connect();

	Player & player = players[0];
	player.ai->yourTacticPhase(BattleID(0), 7);
	for(int i = 0; i < 20 && battle()->tacticDistance > 0; ++i)
	{
		ASSERT_EQ(player.callback->actions.size(), 1U);
		const BattleAction action = player.callback->actions.front();
		player.callback->actions.clear();
		ASSERT_TRUE(gameHandler->battles->makePlayerBattleAction(BattleID(0), PlayerColor(0), action)) << action.toString();
		player.ai->actionFinished(BattleID(0), action);
	}
	EXPECT_EQ(battle()->tacticDistance, 0);
}

TEST_F(ClassicBattleAITest, teleports_a_slow_stack_to_its_target)
{
	teach(attackerSideHero, {SpellID::TELEPORT}, 3, 5);
	field();
	auto * slow = put(BattleSide::ATTACKER, "ironGolem", 1, 5, 200);
	put(BattleSide::DEFENDER, "monk", 15, 5, 20);
	beginCombat();
	connect();

	stepWith(slow);
	EXPECT_TRUE(castByHero(SpellID::TELEPORT));
}

TEST_F(ClassicBattleAITest, sacrifices_a_small_stack_for_a_large_one)
{
	teach(attackerSideHero, {SpellID::SACRIFICE}, 3, 20);
	field();
	auto * wounded = put(BattleSide::ATTACKER, "archangel", 2, 3, 6);
	put(BattleSide::ATTACKER, "pikeman", 1, 7, 100);
	put(BattleSide::DEFENDER, "blackDragon", 15, 5, 6);
	beginCombat();
	connect();
	injure(wounded, 4 * 250);

	stepWith(wounded);
	EXPECT_TRUE(castByHero(SpellID::SACRIFICE));
}

TEST_F(ClassicBattleAITest, hypnotizes_an_enemy_next_to_its_own_army)
{
	teach(attackerSideHero, {SpellID::HYPNOTIZE}, 3, 20);
	field();
	auto * own = put(BattleSide::ATTACKER, "pikeman", 2, 5, 30);
	put(BattleSide::DEFENDER, "champion", 10, 5, 4);
	put(BattleSide::DEFENDER, "swordsman", 12, 5, 60);
	beginCombat();
	connect();

	stepWith(own);
	EXPECT_TRUE(castByHero(SpellID::HYPNOTIZE));
}

TEST_F(ClassicBattleAITest, dispels_the_slow_of_its_army)
{
	// at Expert the original only counts the enemies, so the own army is freed at Advanced
	teach(attackerSideHero, {SpellID::DISPEL}, 2, 5);
	teach(defenderSideHero, {SpellID::SLOW}, 3, 10);
	field();
	auto * own = put(BattleSide::ATTACKER, "swordsman", 1, 5, 100);
	put(BattleSide::DEFENDER, "swordsman", 15, 5, 80);
	beginCombat();
	ASSERT_TRUE(castOn(defenderSideHero, SpellID::SLOW, own));
	connect();

	stepWith(own);
	EXPECT_TRUE(castByHero(SpellID::DISPEL));
}

TEST_F(ClassicBattleAITest, archangel_raises_the_fallen)
{
	field();
	auto * angel = put(BattleSide::ATTACKER, "archangel", 2, 3, 4);
	auto * fallen = put(BattleSide::ATTACKER, "swordsman", 1, 7, 100);
	put(BattleSide::DEFENDER, "swordsman", 15, 5, 50);
	beginCombat();
	connect();
	injure(fallen, 60 * 35);

	const BattleAction action = stepWith(angel);
	EXPECT_EQ(action.actionType, BattleActionID::UNIT_SPELL);
	EXPECT_EQ(action.spell, SpellID(SpellID::RESURRECTION));
}

TEST_F(ClassicBattleAITest, pit_lord_raises_demons)
{
	field();
	auto * lord = put(BattleSide::ATTACKER, "pitLord", 2, 3, 20);
	auto * victim = put(BattleSide::ATTACKER, "swordsman", 2, 7, 40);
	put(BattleSide::DEFENDER, "swordsman", 15, 5, 30);
	beginCombat();
	connect();
	injure(victim, 40 * 35);

	const BattleAction action = stepWith(lord);
	EXPECT_EQ(action.actionType, BattleActionID::UNIT_SPELL);
}

TEST_F(ClassicBattleAITest, master_genie_enchants_an_ally)
{
	field();
	auto * genie = put(BattleSide::ATTACKER, "masterGenie", 1, 1, 2);
	put(BattleSide::ATTACKER, "champion", 2, 5, 40);
	put(BattleSide::DEFENDER, "champion", 14, 5, 40);
	beginCombat();
	connect();

	bool enchanted = false;
	// the genie skips the search by chance
	for(int i = 0; i < 6 && !enchanted && genie->alive() && genie->canCast(); ++i)
		enchanted = stepWith(genie).actionType == BattleActionID::RANDOM_SPELL;
	EXPECT_TRUE(enchanted);
}

TEST_F(ClassicBattleAITest, faerie_dragon_casts_its_rolled_spell)
{
	field();
	auto * dragon = put(BattleSide::ATTACKER, "fairieDragon", 2, 3, 10);
	put(BattleSide::DEFENDER, "swordsman", 15, 5, 80);
	beginCombat();
	connect();

	const BattleAction action = stepWith(dragon);
	EXPECT_EQ(action.actionType, BattleActionID::UNIT_SPELL);
}

}
