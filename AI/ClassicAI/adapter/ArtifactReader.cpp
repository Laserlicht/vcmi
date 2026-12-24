/*
 * ArtifactReader.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "ArtifactReader.h"

#include "../core/ArtifactValue.h"
#include "../core/SpellWorth.h"

#include "../../../lib/CPlayerState.h"
#include "../../../lib/CCreatureHandler.h"
#include "../../../lib/CStack.h"
#include "../../../lib/callback/IGameInfoCallback.h"
#include "../../../lib/mapping/CMapHeader.h"
#include "../../../lib/GameLibrary.h"
#include "../../../lib/entities/artifact/CArtifact.h"
#include "../../../lib/entities/artifact/CArtifactInstance.h"
#include "../../../lib/entities/ResourceTypeHandler.h"
#include "../../../lib/json/JsonNode.h"
#include "../../../lib/json/JsonUtils.h"
#include "../../../lib/modding/IdentifierStorage.h"
#include "../../../lib/modding/ModScope.h"
#include "../../../lib/mapObjects/CGHeroInstance.h"
#include "../../../lib/mapObjects/CGTownInstance.h"
#include "../../../lib/spells/CSpell.h"
#include "../../../lib/spells/CSpellHandler.h"

namespace classicai
{

namespace
{
constexpr int MINIMAL_WORTH = 10;
constexpr int INCOME_DAYS = 3;

/// Spells the specification values as direct damage
bool isSingleOrAreaDamage(const SpellID & id)
{
	return id == SpellID::MAGIC_ARROW || id == SpellID::ICE_BOLT || id == SpellID::LIGHTNING_BOLT || id == SpellID::IMPLOSION
		|| id == SpellID::FROST_RING || id == SpellID::FIREBALL || id == SpellID::METEOR_SHOWER
		|| id == SpellID::CHAIN_LIGHTNING || id == SpellID::INFERNO;
}

long long armyValue(const CGHeroInstance & hero, bool shootersOnly)
{
	long long result = 0;
	for(const auto & [slot, stack] : hero.Slots())
		if(!shootersOnly || stack->hasBonusOfType(BonusType::SHOOTER))
			result += static_cast<long long>(stack->getCreature()->getAIValue()) * stack->getCount();
	return result;
}

/// Worth of the best damage spell of the hero with the given power and mana
int bestSpell(const CGHeroInstance & hero, const CSpell * only, int power, int mana, long long army)
{
	if(power <= 0 || !hero.hasSpellbook())
		return 0;

	int result = 0;
	for(const auto & spell : LIBRARY->spellh->getObjects())
	{
		if(!spell || (only ? spell != only : !isSingleOrAreaDamage(spell->getId()) || !hero.spellbookContainsSpell(spell->getId())))
			continue;
		const int mastery = std::clamp<int>(hero.getSpellSchoolLevel(spell), 0, 3);
		const int cost = hero.getSpellCost(spell);

		SpellWorthInput input;
		input.spellClass = SpellClass::DAMAGE;
		input.aiValue = spell->getLevelInfo(mastery).aiValue;
		input.mastery = mastery;
		input.power = power;
		input.casts = cost > 0 ? mana / cost : 1000;
		input.army = static_cast<int>(std::min<long long>(army, std::numeric_limits<int>::max() / 8));
		result = std::max(result, plainSpellWorth(input, nullptr, 0));
	}
	return result;
}

ArtifactHero describe(const CGHeroInstance & hero)
{
	ArtifactHero result;
	result.army = armyValue(hero, false);
	result.shooters = armyValue(hero, true);
	for(const auto & [slot, stack] : hero.Slots())
		if(stack->hasBonusOfType(BonusType::SHOOTER))
			result.ammoUse += static_cast<long long>(stack->getCreature()->getAIValue()) * stack->getCount();

	result.power = hero.getPrimSkillLevel(PrimarySkill::SPELL_POWER);
	result.attack = hero.getPrimSkillLevel(PrimarySkill::ATTACK);
	for(const auto skill : {PrimarySkill::ATTACK, PrimarySkill::DEFENSE, PrimarySkill::SPELL_POWER, PrimarySkill::KNOWLEDGE})
		result.skillSum += hero.getPrimSkillLevel(skill);

	const int mana = hero.manaLimit();
	const int base = bestSpell(hero, nullptr, result.power, mana, result.army);
	result.spellPower = std::max(10, bestSpell(hero, nullptr, result.power + 1, mana, result.army) - base);
	result.duration = 0; // no damage spell gains from a longer duration
	result.knowledge = std::max(10, (bestSpell(hero, nullptr, result.power, mana + 30, result.army) - base) / 3);

	result.ownMorale = std::clamp(hero.valOfBonuses(BonusType::MORALE), -3, 3);
	result.ownLuck = std::clamp(hero.valOfBonuses(BonusType::LUCK), -3, 3);
	result.wisdom = hero.getSecSkillLevel(SecondarySkill::WISDOM) > 0;
	result.dailyMovement = hero.movementPointsLimit();
	result.necromancer = hero.getSecSkillLevel(SecondarySkill::NECROMANCY) > 0;
	result.necromancyShare = hero.valOfBonuses(BonusType::UNDEAD_RAISE_PERCENTAGE) / 100.0;
	result.undeadSkeletonValue = std::max(1, CreatureID(CreatureID::SKELETON).toEntity(LIBRARY)->getAIValue());
	if(const auto walkingDead = LIBRARY->identifiers()->getIdentifier(ModScope::scopeGame(), "creature", std::string("walkingDead")))
		result.undeadRaisedValue = CreatureID(*walkingDead).toEntity(LIBRARY)->getAIValue();
	result.artillery = hero.getSecSkillLevel(SecondarySkill::ARTILLERY);
	return result;
}

std::vector<ArtifactEffectValue> effectsOf(const CArtifact & artifact, const CGHeroInstance & hero, const ArtifactHero & values, const PlayerState & player, bool worn)
{
	static const JsonNode table = JsonUtils::assembleFromFiles("config/ai/classic/artifacts.json");
	static const std::map<std::string, ArtifactEffect> plain = {
		{"might", ArtifactEffect::MIGHT}, {"power", ArtifactEffect::POWER}, {"knowledge", ArtifactEffect::KNOWLEDGE},
		{"duration", ArtifactEffect::DURATION}, {"morale", ArtifactEffect::MORALE}, {"luck", ArtifactEffect::LUCK},
		{"combat", ArtifactEffect::COMBAT}, {"shooters", ArtifactEffect::SHOOTERS}, {"movement", ArtifactEffect::MOVEMENT},
		{"scouting", ArtifactEffect::SCOUTING}, {"caster", ArtifactEffect::CASTER}, {"necromancy", ArtifactEffect::NECROMANCY},
		{"undeadCloak", ArtifactEffect::UNDEAD_CLOAK}, {"antiMagic", ArtifactEffect::ANTI_MAGIC},
		{"antiMagicPartial", ArtifactEffect::ANTI_MAGIC_PARTIAL}, {"noMorale", ArtifactEffect::NO_MORALE},
		{"noLuck", ArtifactEffect::NO_LUCK}, {"elixir", ArtifactEffect::ELIXIR}, {"ballista", ArtifactEffect::BALLISTA},
		{"ammoCart", ArtifactEffect::AMMO_CART}, {"firstAidTent", ArtifactEffect::FIRST_AID_TENT}
	};

	std::vector<ArtifactEffectValue> result;
	for(const auto & entry : table[artifact.getJsonKey()].Vector())
	{
		const std::string type = entry["type"].String();
		const int n = static_cast<int>(entry["value"].Integer());
		if(const auto it = plain.find(type); it != plain.end())
		{
			result.push_back({it->second, n});
			continue;
		}

		long long given = 0;
		const int mana = hero.manaLimit();
		if(type == "income")
		{
			const auto resource = entry["resource"].String();
			int price = 1;
			for(const auto & id : LIBRARY->resourceTypeHandler->getAllObjects())
				if(id.toResource()->getJsonKey() == "core:" + resource)
					price = id.toResource()->getPrice();
			given = static_cast<long long>(std::max(1, resource == "gold" ? 1 : price)) * n * INCOME_DAYS;
		}
		else if(type == "school" || type == "tome" || type == "spell")
		{
			for(const auto & spell : LIBRARY->spellh->getObjects())
			{
				if(!spell || !spell->isCombat())
					continue;
				const bool known = hero.spellbookContainsSpell(spell->getId());
				const bool castable = !worn && hero.canCastThisSpell(spell);
				bool fits = false;
				if(type == "spell")
					fits = spell->getJsonKey() == "core:" + entry["spell"].String();
				else
				{
					const auto & name = entry["school"].String();
					const SpellSchool wanted = name == "air" ? SpellSchool::AIR : name == "fire" ? SpellSchool::FIRE
						: name == "water" ? SpellSchool::WATER : SpellSchool::EARTH;
					fits = spell->schools.count(wanted) > 0;
				}
				if(!fits)
					continue;

				if(type == "school")
				{
					if(!known || !isSingleOrAreaDamage(spell->getId()))
						continue;
					const int low = worn ? values.power * 100 / (100 + n) : values.power;
					const int high = worn ? values.power : values.power * (100 + n) / 100;
					given = std::max<long long>(given, bestSpell(hero, spell, high, mana, values.army) - bestSpell(hero, spell, low, mana, values.army));
				}
				else if(!known && !castable)
					given = std::max<long long>(given, bestSpell(hero, spell, values.power, mana, values.army));
			}
		}
		else if(type == "growth" || type == "statue")
		{
			const int tier = static_cast<int>(entry["tier"].Integer());
			for(const auto * town : player.getTowns())
			{
				for(size_t level = 0; level < town->creatures.size(); ++level)
				{
					const auto & [count, types] = town->creatures[level];
					if(types.empty())
						continue;
					const int value = types.back().toEntity(LIBRARY)->getAIValue();
					if(type == "statue")
						given += static_cast<long long>(value) * town->getGrowthInfo(static_cast<int>(level)).totalGrowth() / 2;
					else if(static_cast<int>(level) == tier - 1)
						given = std::max<long long>(given, static_cast<long long>(value) * n);
				}
			}
		}
		else if(type == "alliance")
		{
			long long troops = 0;
			for(const auto * other : player.getHeroes())
				troops += armyValue(*other, false);
			given = troops * n / 100;
		}
		result.push_back({ArtifactEffect::GIVEN, static_cast<int>(std::min<long long>(given, 1000000000))});
	}

	for(const auto * part : artifact.getConstituents())
	{
		const auto parts = effectsOf(*part, hero, values, player, worn);
		result.insert(result.end(), parts.begin(), parts.end());
	}
	return result;
}

}

int artifactWorth(const CArtifact & artifact, const CGHeroInstance & hero, const PlayerState & player, bool worn, bool exact)
{
	const ArtifactHero values = describe(hero);
	int result = artifactValue(effectsOf(artifact, hero, values, player, worn), values, worn, exact);

	// an artifact the victory condition asks for is worth more than anything else
	for(const auto & event : hero.cb->getMapHeader()->triggeredEvents)
		if(event.effect.type == EventEffect::VICTORY)
			event.trigger.test([&](const EventCondition & condition)
			{
				if((condition.condition == EventCondition::HAVE_ARTIFACT || condition.condition == EventCondition::TRANSPORT)
					&& condition.objectType.as<ArtifactID>() == artifact.getId())
					result += 5000000;
				return false;
			});
	return result;
}

int equipValue(const CArtifact & artifact, const CGHeroInstance & hero, const PlayerState & player)
{
	const ArtifactHero values = describe(hero);
	const int value = artifactValue(effectsOf(artifact, hero, values, player, false), values, false, false);

	const auto slots = artifact.getPossibleSlots().find(ArtBearer::HERO);
	if(slots == artifact.getPossibleSlots().end())
		return std::max(0, value);

	int replaced = std::numeric_limits<int>::min();
	for(const ArtifactPosition & slot : slots->second)
	{
		const CArtifactInstance * present = hero.getArt(slot);
		if(!present)
			return std::max(0, value);
		// the original lets the last checked item set the price
		replaced = artifactValue(effectsOf(*present->getType(), hero, values, player, true), values, true, false);
	}
	return replaced == std::numeric_limits<int>::min() ? std::max(0, value) : std::max(0, value - replaced);
}

int relicWorth(const CArtifact & artifact, const PlayerState & player)
{
	int result = MINIMAL_WORTH;
	for(const auto * hero : player.getHeroes())
		result = std::max(result, equipValue(artifact, *hero, player));
	return result;
}

}
