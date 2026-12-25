/*
 * Values.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "AiState.h"

#include "../../core/kingdom/SkillValue.h"
#include "../../../../lib/ResourceSet.h"
#include "../../../../lib/battle/QuickBattle.h"

class CArmedInstance;
class CCreatureSet;
class CSpell;
class CArtifact;

namespace classicai
{

/// Values of heroes, armies, battles, spells, skills and artifacts (chapters 6.5 and 12)
class Values
{
public:
	explicit Values(AiState & state) : state(state) {}

	// ---- armies ----
	static long long worth(const CCreatureSet & army);
	ArmySlots army(const CCreatureSet & set) const;
	ArmyContext armyContext(const CGHeroInstance * hero, bool hasNeighbour) const;
	static ArmyCreature creature(const CreatureID & id, int count);
	/// Value of adding creatures to the army of a hero
	int addValue(const CGHeroInstance & hero, const CreatureID & id, int count, bool hasNeighbour) const;

	// ---- battles ----
	/// Value of attacking the army, see the specification 6.5. `foreignTown` adds its walls.
	int battleValue(const CGHeroInstance & hero, const CGHeroInstance * opposingHero, const CCreatureSet & enemy,
		PlayerColor enemyOwner, const CGTownInstance * town, long long objectives = 0);
	/// Value of fighting wandering creatures, spread over all slots as in the specification
	int monsterValue(const CGHeroInstance & hero, const CreatureID & id, int count);

	// ---- hero ----
	double aggression(const CGHeroInstance & hero);
	static int skillSum(const CGHeroInstance & hero);
	double experienceRate(const CGHeroInstance & hero, long long armyWorth) const;
	/// Recomputes the stored values of a hero (experience rate, P, K)
	void refresh(const CGHeroInstance & hero);
	int experience(const CGHeroInstance & hero, long long amount);
	int levelValue(const CGHeroInstance & hero);
	int moraleValue(const CGHeroInstance & hero, int change) const;
	int luckValue(const CGHeroInstance & hero, int change) const;
	int manaValue(const CGHeroInstance & hero, int mana) const; ///< value of refilling to `mana`
	int horsesValue(const CGHeroInstance & hero) const;

	// ---- spells, skills, artifacts ----
	int bestSpell(const CGHeroInstance & hero, int power, int duration, int mana) const;
	/// `school` is the mastery to assume, -1 for the one of the hero
	int plainSpellWorth(const CGHeroInstance & hero, const CSpell & spell, int power, int duration, int mana, int school = -1) const;
	int spellWorth(const CGHeroInstance & hero, const CSpell & spell) const;
	int learningValue(const CGHeroInstance & hero, const SpellID & spell) const;
	SkillHero skillHero(const CGHeroInstance & hero) const;
	int secondarySkillValue(const CGHeroInstance & hero, const SecondarySkill & skill) const;
	int artifactValue(const CGHeroInstance & hero, const CArtifact & artifact) const;
	int relicValue(const CArtifact & artifact) const;
	/// Value of an army including its hero, used to decide what to wear
	long long freshWorth(const CGHeroInstance & hero) const;

	// ---- resources ----
	int resourceValue(const ResourceSet & set) const;
	int goldValue(int gold) const;
	int resource(const GameResID & id, int amount) const;

private:
	AiState & state;
	mutable std::array<double, 4> roughShare = {-1, -1, -1, -1}; ///< rough tiles by Pathfinding level, water share

	void computeShares() const;
	int battleValue(const CGHeroInstance & hero, quickbattle::Battle battle, const CCreatureSet & enemy, PlayerColor enemyOwner,
		const CGHeroInstance * opposingHero, const CGTownInstance * town, long long objectives);
};

}
