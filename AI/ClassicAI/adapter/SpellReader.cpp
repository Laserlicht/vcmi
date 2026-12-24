/*
 * SpellReader.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "SpellReader.h"

#include "../../../lib/GameLibrary.h"
#include "../../../lib/CCreatureHandler.h"
#include "../../../lib/battle/CPlayerBattleCallback.h"
#include "../../../lib/battle/Unit.h"
#include "../../../lib/json/JsonNode.h"
#include "../../../lib/mapObjects/CGHeroInstance.h"
#include "../../../lib/modding/IdentifierStorage.h"
#include "../../../lib/modding/ModScope.h"
#include "../../../lib/spells/CSpell.h"
#include "../../../lib/spells/CSpellHandler.h"
#include "../../../lib/spells/ISpellMechanics.h"

namespace classicai
{

namespace
{
SpellType spellType(const SpellID & id, const CSpell & spell)
{
	static const std::map<SpellID, SpellType> known = {
		{SpellID::MAGIC_ARROW, SpellType::DAMAGE_SINGLE},
		{SpellID::ICE_BOLT, SpellType::DAMAGE_SINGLE},
		{SpellID::LIGHTNING_BOLT, SpellType::DAMAGE_SINGLE},
		{SpellID::IMPLOSION, SpellType::DAMAGE_SINGLE},
		{SpellID::TITANS_LIGHTNING_BOLT, SpellType::DAMAGE_SINGLE},
		{SpellID::CHAIN_LIGHTNING, SpellType::CHAIN_LIGHTNING},
		{SpellID::FROST_RING, SpellType::DAMAGE_AREA},
		{SpellID::FIREBALL, SpellType::DAMAGE_AREA},
		{SpellID::INFERNO, SpellType::DAMAGE_AREA},
		{SpellID::METEOR_SHOWER, SpellType::DAMAGE_AREA},
		{SpellID::DEATH_RIPPLE, SpellType::DAMAGE_MASS},
		{SpellID::DESTROY_UNDEAD, SpellType::DAMAGE_MASS},
		{SpellID::ARMAGEDDON, SpellType::DAMAGE_MASS},
		{SpellID::BLESS, SpellType::BLESS},
		{SpellID::CURSE, SpellType::CURSE},
		{SpellID::BLOODLUST, SpellType::BLOODLUST},
		{SpellID::PRECISION, SpellType::PRECISION},
		{SpellID::SLAYER, SpellType::SLAYER},
		{SpellID::FRENZY, SpellType::FRENZY},
		{SpellID::PRAYER, SpellType::PRAYER},
		{SpellID::STONE_SKIN, SpellType::STONE_SKIN},
		{SpellID::SHIELD, SpellType::SHIELD},
		{SpellID::AIR_SHIELD, SpellType::AIR_SHIELD},
		{SpellID::FIRE_SHIELD, SpellType::FIRE_SHIELD},
		{SpellID::COUNTERSTRIKE, SpellType::COUNTERSTRIKE},
		{SpellID::HASTE, SpellType::HASTE},
		{SpellID::SLOW, SpellType::SLOW},
		{SpellID::MIRTH, SpellType::MIRTH},
		{SpellID::SORROW, SpellType::SORROW},
		{SpellID::FORTUNE, SpellType::FORTUNE},
		{SpellID::MISFORTUNE, SpellType::MISFORTUNE},
		{SpellID::CURE, SpellType::CURE},
		{SpellID::PROTECTION_FROM_AIR, SpellType::PROTECTION},
		{SpellID::PROTECTION_FROM_FIRE, SpellType::PROTECTION},
		{SpellID::PROTECTION_FROM_WATER, SpellType::PROTECTION},
		{SpellID::PROTECTION_FROM_EARTH, SpellType::PROTECTION},
		{SpellID::ANTI_MAGIC, SpellType::ANTI_MAGIC},
		{SpellID::MAGIC_MIRROR, SpellType::MAGIC_MIRROR},
		{SpellID::CLONE, SpellType::CLONE},
		{SpellID::WEAKNESS, SpellType::WEAKNESS},
		{SpellID::BLIND, SpellType::BLIND},
		{SpellID::FORGETFULNESS, SpellType::FORGETFULNESS},
		{SpellID::DISRUPTING_RAY, SpellType::DISRUPTING_RAY},
		{SpellID::RESURRECTION, SpellType::RESURRECTION},
		{SpellID::ANIMATE_DEAD, SpellType::RESURRECTION},
		{SpellID::SUMMON_FIRE_ELEMENTAL, SpellType::SUMMON},
		{SpellID::SUMMON_EARTH_ELEMENTAL, SpellType::SUMMON},
		{SpellID::SUMMON_WATER_ELEMENTAL, SpellType::SUMMON},
		{SpellID::SUMMON_AIR_ELEMENTAL, SpellType::SUMMON},
		{SpellID::EARTHQUAKE, SpellType::EARTHQUAKE}
	};
	const auto it = known.find(id);
	if(it != known.end())
		return it->second;
	// further damage spells of mods are aimed at a single stack
	return spell.isDamage() && spell.isNegative() && spell.isMagical() ? SpellType::DAMAGE_SINGLE : SpellType::NONE;
}

int summonedValue(const SpellID & id)
{
	std::string name;
	if(id == SpellID::SUMMON_FIRE_ELEMENTAL)
		name = "fireElemental";
	else if(id == SpellID::SUMMON_EARTH_ELEMENTAL)
		name = "earthElemental";
	else if(id == SpellID::SUMMON_WATER_ELEMENTAL)
		name = "waterElemental";
	else
		name = "airElemental";
	const auto creature = LIBRARY->identifiers()->getIdentifier(ModScope::scopeGame(), "creature", name);
	return creature ? CreatureID(*creature).toEntity(LIBRARY)->getAIValue() : 0;
}
}

int spellBonusValue(const CSpell & spell, int mastery, const std::string & bonusType)
{
	for(const auto & [effectName, effect] : spell.getLevelInfo(mastery).battleEffects.Struct())
		for(const auto & [bonusName, bonus] : effect["bonus"].Struct())
			if(bonus["type"].String() == bonusType)
				return static_cast<int>(bonus["val"].Integer());
	return 0;
}

HeroCaster SpellReader::caster(int side, bool onlyCastable) const
{
	HeroCaster result;
	result.side = side;
	const CGHeroInstance * hero = reader.hero(side);
	if(!hero || !hero->hasSpellbook())
		return result;
	result.mana = hero->mana;

	const auto & battle = reader.game();
	for(const auto & spell : LIBRARY->spellh->getObjects())
	{
		if(!spell || !spell->isCombat() || !hero->canCastThisSpell(spell))
			continue;
		if(onlyCastable && !spell->canBeCast(&battle, spells::Mode::HERO, hero))
			continue;

		spells::BattleCast cast(&battle, hero, spells::Mode::HERO, spell);
		const auto mechanics = spell->battleMechanics(&cast);

		SpellData data;
		data.id = spell->getId().getNum();
		data.casterSide = side;
		data.type = spellType(spell->getId(), *spell);
		if(data.type == SpellType::NONE)
			continue;
		data.level = spell->getLevel();
		data.cost = battle.battleGetSpellCost(spell, hero);
		data.mastery = std::clamp<int>(mechanics->getRangeLevel(), 0, 3);
		data.power = static_cast<int>(mechanics->getEffectPower());
		data.duration = static_cast<int>(mechanics->getEffectDuration());
		data.base = static_cast<int>(std::min<int64_t>(mechanics->getEffectValue(), std::numeric_limits<int>::max() / 4));
		data.alignment = spell->isPositive() ? 1 : spell->isNegative() ? -1 : 0;
		data.mass = mechanics->isMassive();

		for(const auto & school : spell->schools)
			if(school.getNum() >= 0 && school.getNum() < 32)
				data.schools |= 1U << school.getNum();

		const auto value = [&](const std::string & type) { return spellBonusValue(*spell, data.mastery, type); };
		switch(data.type)
		{
		case SpellType::DAMAGE_SINGLE:
		case SpellType::CHAIN_LIGHTNING:
		case SpellType::DAMAGE_MASS:
			data.damageSpell = true;
			break;
		case SpellType::DAMAGE_AREA:
			data.damageSpell = true;
			data.radius = spell->getId() == SpellID::INFERNO ? 2 : 1;
			data.hitsCentre = spell->getId() != SpellID::FROST_RING;
			break;
		case SpellType::SHIELD:
		case SpellType::AIR_SHIELD:
			data.masteryValue = 100 - value("GENERAL_DAMAGE_REDUCTION");
			data.atOnce = true;
			break;
		case SpellType::PROTECTION:
			data.masteryValue = 100 - value("SPELL_DAMAGE_REDUCTION");
			// the school a protection guards against is the school of the spell
			data.atOnce = true;
			break;
		case SpellType::FIRE_SHIELD:
			data.masteryValue = value("BATTLE_EVENT_TRIGGER");
			data.atOnce = true;
			break;
		case SpellType::STONE_SKIN:
		case SpellType::BLOODLUST:
		case SpellType::PRECISION:
			data.masteryValue = value("PRIMARY_SKILL");
			data.atOnce = data.type == SpellType::STONE_SKIN;
			break;
		case SpellType::PRAYER:
			data.masteryValue = value("STACKS_SPEED");
			break;
		case SpellType::WEAKNESS:
		case SpellType::DISRUPTING_RAY:
			data.masteryValue = -value("PRIMARY_SKILL");
			break;
		case SpellType::HASTE:
			data.masteryValue = value("STACKS_SPEED");
			break;
		case SpellType::SLOW:
			data.masteryValue = 100 + value("STACKS_SPEED");
			break;
		case SpellType::MIRTH:
			data.masteryValue = value("MORALE");
			break;
		case SpellType::SORROW:
			data.masteryValue = -value("MORALE");
			break;
		case SpellType::FORTUNE:
			data.masteryValue = value("LUCK");
			break;
		case SpellType::MISFORTUNE:
			data.masteryValue = -value("LUCK");
			break;
		case SpellType::BLESS:
			data.masteryValue = value("ALWAYS_MAXIMUM_DAMAGE");
			break;
		case SpellType::CURSE:
			data.masteryValue = value("ALWAYS_MINIMUM_DAMAGE");
			break;
		case SpellType::COUNTERSTRIKE:
			data.masteryValue = value("ADDITIONAL_RETALIATION");
			data.atOnce = true;
			break;
		case SpellType::ANTI_MAGIC:
			data.masteryValue = value("LEVEL_SPELL_IMMUNITY");
			data.atOnce = true;
			break;
		case SpellType::MAGIC_MIRROR:
			data.masteryValue = value("MAGIC_MIRROR");
			data.atOnce = true;
			break;
		case SpellType::BLIND:
			data.masteryValue = 100 - value("GENERAL_ATTACK_REDUCTION");
			break;
		case SpellType::SUMMON:
			data.masteryValue = spell->getLevelPower(data.mastery);
			data.summonValue = summonedValue(spell->getId());
			break;
		case SpellType::EARTHQUAKE:
			for(const auto & [name, effect] : spell->getLevelInfo(data.mastery).battleEffects.Struct())
				data.masteryValue = std::max(data.masteryValue, static_cast<int>(effect["targetsToAttack"].Integer()));
			break;
		default:
			break;
		}
		result.spells.push_back(data);
	}
	return result;
}

double SpellReader::work(const SpellData & spell, int stack) const
{
	const CGHeroInstance * hero = reader.hero(spell.casterSide);
	if(!hero)
		return 0;
	if(stack < 0)
		return 1;

	const auto * unit = reader.unit(stack);
	const CSpell * definition = SpellID(spell.id).toSpell();
	spells::BattleCast cast(&reader.game(), hero, spells::Mode::HERO, definition);
	const auto mechanics = definition->battleMechanics(&cast);
	if(!mechanics->isReceptive(unit))
		return 0;

	const bool harmful = spell.alignment < 0 || spell.damageSpell;
	return harmful ? std::clamp(1.0 - unit->valOfBonuses(BonusType::MAGIC_RESISTANCE) / 100.0, 0.0, 1.0) : 1.0;
}

int SpellReader::spellDamage(const SpellData & spell, int stack, int amount) const
{
	const CGHeroInstance * hero = reader.hero(spell.casterSide);
	const CSpell * definition = SpellID(spell.id).toSpell();
	const int64_t damage = definition->adjustRawDamage(hero, reader.unit(stack), amount);
	return static_cast<int>(std::clamp<int64_t>(damage, 0, std::numeric_limits<int>::max() / 4));
}

bool SpellReader::hasEffect(const SpellData & spell, int stack) const
{
	return reader.unit(stack)->hasBonusFrom(BonusSource::SPELL_EFFECT, BonusSourceID(SpellID(spell.id)));
}

int SpellReader::morale(int stack) const
{
	return std::clamp(reader.unit(stack)->moraleVal(), -3, 3);
}

int SpellReader::luck(int stack) const
{
	return reader.unit(stack)->luckVal();
}

bool SpellReader::immuneToMorale(int stack) const
{
	const auto * unit = reader.unit(stack);
	return unit->hasBonusOfType(BonusType::UNDEAD) || unit->hasBonusOfType(BonusType::NON_LIVING) || unit->hasBonusOfType(BonusType::NO_MORALE);
}

}
