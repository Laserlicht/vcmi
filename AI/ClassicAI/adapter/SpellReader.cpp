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
#include "../../../lib/spells/Problem.h"
#include "../../../lib/battle/Destination.h"
#include "../../../lib/bonuses/BonusSelector.h"
#include "../../../lib/bonuses/Bonus.h"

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
		{SpellID::EARTHQUAKE, SpellType::EARTHQUAKE},
		{SpellID::SACRIFICE, SpellType::SACRIFICE},
		{SpellID::HYPNOTIZE, SpellType::HYPNOTIZE},
		{SpellID::TELEPORT, SpellType::TELEPORT},
		{SpellID::DISPEL, SpellType::DISPEL},
		{SpellID::POISON, SpellType::POISON},
		{SpellID::AGE, SpellType::AGING},
		{SpellID::DISEASE, SpellType::DISEASE},
		{SpellID::BERSERK, SpellType::BERSERK_EFFECT}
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

SpellData SpellReader::describe(const CSpell & spell, int side, int casterStack, int mastery) const
{
	SpellData data;
	data.id = spell.getId().getNum();
	data.casterSide = side;
	data.casterStack = casterStack;
	data.type = spellType(spell.getId(), spell);
	data.level = spell.getLevel();
	data.mastery = std::clamp(mastery, 0, 3);
	data.alignment = spell.isPositive() ? 1 : spell.isNegative() ? -1 : 0;

	for(const auto & school : spell.schools)
		if(school.getNum() >= 0 && school.getNum() < 32)
			data.schools |= 1U << school.getNum();

	const auto value = [&](const std::string & type) { return spellBonusValue(spell, data.mastery, type); };
	switch(data.type)
	{
	case SpellType::DAMAGE_SINGLE:
	case SpellType::CHAIN_LIGHTNING:
	case SpellType::DAMAGE_MASS:
		data.damageSpell = true;
		break;
	case SpellType::DAMAGE_AREA:
		data.damageSpell = true;
		data.radius = spell.getId() == SpellID::INFERNO ? 2 : 1;
		data.hitsCentre = spell.getId() != SpellID::FROST_RING;
		break;
	case SpellType::SHIELD:
	case SpellType::AIR_SHIELD:
		data.masteryValue = 100 - value("GENERAL_DAMAGE_REDUCTION");
		data.atOnce = true;
		break;
	case SpellType::PROTECTION:
		data.masteryValue = 100 - value("SPELL_DAMAGE_REDUCTION");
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
	case SpellType::HASTE:
		data.masteryValue = value("STACKS_SPEED");
		break;
	case SpellType::WEAKNESS:
	case SpellType::DISRUPTING_RAY:
		data.masteryValue = -value("PRIMARY_SKILL");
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
		data.masteryValue = spell.getLevelPower(data.mastery);
		data.summonValue = summonedValue(spell.getId());
		break;
	case SpellType::SACRIFICE:
		data.masteryValue = spell.getLevelPower(data.mastery);
		break;
	case SpellType::RESURRECTION:
		data.temporary = spell.getId() == SpellID::RESURRECTION && data.mastery < 2;
		break;
	case SpellType::EARTHQUAKE:
		for(const auto & [name, effect] : spell.getLevelInfo(data.mastery).battleEffects.Struct())
			data.masteryValue = std::max(data.masteryValue, static_cast<int>(effect["targetsToAttack"].Integer()));
		break;
	default:
		break;
	}
	return data;
}

const spells::Caster * SpellReader::casterOf(const SpellData & spell) const
{
	if(spell.casterStack >= 0)
		return reader.unit(spell.casterStack);
	return reader.hero(spell.casterSide);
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
		// creature effects are only priced when they are removed
		const SpellType type = spellType(spell->getId(), *spell);
		if(type == SpellType::NONE || type == SpellType::POISON || type == SpellType::AGING || type == SpellType::DISEASE
			|| type == SpellType::BERSERK_EFFECT || spell->isCreatureAbility())
			continue;

		spells::BattleCast cast(&battle, hero, spells::Mode::HERO, spell);
		const auto mechanics = spell->battleMechanics(&cast);

		SpellData data = describe(*spell, side, -1, mechanics->getRangeLevel());
		data.cost = battle.battleGetSpellCost(spell, hero);
		data.power = static_cast<int>(mechanics->getEffectPower());
		data.duration = static_cast<int>(mechanics->getEffectDuration());
		data.base = static_cast<int>(std::min<int64_t>(mechanics->getEffectValue(), std::numeric_limits<int>::max() / 4));
		data.mass = mechanics->isMassive();
		result.spells.push_back(data);
	}
	return result;
}

