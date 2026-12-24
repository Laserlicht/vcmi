/*
 * SkillValue.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <array>
#include <vector>

namespace classicai
{

/// Secondary skills in the order of the game
enum class Skill
{
	PATHFINDING,
	ARCHERY,
	LOGISTICS,
	SCOUTING,
	DIPLOMACY,
	NAVIGATION,
	LEADERSHIP,
	WISDOM,
	MYSTICISM,
	LUCK,
	BALLISTICS,
	EAGLE_EYE,
	NECROMANCY,
	ESTATES,
	FIRE_MAGIC,
	AIR_MAGIC,
	WATER_MAGIC,
	EARTH_MAGIC,
	SCHOLAR,
	TACTICS,
	ARTILLERY,
	LEARNING,
	OFFENSE,
	ARMORER,
	INTELLIGENCE,
	SORCERY,
	RESISTANCE,
	FIRST_AID,
	COUNT
};

constexpr int SKILL_COUNT = static_cast<int>(Skill::COUNT);
constexpr int MAX_SKILLS = 8;

struct SkillHero
{
	bool owned = true; ///< heroes without an owner use the simple column
	long long army = 0;
	long long shooters = 0;
	int power = 0;
	int knowledge = 0;
	int attack = 0;
	int spellPointValue = 0; ///< P
	int knowledgeValue = 0; ///< K
	bool hasBallista = false;
	bool hasTent = false;
	int goldPrice = 0; ///< scarcity price of gold times 1, for Estates
	double goldFactor = 1.0;
	std::array<double, 3> roughShare = {0, 0, 0};
	double waterShare = 0;
	std::array<int, SKILL_COUNT> level{};
	std::array<bool, SKILL_COUNT> learnable{}; ///< the class can get the skill
	std::array<long long, 4> schoolGain{}; ///< gain of bestOf when fire, air, water, earth magic improves
};

/// Value of the next level of the skill, 0 at Expert or for a new skill with all slots taken
int skillValue(Skill skill, const SkillHero & hero);

/// Whether a new skill is worth one of the free slots
bool wantsSkill(Skill skill, const SkillHero & hero);

/// Choice at a level-up between the offered skills; returns the index of the choice
int chooseSkill(const std::vector<Skill> & offered, const SkillHero & hero);

}
