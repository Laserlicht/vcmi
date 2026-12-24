/*
 * SkillValue.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "SkillValue.h"

#include <algorithm>

namespace classicai
{

namespace
{
int ownedSkills(const SkillHero & hero)
{
	return static_cast<int>(std::count_if(hero.level.begin(), hero.level.end(), [](int level) { return level > 0; }));
}

long long rawValue(Skill skill, const SkillHero & hero)
{
	const int index = static_cast<int>(skill);
	const int level = hero.level[index];
	const long long w = hero.owned ? 1000 + hero.army : 1000;
	const long long r = hero.owned ? 500 + hero.shooters : 500;
	const bool wisdom = hero.level[static_cast<int>(Skill::WISDOM)] > 0;
	const bool simple = !hero.owned;
	const long long p = hero.spellPointValue;
	const long long k = hero.knowledgeValue;

	switch(skill)
	{
	case Skill::PATHFINDING:
		return static_cast<long long>(hero.roughShare[std::min(level, 2)] * static_cast<double>(w) / 4);
	case Skill::ARCHERY:
		return r * std::array<int, 3>{16, 7, 11}[std::min(level, 2)] / 100;
	case Skill::LOGISTICS:
		return w / 10;
	case Skill::SCOUTING:
	case Skill::NECROMANCY:
	case Skill::LEARNING:
		return w / 20;
	case Skill::DIPLOMACY:
		return w / 100;
	case Skill::NAVIGATION:
		return static_cast<long long>(hero.waterShare * static_cast<double>(w) / 2);
	case Skill::LEADERSHIP:
	case Skill::LUCK:
	case Skill::TACTICS:
		return w / 50;
	case Skill::OFFENSE:
	case Skill::ARMORER:
		return w * 7 / 100;
	case Skill::BALLISTICS:
		return w / 8;
	case Skill::RESISTANCE:
		return w / 40;
	case Skill::WISDOM:
		return simple ? hero.power * 25 : p * hero.power / 2;
	case Skill::SORCERY:
		return simple ? hero.power * 2 : p * hero.power / 20;
	case Skill::INTELLIGENCE:
		return simple ? hero.knowledge * 10 : k * hero.knowledge / 4;
	case Skill::MYSTICISM:
		return simple ? 1 : k / 10;
	case Skill::EAGLE_EYE:
		return !wisdom ? 0 : simple ? 2 : p / 5;
	case Skill::SCHOLAR:
		return !wisdom ? 0 : simple ? hero.power * 5 : p * hero.power / 10;
	case Skill::ESTATES:
	{
		const int step = std::array<int, 3>{725, 725, 1550}[std::min(level, 2)];
		return simple ? step : static_cast<long long>(hero.goldFactor * step);
	}
	case Skill::FIRE_MAGIC:
	case Skill::AIR_MAGIC:
	case Skill::WATER_MAGIC:
	case Skill::EARTH_MAGIC:
	{
		const int school = index - static_cast<int>(Skill::FIRE_MAGIC);
		if(!simple)
			return hero.schoolGain[school];
		return wisdom ? hero.power * 10 : std::array<int, 4>{0, 25, 3, 30}[school];
	}
	case Skill::ARTILLERY:
		return simple || hero.hasBallista ? hero.attack * 10 : 0;
	case Skill::FIRST_AID:
		return simple || hero.hasTent ? 250 : 0;
	case Skill::COUNT:
		break;
	}
	return 0;
}
}

int skillValue(Skill skill, const SkillHero & hero)
{
	const int level = hero.level[static_cast<int>(skill)];
	if(level >= 3 || (level == 0 && ownedSkills(hero) >= MAX_SKILLS))
		return 0;
	return static_cast<int>(std::clamp<long long>(rawValue(skill, hero), -2000000000, 2000000000));
}

bool wantsSkill(Skill skill, const SkillHero & hero)
{
	const int index = static_cast<int>(skill);
	std::vector<std::pair<int, int>> list; // value and skill
	for(int i = 0; i < SKILL_COUNT; ++i)
	{
		const bool counts = i == index || (hero.level[i] == 0 && hero.learnable[i]);
		list.emplace_back(counts ? skillValue(static_cast<Skill>(i), hero) : 0, i);
	}
	// the exchange sort of the original decides the order of equal values
	for(int i = 0; i < SKILL_COUNT; ++i)
		for(int j = i + 1; j < SKILL_COUNT; ++j)
			if(list[i].first > list[j].first)
				std::swap(list[i], list[j]);

	int passed = 0;
	const int free = MAX_SKILLS - ownedSkills(hero);
	for(int i = SKILL_COUNT - 1; i >= 0; --i)
	{
		const int candidate = list[i].second;
		if(hero.level[candidate] > 0)
			continue;
		if(candidate == index)
			return passed < free;
		++passed;
	}
	return false;
}

int chooseSkill(const std::vector<Skill> & offered, const SkillHero & hero)
{
	if(offered.size() < 2)
		return 0;
	const bool firstOwned = hero.level[static_cast<int>(offered[0])] > 0;
	const bool secondOwned = hero.level[static_cast<int>(offered[1])] > 0;
	if(firstOwned == secondOwned)
		return skillValue(offered[1], hero) > skillValue(offered[0], hero) ? 1 : 0;
	const int fresh = firstOwned ? 1 : 0;
	return wantsSkill(offered[fresh], hero) ? fresh : 1 - fresh;
}

}
