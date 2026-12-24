/*
 * AiState.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../ClassicBattleAI.h"
#include "../../core/kingdom/Army.h"
#include "../../core/kingdom/Economy.h"

#include "../../../../lib/constants/EntityIdentifiers.h"
#include "../../../../lib/int3.h"

class CCallback;
class CGHeroInstance;
class CGTownInstance;
class CGObjectInstance;
class CGameState;
class PlayerState;
class CSpell;

namespace classicai
{

/// Spells that carry a hero over the adventure map
enum class TravelSpell
{
	NONE,
	SUMMON_BOAT,
	FLY,
	WATER_WALK,
	DIMENSION_DOOR,
	TOWN_PORTAL
};
/// What an adventure spell does, by the effect its configuration gives it
struct AiState;
/// Whether the hero has to stay in this town as the guard of an objective (specification 7.5)
bool guardsObjective(const AiState & state, const CGHeroInstance & hero, const CGTownInstance & town);

TravelSpell travelSpell(const CSpell & spell);

/// What is kept about a hero between decisions
struct HeroMemory
{
	std::vector<int> equipped; ///< artifacts at the last equipping
	int3 target{-1, -1, -1};
	int targetDistance = 0;
	bool critical = false;
	bool asleep = false;
	double aggression = 0; ///< rolled once
	/// values stored at the last computation, see the specification 7.1
	double experienceRate = 0;
	int powerValue = 10;
	int knowledgeValue = 10;
};

/// Everything the kingdom AI of one player knows
struct AiState
{
	std::shared_ptr<CCallback> cb;
	PlayerColor player;
	std::unique_ptr<GameRandom> random;

	std::map<ObjectInstanceID, HeroMemory> heroes;
	std::map<ObjectInstanceID, int> bounty; ///< enemy heroes that threaten own towns
	std::map<ObjectInstanceID, int> threats; ///< number of enemy heroes that can take an own town
	Resources reserve{};
	Prices prices;
	bool exploring = false;
 ///< personality with more movement
	int averageArtifact = 0;
	int hutValue = 0;
	std::optional<int3> grailGuess;
	std::set<ObjectInstanceID> townsWaitingToBuild; ///< skip a day after building, on the lower difficulties

	const CGameState & game() const;
	const PlayerState & self() const;
	int difficulty() const;
	bool alliedWithHuman() const;
	std::vector<const CGHeroInstance *> myHeroes() const;
	std::vector<const CGTownInstance *> myTowns() const;
	HeroMemory & memory(const CGHeroInstance * hero);
	/// Whether the hero still belongs to this player; a beaten or dismissed hero does not
	bool owns(ObjectInstanceID hero) const;
};

}