double SpellReader::work(const SpellData & spell, int stack) const
{
	const spells::Caster * caster = casterOf(spell);
	if(!caster)
		return 0;
	if(stack < 0)
		return 1;

	const auto * unit = reader.unit(stack);
	const CSpell * definition = SpellID(spell.id).toSpell();
	const auto mode = spell.casterStack >= 0 ? spells::Mode::CREATURE_ACTIVE : spells::Mode::HERO;
	spells::BattleCast cast(&reader.game(), caster, mode, definition);
	const auto mechanics = definition->battleMechanics(&cast);

	// spells aimed at one stack are checked as the game would check the cast
	const bool aimed = !spell.damageSpell && !spell.mass && !mechanics->isMassive()
		&& spell.type != SpellType::TELEPORT && spell.type != SpellType::SACRIFICE;
	if(aimed)
	{
		spells::detail::ProblemImpl problem;
		if(!mechanics->canBeCastAt({battle::Destination(unit)}, problem))
			return 0;
	}
	else if(!mechanics->isReceptive(unit))
		return 0;

	const bool harmful = spell.alignment < 0 || spell.damageSpell;
	return harmful ? std::clamp(1.0 - unit->valOfBonuses(BonusType::MAGIC_RESISTANCE) / 100.0, 0.0, 1.0) : 1.0;
}

int SpellReader::spellDamage(const SpellData & spell, int stack, int amount) const
{
	const spells::Caster * caster = casterOf(spell);
	// a side without a hero adds no hero bonuses: the stack itself stands in as caster
	if(!caster)
		caster = reader.unit(stack);
	const CSpell * definition = SpellID(spell.id).toSpell();
	const int64_t damage = definition->adjustRawDamage(caster, reader.unit(stack), amount);
	return static_cast<int>(std::clamp<int64_t>(damage, 0, std::numeric_limits<int>::max() / 4));
}

bool SpellReader::hasEffect(const SpellData & spell, int stack) const
{
	return reader.unit(stack)->hasBonusFrom(BonusSource::SPELL_EFFECT, BonusSourceID(SpellID(spell.id)));
}

std::vector<SpellData> SpellReader::activeEffects(int stack) const
{
	const auto * unit = reader.unit(stack);
	const auto bonuses = unit->getBonuses(Selector::sourceTypeSel(BonusSource::SPELL_EFFECT));

	// remaining turns and mastery of every active spell
	std::map<SpellID, std::pair<int, int>> active;
	for(const auto & bonus : *bonuses)
	{
		const auto source = bonus->sid.as<SpellWithMasteryID>();
		auto & [turns, mastery] = active[source.getSpellID()];
		turns = std::max<int>(turns, Bonus::NTurns(bonus.get()) ? bonus->turnsRemain : 1);
		mastery = std::max(mastery, std::clamp(static_cast<int>(source.getMastery()), 0, 3));
	}

	std::vector<SpellData> result;
	for(const auto & [id, state] : active)
	{
		const CSpell * spell = id.toSpell();
		if(!spell || spellType(id, *spell) == SpellType::NONE)
			continue;

		SpellData data = describe(*spell, 1 - reader.field.stacks.at(stack).side, -1, state.second);
		data.duration = state.first;
		data.power = state.first;
		result.push_back(data);
	}
	return result;
}

