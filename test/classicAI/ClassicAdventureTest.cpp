/*
 * ClassicAdventureTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "mock/TinyMapGameTest.h"
#include "mock/GameHandlerTestClient.h"

#include "AI/ClassicAI/adapter/adventure/Explorer.h"
#include "AI/ClassicAI/adapter/adventure/Puzzle.h"

#include "lib/CPlayerState.h"
#include "lib/CRandomGenerator.h"
#include "lib/GameLibrary.h"
#include "lib/callback/CCallback.h"
#include "lib/entities/artifact/CArtifactInstance.h"
#include "lib/mapObjects/CGHeroInstance.h"

namespace
{
const PlayerColor PLAYER(0);

ArtifactID artifact(const std::string & name)
{
	return ArtifactID(ArtifactID::decode("core:" + name));
}

/// The parts of the kingdom AI against a server that checks every request
class ClassicAdventureTest : public TinyMapGameTest
{
public:
	const Services * gameServices() override { return LIBRARY; }

protected:
	TinyH3M::TinyH3MBuilder builder()
	{
		TinyH3M::TinyH3MBuilder result(EMapFormat::SOD);
		// without an opponent the game would be won at once, and the server would refuse every request
		result.size(36, false).playerActive(PLAYER).playerActive(PlayerColor(1));
		result.hero({34, 34, 0}, HeroTypeID(8), PlayerColor(1));
		return result;
	}

	void start(TinyH3M::TinyH3MBuilder map)
	{
		startWithMap(std::move(map));
		revealMap(PLAYER);
		client = std::make_unique<GameHandlerTestClient>(gameState(), PLAYER);
		state.cb = makeCallback(PLAYER, client.get());
		state.player = PLAYER;
		state.random = std::make_unique<classicai::GameRandom>(std::make_unique<CRandomGenerator>());
		values = std::make_unique<classicai::Values>(state);
		objects = std::make_unique<classicai::Objects>(state, *values);
		kingdom = std::make_unique<classicai::Kingdom>(state, *values, *objects, []() {});
		explorer = std::make_unique<classicai::Explorer>(state, *values, *objects, *kingdom, []() {});
	}

	CGHeroInstance * heroAt(const int3 & position) const
	{
		for(auto * hero : findAll<CGHeroInstance>())
			if(hero->anchorPos() == position)
				return hero;
		return nullptr;
	}

	/// The server lets two heroes exchange only while they meet
	void meet(CGHeroInstance & visitor, const CGHeroInstance & other)
	{
		visitor.setMovementPoints(1500);
		state.cb->moveHero(&visitor, visitor.convertFromVisitablePos(other.visitablePos()), false, EPathfindingLayer::LAND);
	}

	static ArtifactID worn(const CGHeroInstance & hero, const ArtifactPosition & slot)
	{
		const auto * present = hero.getArt(slot);
		return present ? present->getTypeId() : ArtifactID(ArtifactID::NONE);
	}

	static int total(const CGHeroInstance & hero)
	{
		int result = 0;
		for(const auto & [slot, stack] : hero.Slots())
			result += stack->getCount();
		return result;
	}

	std::unique_ptr<GameHandlerTestClient> client;
	classicai::AiState state;
	std::unique_ptr<classicai::Values> values;
	std::unique_ptr<classicai::Objects> objects;
	std::unique_ptr<classicai::Kingdom> kingdom;
	std::unique_ptr<classicai::Explorer> explorer;
};

TEST_F(ClassicAdventureTest, equips_the_stronger_weapon_from_the_backpack)
{
	auto map = builder();
	map.hero({5, 5, 0}, HeroTypeID(0), PLAYER)
		.heroGarrison({{CreatureID::ARCHER, 20}})
		.heroEquipped({{ArtifactPosition::RIGHT_HAND, artifact("centaurAxe")}})
		.heroBackpack({artifact("swordOfJudgement")});
	start(std::move(map));
	auto * hero = heroAt({5, 5, 0});
	ASSERT_NE(hero, nullptr);

	kingdom->artifacts().equip(*hero);

	EXPECT_EQ(worn(*hero, ArtifactPosition::RIGHT_HAND), artifact("swordOfJudgement"));
	EXPECT_EQ(hero->artifactsInBackpack.size(), 1);
}

TEST_F(ClassicAdventureTest, gives_the_weapon_to_the_hero_who_gains_more)
{
	auto map = builder();
	map.hero({5, 5, 0}, HeroTypeID(0), PLAYER)
		.heroGarrison({{CreatureID::ARCHER, 1}})
		.heroEquipped({{ArtifactPosition::RIGHT_HAND, artifact("swordOfJudgement")}})
		.hero({6, 5, 0}, HeroTypeID(1), PLAYER)
		.heroGarrison({{CreatureID::ARCHER, 500}});
	start(std::move(map));
	auto * weak = heroAt({5, 5, 0});
	auto * strong = heroAt({6, 5, 0});
	ASSERT_NE(weak, nullptr);
	ASSERT_NE(strong, nullptr);

	meet(*weak, *strong);
	kingdom->artifacts().swapArtifacts(*weak, *strong);

	EXPECT_EQ(worn(*strong, ArtifactPosition::RIGHT_HAND), artifact("swordOfJudgement"));
	EXPECT_EQ(worn(*weak, ArtifactPosition::RIGHT_HAND), ArtifactID(ArtifactID::NONE));
}

TEST_F(ClassicAdventureTest, takes_over_troops_of_a_hero_with_a_single_stack)
{
	auto map = builder();
	map.hero({5, 5, 0}, HeroTypeID(0), PLAYER)
		.heroGarrison({{CreatureID::ARCHER, 10}})
		.heroPrimary(5, 5, 5, 5)
		.hero({6, 5, 0}, HeroTypeID(1), PLAYER)
		.heroGarrison({{CreatureID::ARCHER, 30}})
		.heroPrimary(1, 1, 1, 1);
	start(std::move(map));
	auto * strong = heroAt({5, 5, 0});
	auto * weak = heroAt({6, 5, 0});
	ASSERT_NE(strong, nullptr);
	ASSERT_NE(weak, nullptr);

	meet(*strong, *weak);
	kingdom->exchangeArmies(*strong, *weak, 16);

	// an army is never left empty
	EXPECT_EQ(total(*strong), 39);
	EXPECT_EQ(total(*weak), 1);
}

TEST_F(ClassicAdventureTest, walks_to_a_resource_and_picks_it_up)
{
	auto map = builder();
	map.hero({5, 5, 0}, HeroTypeID(0), PLAYER)
		.heroGarrison({{CreatureID::ARCHER, 20}})
		.resource({9, 5, 0}, GameResID(GameResID::WOOD), 7);
	start(std::move(map));
	auto * hero = heroAt({5, 5, 0});
	ASSERT_NE(hero, nullptr);
	hero->setMovementPoints(1500);
	const int before = gameState()->getPlayerState(PLAYER)->resources[EGameResID::WOOD];
	kingdom->updatePrices();

	for(int i = 0; i < 3 && gameState()->getPlayerState(PLAYER)->resources[EGameResID::WOOD] == before; ++i)
		explorer->moveOnce(*hero, true);

	EXPECT_EQ(gameState()->getPlayerState(PLAYER)->resources[EGameResID::WOOD], before + 7);
}

TEST_F(ClassicAdventureTest, puzzle_pieces_cover_the_whole_picture)
{
	auto map = builder();
	map.town({10, 10, 0}, FactionID::CASTLE, PLAYER).hero({5, 5, 0}, HeroTypeID(0), PLAYER);
	start(std::move(map));
	gameState()->getMap().grailPos = int3(18, 18, 0);
	const auto tiles = classicai::readGrailMap(state);

	const auto known = [&](int pieces)
	{
		const auto picture = classicai::readPuzzle(state, tiles, pieces);
		return std::count_if(picture.tiles.begin(), picture.tiles.end(), [](const auto & tile) { return tile.has_value(); });
	};

	// no tile shows before a piece is gone, every tile once all are
	EXPECT_EQ(known(-1), 0);
	EXPECT_EQ(known(48), classicai::PUZZLE_WIDTH * classicai::PUZZLE_HEIGHT);
	EXPECT_GT(known(24), 0);
	EXPECT_LT(known(24), classicai::PUZZLE_WIDTH * classicai::PUZZLE_HEIGHT);
}
}
