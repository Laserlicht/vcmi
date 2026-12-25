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
#include "lib/mapObjects/CGDwelling.h"
#include "lib/mapObjects/CGHeroInstance.h"
#include "lib/mapObjects/CGTownInstance.h"
#include "lib/mapping/CMapHeader.h"
#include "server/processors/HeroPoolProcessor.h"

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

	/// Walks the hero into the town
	void enter(CGHeroInstance & hero, const CGTownInstance & town)
	{
		hero.setMovementPoints(2000);
		classicai::RouteRequest request;
		request.hero = &hero;
		request.start = hero.visitablePos();
		request.movement = 2000;
		request.dayMovement = 2000;
		for(const auto & [tile, node] : classicai::Routes(state, request).route(town.visitablePos()))
			state.cb->moveHero(&hero, hero.convertFromVisitablePos(tile), false, EPathfindingLayer::LAND);
	}

	void grantEverything()
	{
		for(const int resource : {0, 1, 2, 3, 4, 5, 6})
			grantResources(PLAYER, GameResID(resource), resource == GameResID::GOLD ? 100000 : 100);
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
/// A strip of water from edge to edge, which only a spell or a boat crosses
TinyH3M::TinyH3MBuilder & addChannel(TinyH3M::TinyH3MBuilder & map)
{
	for(int y = 0; y < 36; ++y)
		map.terrain({8, y, 0}, TerrainId::WATER);
	return map;
}

TEST_F(ClassicAdventureTest, flies_over_water_to_a_resource)
{
	auto map = builder();
	addChannel(map)
		.hero({5, 5, 0}, HeroTypeID(0), PLAYER)
		.heroGarrison({{CreatureID::ARCHER, 20}})
		.heroPrimary(1, 1, 5, 10)
		.heroSecondarySkills({{SecondarySkill::WISDOM, 3}})
		.heroEquipped({{ArtifactPosition::SPELLBOOK, ArtifactID(ArtifactID::SPELLBOOK)}})
		.heroSpells({SpellID(SpellID::decode("core:fly"))})
		.resource({11, 5, 0}, GameResID(GameResID::WOOD), 7);
	start(std::move(map));
	auto * hero = heroAt({5, 5, 0});
	ASSERT_NE(hero, nullptr);
	hero->setMovementPoints(2000);
	hero->mana = 100;
	const int before = gameState()->getPlayerState(PLAYER)->resources[EGameResID::WOOD];
	kingdom->updatePrices();

	classicai::RouteRequest request;
	request.hero = hero;
	request.start = hero->visitablePos();
	request.movement = 2000;
	request.dayMovement = 2000;
	const classicai::Routes routes(state, request);
	const auto way = routes.route({11, 5, 0});
	ASSERT_FALSE(way.empty());
	EXPECT_TRUE(std::any_of(way.begin(), way.end(), [](const auto & entry) { return entry.second.transit; }));

	for(int i = 0; i < 3 && gameState()->getPlayerState(PLAYER)->resources[EGameResID::WOOD] == before; ++i)
		explorer->moveOnce(*hero, true);

	EXPECT_EQ(gameState()->getPlayerState(PLAYER)->resources[EGameResID::WOOD], before + 7);
	EXPECT_LT(hero->mana, 100);
}

TEST_F(ClassicAdventureTest, has_no_way_over_water_without_a_spell)
{
	auto map = builder();
	addChannel(map).hero({5, 5, 0}, HeroTypeID(0), PLAYER);
	start(std::move(map));
	auto * hero = heroAt({5, 5, 0});
	ASSERT_NE(hero, nullptr);

	classicai::RouteRequest request;
	request.hero = hero;
	request.start = hero->visitablePos();
	request.movement = 2000;
	request.dayMovement = 2000;
	const classicai::Routes routes(state, request);

	EXPECT_FALSE(routes.reached({11, 5, 0}));
}

TEST_F(ClassicAdventureTest, enemy_beside_a_monster_can_only_attack_it)
{
	auto map = builder();
	map.hero({5, 5, 0}, HeroTypeID(0), PLAYER).monster({10, 5, 0}, CreatureID::ARCHER, 10);
	start(std::move(map));
	auto * hero = heroAt({5, 5, 0});
	ASSERT_NE(hero, nullptr);

	// a corridor one tile wide leads past the monster
	classicai::RouteRequest request;
	request.hero = hero;
	request.start = hero->visitablePos();
	request.movement = 3000;
	request.dayMovement = 3000;
	request.enemy = true;
	request.spells = false;
	request.window = 8;
	const classicai::Routes routes(state, request);

	const int3 beside(9, 5, 0);
	ASSERT_TRUE(routes.reached(beside));
	EXPECT_TRUE(routes.reached({10, 5, 0}));
	for(const int3 & tile : routes.discovered())
		for(const auto & [step, node] : routes.route(tile))
			if(node.previous >= 0 && step != int3(10, 5, 0))
				EXPECT_NE(node.previous, routes.indexOf(beside)) << step.toString();
}

TEST_F(ClassicAdventureTest, recruits_into_the_visiting_hero)
{
	auto map = builder();
	map.town({10, 10, 0}, FactionID::CASTLE, PLAYER)
		.hero({5, 10, 0}, HeroTypeID(0), PLAYER)
		.heroGarrison({{CreatureID::ARCHER, 1}});
	start(std::move(map));
	auto * hero = heroAt({5, 10, 0});
	auto * town = findFirst<CGTownInstance>();
	ASSERT_NE(hero, nullptr);
	ASSERT_NE(town, nullptr);
	hero->setMovementPoints(2000);
	enter(*hero, *town);
	ASSERT_EQ(hero->getVisitedTown(), town);
	town->creatures.resize(std::max<size_t>(town->creatures.size(), 1));
	town->creatures[0] = {14, {CreatureID(CreatureID(0))}};
	grantResources(PLAYER, GameResID(GameResID::GOLD), 50000);
	kingdom->updatePrices();

	kingdom->visitTown(*hero, *town);

	// one archer, the recruits and whatever the town garrison held
	EXPECT_GE(total(*hero), 15);
	EXPECT_EQ(town->creatures[0].first, 0);
	EXPECT_EQ(town->stacksCount(), 0);
}

TEST_F(ClassicAdventureTest, jumps_over_water_with_dimension_door)
{
	auto map = builder();
	addChannel(map)
		.hero({5, 5, 0}, HeroTypeID(0), PLAYER)
		.heroGarrison({{CreatureID::ARCHER, 20}})
		.heroPrimary(1, 1, 5, 10)
		.heroSecondarySkills({{SecondarySkill::WISDOM, 3}})
		.heroEquipped({{ArtifactPosition::SPELLBOOK, ArtifactID(ArtifactID::SPELLBOOK)}})
		.heroSpells({SpellID(SpellID::decode("core:dimensionDoor"))})
		.resource({11, 5, 0}, GameResID(GameResID::WOOD), 7);
	start(std::move(map));
	auto * hero = heroAt({5, 5, 0});
	ASSERT_NE(hero, nullptr);
	hero->setMovementPoints(2000);
	hero->mana = 100;
	const int before = gameState()->getPlayerState(PLAYER)->resources[EGameResID::WOOD];
	kingdom->updatePrices();

	for(int i = 0; i < 4 && gameState()->getPlayerState(PLAYER)->resources[EGameResID::WOOD] == before; ++i)
		explorer->moveOnce(*hero, true);

	EXPECT_EQ(gameState()->getPlayerState(PLAYER)->resources[EGameResID::WOOD], before + 7);
	EXPECT_LT(hero->mana, 100);
}

TEST_F(ClassicAdventureTest, a_weaker_hero_guards_the_town_to_be_held)
{
	auto map = builder();
	map.town({10, 10, 0}, FactionID::CASTLE, PLAYER)
		.hero({5, 5, 0}, HeroTypeID(0), PLAYER)
		.heroPrimary(1, 1, 1, 1)
		.hero({6, 5, 0}, HeroTypeID(1), PLAYER)
		.heroPrimary(5, 5, 5, 5);
	start(std::move(map));
	auto * weak = heroAt({5, 5, 0});
	auto * strong = heroAt({6, 5, 0});
	const auto * town = findFirst<CGTownInstance>();
	ASSERT_NE(weak, nullptr);
	ASSERT_NE(strong, nullptr);
	ASSERT_NE(town, nullptr);
	EXPECT_FALSE(classicai::guardsObjective(state, *weak, *town));

	TriggeredEvent victory;
	victory.effect.type = EventEffect::VICTORY;
	EventCondition condition(EventCondition::CONTROL);
	condition.objectID = town->id;
	victory.trigger = EventExpression(condition);
	gameState()->getMap().triggeredEvents = {victory};
	// nobody guards on the easiest level
	gameState()->getStartInfo()->difficulty = 2;

	EXPECT_TRUE(classicai::guardsObjective(state, *weak, *town));
	// the strongest hero stays free
	EXPECT_FALSE(classicai::guardsObjective(state, *strong, *town));
}

TEST_F(ClassicAdventureTest, studies_at_the_magic_university)
{
	auto map = builder();
	map.town({10, 10, 0}, FactionID::CONFLUX, PLAYER)
		.hero({5, 5, 0}, HeroTypeID(0), PLAYER)
		.heroGarrison({{CreatureID::ARCHER, 100}})
		.heroPrimary(1, 1, 5, 5)
		.heroEquipped({{ArtifactPosition::SPELLBOOK, ArtifactID(ArtifactID::SPELLBOOK)}})
		.heroSpells({SpellID(SpellID::decode("core:magicArrow"))});
	start(std::move(map));
	auto * hero = heroAt({5, 5, 0});
	auto * town = findFirst<CGTownInstance>();
	ASSERT_NE(hero, nullptr);
	ASSERT_NE(town, nullptr);
	town->addBuilding(BuildingID(BuildingID::SPECIAL_2));
	grantResources(PLAYER, GameResID(GameResID::GOLD), 50000);
	kingdom->updatePrices();
	values->refresh(*hero);
	// the server sells to the visiting hero only
	enter(*hero, *town);
	ASSERT_EQ(hero->getVisitedTown(), town);
	const size_t before = hero->secSkills.size();

	kingdom->study(*town, *hero);

	EXPECT_GT(hero->secSkills.size(), before);
}

TEST_F(ClassicAdventureTest, builds_the_academy_for_an_army_that_profits_from_it)
{
	auto map = builder();
	map.town({10, 10, 0}, FactionID::DUNGEON, PLAYER)
		.hero({5, 5, 0}, HeroTypeID(0), PLAYER)
		.heroGarrison({{CreatureID::ARCHER, 3000}});
	start(std::move(map));
	auto * hero = heroAt({5, 5, 0});
	auto * town = findFirst<CGTownInstance>();
	ASSERT_NE(hero, nullptr);
	ASSERT_NE(town, nullptr);
	hero->setMovementPoints(1500);
	for(const int resource : {0, 1, 2, 3, 4, 5, 6})
		grantResources(PLAYER, GameResID(resource), resource == GameResID::GOLD ? 100000 : 100);
	kingdom->updatePrices();
	values->refresh(*hero);
	enter(*hero, *town);
	ASSERT_EQ(hero->getVisitedTown(), town);
	hero->setMovementPoints(1500);
	// guild and dwellings stand already, or one of them would take the one building of the day
	town->addBuilding(BuildingID(BuildingID::MAGES_GUILD_1));
	for(int level = 0; level < 7; ++level)
		town->addBuilding(BuildingID::getDwellingFromLevel(level, 0));
	ASSERT_FALSE(town->hasBuilt(BuildingID::SPECIAL_4));

	kingdom->visitTown(*hero, *town);

	EXPECT_TRUE(town->hasBuilt(BuildingID::SPECIAL_4));
}

TEST_F(ClassicAdventureTest, builds_in_a_town_it_can_pay_for)
{
	auto map = builder();
	map.town({10, 10, 0}, FactionID::CASTLE, PLAYER).hero({5, 5, 0}, HeroTypeID(0), PLAYER);
	start(std::move(map));
	auto * town = findFirst<CGTownInstance>();
	ASSERT_NE(town, nullptr);
	grantEverything();
	kingdom->updatePrices();
	const size_t before = town->getBuildings().size();

	kingdom->buyBuildings();

	EXPECT_EQ(town->getBuildings().size(), before + 1);
}

TEST_F(ClassicAdventureTest, hires_a_second_hero)
{
	auto map = builder();
	// a hero is only worth his price if there is something for him to get
	map.town({10, 10, 0}, FactionID::CASTLE, PLAYER).hero({5, 5, 0}, HeroTypeID(0), PLAYER)
		.resource({12, 12, 0}, GameResID(GameResID::GEMS), 100)
		.resource({14, 12, 0}, GameResID(GameResID::CRYSTAL), 100);
	start(std::move(map));
	auto * town = findFirst<CGTownInstance>();
	ASSERT_NE(town, nullptr);
	town->addBuilding(BuildingID(BuildingID::TAVERN));
	// the tavern offers two heroes of the pool
	client->handler().heroPool->onNewWeek(PLAYER);
	grantEverything();
	kingdom->updatePrices();
	gameState()->getStartInfo()->difficulty = 2;
	ASSERT_FALSE(state.cb->getAvailableHeroes(town).empty());

	kingdom->hireHero();

	EXPECT_EQ(state.myHeroes().size(), 2);
}

TEST_F(ClassicAdventureTest, sees_a_town_threatened_by_a_strong_enemy)
{
	auto map = builder();
	map.town({10, 10, 0}, FactionID::CASTLE, PLAYER)
		.hero({5, 5, 0}, HeroTypeID(0), PLAYER)
		.hero({14, 10, 0}, HeroTypeID(9), PlayerColor(1))
		.heroGarrison({{CreatureID::ARCHER, 500}});
	start(std::move(map));
	const auto * town = findFirst<CGTownInstance>();
	ASSERT_NE(town, nullptr);

	kingdom->assessThreats(false);

	EXPECT_EQ(state.threats[town->id], 1);
	EXPECT_EQ(state.bounty.size(), 1);
}

TEST_F(ClassicAdventureTest, sells_gold_for_missing_wood)
{
	auto map = builder();
	map.town({10, 10, 0}, FactionID::CASTLE, PLAYER).hero({5, 5, 0}, HeroTypeID(0), PLAYER);
	start(std::move(map));
	auto * town = findFirst<CGTownInstance>();
	ASSERT_NE(town, nullptr);
	town->addBuilding(BuildingID(BuildingID::MARKETPLACE));
	const auto & resources = gameState()->getPlayerState(PLAYER)->resources;
	grantResources(PLAYER, GameResID(GameResID::GOLD), 100000);
	grantResources(PLAYER, GameResID(GameResID::WOOD), -resources[EGameResID::WOOD]);
	kingdom->updatePrices();
	classicai::Resources cost{};
	cost[0] = 5;

	kingdom->tradeFor(cost, 1);

	EXPECT_GE(resources[EGameResID::WOOD], 5);
}

TEST_F(ClassicAdventureTest, values_a_dwelling_by_the_creatures_it_offers)
{
	auto map = builder();
	map.hero({5, 5, 0}, HeroTypeID(0), PLAYER)
		.heroGarrison({{CreatureID::ARCHER, 5}})
		.dwelling({9, 5, 0}, MapObjectSubID(0), PlayerColor::NEUTRAL);
	start(std::move(map));
	auto * hero = heroAt({5, 5, 0});
	auto * dwelling = findFirst<CGDwelling>();
	ASSERT_NE(hero, nullptr);
	ASSERT_NE(dwelling, nullptr);
	dwelling->creatures.resize(1);
	dwelling->creatures[0] = {14, {CreatureID(CreatureID(0))}};
	kingdom->updatePrices();
	int cost = 500;

	EXPECT_GT(objects->visitWorth(*hero, *dwelling, cost), 0);
}

}