std::vector<Hex> SpellReader::teleportHexes(const SpellData & spell, int stack) const
{
	std::vector<Hex> result;
	const CGHeroInstance * hero = reader.hero(spell.casterSide);
	if(!hero)
		return result;

	const auto * unit = reader.unit(stack);
	const Stack & s = reader.field.stacks.at(stack);
	const CSpell * definition = SpellID(spell.id).toSpell();
	spells::BattleCast cast(&reader.game(), hero, spells::Mode::HERO, definition);
	const auto mechanics = definition->battleMechanics(&cast);

	for(Hex base = 0; base < FIELD_SIZE; ++base)
	{
		const BattleHex destination(BattleReader::gamePosition(s, base));
		if(!destination.isAvailable())
			continue;
		spells::detail::ProblemImpl problem;
		if(mechanics->canBeCastAt({battle::Destination(unit), battle::Destination(destination)}, problem))
			result.push_back(base);
	}
	return result;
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

std::optional<CreatureCast> CreatureReader::ability(int stack) const
{
	const auto * unit = reader.unit(stack);
	if(!unit->canCast())
		return std::nullopt;

	const int side = reader.field.stacks.at(stack).controller();
	const auto masteryFor = [&](const CSpell & spell)
	{
		return std::clamp(unit->getSpellSchoolLevel(&spell), 0, 3);
	};
	const auto build = [&](const CSpell & spell, CreatureCast::Kind kind)
	{
		CreatureCast result;
		result.kind = kind;
		spells::BattleCast cast(&reader.game(), unit, spells::Mode::CREATURE_ACTIVE, &spell);
		const auto mechanics = spell.battleMechanics(&cast);
		result.spell = spells.describe(spell, side, stack, masteryFor(spell));
		result.spell.power = static_cast<int>(mechanics->getEffectPower());
		result.spell.duration = static_cast<int>(mechanics->getEffectDuration());
		result.spell.base = static_cast<int>(std::min<int64_t>(mechanics->getEffectValue(), std::numeric_limits<int>::max() / 4));
		result.spell.mass = mechanics->isMassive();
		return result;
	};
	const auto can = [&](const SpellID & id)
	{
		return unit->hasBonus(Selector::typeSubtype(BonusType::SPELLCASTER, BonusSubtypeID(id)));
	};

	if(unit->hasBonusOfType(BonusType::RANDOM_SPELLCASTER))
	{
		// the spell is drawn by the game when it is cast, so only the kind matters here
		CreatureCast result;
		result.kind = CreatureCast::Kind::RANDOM_ENCHANTMENT;
		result.spell.casterStack = stack;
		result.spell.casterSide = side;
		return result;
	}

	const auto summonDemons = LIBRARY->identifiers()->getIdentifier(ModScope::scopeGame(), "spell", std::string("summonDemons"));
	const SpellID demonSpell = summonDemons ? SpellID(*summonDemons) : SpellID(SpellID::NONE);
	for(const auto & id : {SpellID(SpellID::RESURRECTION), demonSpell})
	{
		if(!id.hasValue() || !can(id))
			continue;
		const bool demons = id == demonSpell;
		CreatureCast result = build(*id.toSpell(), demons ? CreatureCast::Kind::DEMONS : CreatureCast::Kind::RAISE);
		result.healthPerCreature = unit->valOfBonuses(BonusType::SPECIFIC_SPELL_POWER, BonusSubtypeID(id));
		if(demons)
		{
			const auto demon = LIBRARY->identifiers()->getIdentifier(ModScope::scopeGame(), "creature", std::string("demon"));
			if(!demon)
				return std::nullopt;
			const CCreature * creature = static_cast<const CCreature *>(CreatureID(*demon).toEntity(LIBRARY));
			const CGHeroInstance * hero = reader.hero(side);

			Stack & s = result.demon;
			s.side = side;
			s.count = 1;
			s.originalCount = 1;
			s.hp = std::max<int>(1, creature->getMaxHealth());
			s.fightValue = creature->getFightValue();
			s.minDamage = creature->getBaseDamageMin();
			s.maxDamage = creature->getBaseDamageMax();
			s.averageDamage = (s.minDamage + s.maxDamage) / 2.0;
			s.tableAttack = creature->getBaseAttack();
			s.tableDefense = creature->getBaseDefense();
			s.attackMelee = s.tableAttack + (hero ? hero->getPrimSkillLevel(PrimarySkill::ATTACK) : 0);
			s.attackRanged = s.attackMelee;
			s.defense = s.tableDefense + (hero ? hero->getPrimSkillLevel(PrimarySkill::DEFENSE) : 0);
		}
		return result;
	}

	if(can(SpellID::BLOODLUST))
		return build(*SpellID(SpellID::BLOODLUST).toSpell(), CreatureCast::Kind::ENCHANTMENT);

	if(rolled.hasValue() && can(rolled) && rolled.toSpell()->isDamage())
		return build(*rolled.toSpell(), CreatureCast::Kind::ROLLED_DAMAGE);

	return std::nullopt;
}

bool CreatureReader::canRaise(int caster, int target) const
{
	const auto cast = ability(caster);
	if(!cast)
		return false;
	const CSpell * spell = SpellID(cast->spell.id).toSpell();
	spells::BattleCast event(&reader.game(), reader.unit(caster), spells::Mode::CREATURE_ACTIVE, spell);
	const auto mechanics = spell->battleMechanics(&event);
	spells::detail::ProblemImpl problem;
	return mechanics->canBeCastAt({battle::Destination(reader.unit(target))}, problem);
}

std::vector<SpellData> CreatureReader::usefulSpells(int caster, int target) const
{
	const auto cast = ability(caster);
	if(!cast)
		return {};

	const int side = reader.field.stacks.at(caster).controller();
	const Stack & subject = reader.field.stacks.at(target);
	const auto enemy = [&](const auto & predicate)
	{
		return std::any_of(reader.field.stacks.begin(), reader.field.stacks.end(), [&](const Stack & s)
		{
			return s.side != side && s.alive() && !s.isTower() && predicate(s);
		});
	};
	const bool enemyHero = reader.hero(1 - side) != nullptr;
	const bool enemyMelee = enemy([](const Stack & s) { return !s.canShoot; });
	const bool enemyShooter = enemy([](const Stack & s) { return s.canShoot; });

	// the candidates and their conditions are those of the game
	std::vector<std::pair<SpellID, bool>> candidates;
	if(cast->kind == CreatureCast::Kind::ENCHANTMENT)
		candidates = {{SpellID(cast->spell.id), true}};
	else
		candidates = {
			{SpellID::SHIELD, enemyMelee}, {SpellID::AIR_SHIELD, enemyShooter}, {SpellID::FIRE_SHIELD, enemyMelee},
			{SpellID::PROTECTION_FROM_AIR, enemyHero}, {SpellID::PROTECTION_FROM_FIRE, enemyHero},
			{SpellID::PROTECTION_FROM_WATER, enemyHero}, {SpellID::PROTECTION_FROM_EARTH, enemyHero},
			{SpellID::ANTI_MAGIC, enemyHero}, {SpellID::MAGIC_MIRROR, enemyHero},
			{SpellID::CURE, subject.topDamage > 0}, {SpellID::BLESS, true}, {SpellID::BLOODLUST, !subject.canShoot},
			{SpellID::PRECISION, subject.canShoot}, {SpellID::STONE_SKIN, true}, {SpellID::PRAYER, true},
			{SpellID::MIRTH, true}, {SpellID::FORTUNE, true}, {SpellID::HASTE, true},
			{SpellID::SLAYER, enemy([](const Stack & s) { return s.slayerLevel >= 0; })}, {SpellID::COUNTERSTRIKE, true}
		};

	std::vector<SpellData> result;
	for(const auto & [id, useful] : candidates)
	{
		if(!useful)
			continue;
		const CSpell * spell = id.toSpell();
		// the mastery of the ability, raised by magic terrain
		const int level = std::clamp(reader.unit(caster)->getAbilitySpellLevel(2, spell), 0, 3);
		SpellData data = spells.describe(*spell, side, caster, level);
		spells::BattleCast event(&reader.game(), reader.unit(caster), spells::Mode::CREATURE_ACTIVE, spell);
		event.setSpellLevel(level);
		data.power = 6;
		data.duration = 6;
		data.base = static_cast<int>(spell->getBasePower() * 6 + spell->getLevelPower(level));
		data.mass = spell->battleMechanics(&event)->isMassive();
		if(!spells.hasEffect(data, target) && spells.work(data, target) > 0)
			result.push_back(data);
	}
	return result;
}

}
