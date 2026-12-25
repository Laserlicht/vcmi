/*
 * QuickBattleSetup.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "QuickBattleSetup.h"

#include "../CCreatureHandler.h"
#include "../CStack.h"
#include "../GameLibrary.h"
#include "../bonuses/BonusCustomTypes.h"
#include "../entities/building/TownFortifications.h"
#include "../mapObjects/CGHeroInstance.h"
#include "../mapObjects/CGTownInstance.h"
#include "../spells/CSpell.h"
#include "../spells/CSpellHandler.h"

namespace quickbattle
{

namespace
{
/// Target class of a spell: single at every mastery, mass at Expert, mass from Advanced, or area
enum class Aim
{
	SINGLE,
	MASS_AT_EXPERT,
	MASS_FROM_ADVANCED,
	ALWAYS_MASS
};

struct Entry
{
	SpellKind kind;
	Aim aim = Aim::SINGLE;
	int extraTargets = 0;
	bool firstRoundOnly = false;
	bool needsEnemyCaster = false;
};

const std::map<SpellID, Entry> & classification()
{
	static const std::map<SpellID, Entry> table = []()
	{
		std::map<SpellID, Entry> result;
		for(const auto id : {SpellID::MAGIC_ARROW, SpellID::ICE_BOLT, SpellID::LIGHTNING_BOLT, SpellID::IMPLOSION})
			result[id] = {SpellKind::DAMAGE};
		result[SpellID::CHAIN_LIGHTNING] = {SpellKind::CHAIN, Aim::SINGLE, 0, true};
		for(const auto id : {SpellID::FROST_RING, SpellID::FIREBALL, SpellID::METEOR_SHOWER})
			result[id] = {SpellKind::AREA, Aim::SINGLE, 1};
		result[SpellID::INFERNO] = {SpellKind::AREA, Aim::SINGLE, 2, true};
		for(const auto id : {SpellID::DEATH_RIPPLE, SpellID::DESTROY_UNDEAD, SpellID::ARMAGEDDON})
			result[id] = {SpellKind::MASS_DAMAGE, Aim::ALWAYS_MASS};
		for(const auto id : {SpellID::SHIELD, SpellID::AIR_SHIELD, SpellID::STONE_SKIN, SpellID::COUNTERSTRIKE, SpellID::BLESS, SpellID::PRECISION,
			SpellID::PRAYER, SpellID::FORTUNE, SpellID::BLOODLUST, SpellID::HASTE, SpellID::MIRTH, SpellID::CURSE, SpellID::WEAKNESS,
			SpellID::MISFORTUNE, SpellID::SORROW, SpellID::SLOW})
			result[id] = {SpellKind::ENCHANTMENT, Aim::MASS_AT_EXPERT};
		for(const auto id : {SpellID::FIRE_SHIELD, SpellID::SLAYER, SpellID::FRENZY, SpellID::DISRUPTING_RAY, SpellID::BLIND,
			SpellID::TELEPORT, SpellID::CLONE})
			result[id] = {SpellKind::ENCHANTMENT, Aim::SINGLE};
		for(const auto id : {SpellID::PROTECTION_FROM_AIR, SpellID::PROTECTION_FROM_FIRE, SpellID::PROTECTION_FROM_WATER, SpellID::PROTECTION_FROM_EARTH})
			result[id] = {SpellKind::ENCHANTMENT, Aim::MASS_AT_EXPERT, 0, false, true};
		for(const auto id : {SpellID::ANTI_MAGIC, SpellID::MAGIC_MIRROR})
			result[id] = {SpellKind::ENCHANTMENT, Aim::SINGLE, 0, false, true};
		result[SpellID::CURE] = {SpellKind::ENCHANTMENT, Aim::MASS_AT_EXPERT, 0, false, true};
		result[SpellID::BERSERK] = {SpellKind::ENCHANTMENT, Aim::ALWAYS_MASS};
		result[SpellID::DISPEL] = {SpellKind::DISPEL, Aim::MASS_AT_EXPERT, 0, false, true};
		for(const auto id : {SpellID::RESURRECTION, SpellID::ANIMATE_DEAD})
			result[id] = {SpellKind::RAISE};
		return result;
	}();
	return table;
}

bool immune(const CStackInstance & stack, const CSpell & spell)
{
	if(stack.hasBonusOfType(BonusType::SPELL_IMMUNITY, BonusSubtypeID(spell.getId())))
		return true;
	if(spell.getLevel() <= stack.valOfBonuses(BonusType::LEVEL_SPELL_IMMUNITY))
		return true;
	for(const auto & school : spell.schools)
		if(stack.hasBonusOfType(BonusType::SPELL_SCHOOL_IMMUNITY, BonusSubtypeID(school)))
			return true;
	const bool undead = stack.hasBonusOfType(BonusType::UNDEAD);
	if(spell.getId() == SpellID::RESURRECTION)
		return undead || stack.hasBonusOfType(BonusType::NON_LIVING);
	if(spell.getId() == SpellID::ANIMATE_DEAD)
		return !undead;
	return false;
}

Side buildSide(const CArmedInstance & army, const CGHeroInstance * hero)
{
	Side side;
	for(const auto & [slot, instance] : army.Slots())
	{
		const CCreature * creature = instance->getCreature();
		Stack s;
		s.slot = slot.getNum();
		// the identifier under which the stack is found again, its slot
		s.creature = slot.getNum();
		s.count = instance->getCount();
		s.originalCount = s.count;
		s.hitPoints = std::max(1, creature->getBaseHitPoints());
		s.bonusHitPoints = static_cast<int>(instance->getMaxHealth()) - s.hitPoints;
		s.fightRating = creature->getFightValue();
		s.aiValue = creature->getAIValue();
		s.speed = static_cast<int>(instance->getMovementRange());
		s.shooter = instance->hasBonusOfType(BonusType::SHOOTER);
		s.noMeleePenalty = instance->hasBonusOfType(BonusType::NO_MELEE_PENALTY);
		s.doubleShot = instance->hasBonusOfType(BonusType::ADDITIONAL_ATTACK);
		s.flyer = instance->hasBonusOfType(BonusType::FLYING);
		s.ignoresWallPenalty = instance->hasBonusOfType(BonusType::NO_WALL_PENALTY);
		s.familiar = instance->hasBonusOfType(BonusType::MANA_CHANNELING);
		side.stacks.push_back(s);
	}

	if(!hero)
		return side;

	Hero & result = side.hero;
	result.present = true;
	result.attack = hero->getPrimSkillLevel(PrimarySkill::ATTACK);
	result.defense = hero->getPrimSkillLevel(PrimarySkill::DEFENSE);
	result.tactics = hero->getSecSkillLevel(SecondarySkill::TACTICS);
	result.ballistics = hero->getSecSkillLevel(SecondarySkill::BALLISTICS);
	result.archery = hero->valOfBonuses(BonusType::PERCENTAGE_DAMAGE_BOOST, BonusCustomSubtype::damageTypeRanged) / 100.0f;
	result.knowsEarthquake = hero->spellbookContainsSpell(SpellID::EARTHQUAKE);
	result.mana = hero->mana;
	return side;
}

void addSpells(Side & own, const CGHeroInstance & hero, const CArmedInstance & ownArmy, const CArmedInstance & enemyArmy, int levelLimit)
{
	if(!hero.hasSpellbook())
		return;

	const int power = hero.getPrimSkillLevel(PrimarySkill::SPELL_POWER);
	for(const auto & spell : LIBRARY->spellh->getObjects())
	{
		if(!spell || !spell->isCombat() || !hero.canCastThisSpell(spell) || spell->getLevel() > levelLimit)
			continue;
		const auto entry = classification().find(spell->getId());
		if(entry == classification().end())
			continue;

		const int mastery = std::clamp<int>(hero.getSpellSchoolLevel(spell), 0, 3);
		Spell s;
		s.id = spell->getId().getNum();
		s.kind = entry->second.kind;
		s.level = spell->getLevel();
		s.cost = hero.getSpellCost(spell);
		s.mastery = mastery;
		s.base = static_cast<int>(std::min<int64_t>(spell->getBasePower() * static_cast<int64_t>(power) + spell->getLevelPower(mastery), 1000000000));
		s.aiValue = spell->getLevelInfo(mastery).aiValue;
		s.duration = std::max(1, power + hero.valOfBonuses(BonusType::SPELL_DURATION));
		s.alignment = spell->isPositive() ? 1 : -1;
		s.extraTargets = entry->second.extraTargets;
		s.firstRoundOnly = entry->second.firstRoundOnly;
		s.needsEnemyCaster = entry->second.needsEnemyCaster;
		const Aim aim = entry->second.aim;
		s.mass = aim == Aim::ALWAYS_MASS || (aim == Aim::MASS_AT_EXPERT && mastery >= 3) || (aim == Aim::MASS_FROM_ADVANCED && mastery >= 2);
		s.heroDamageFactor = hero.getSpellBonus(spell, 1000, nullptr) / 1000.0;

		const CSpell * definition = spell;
		const auto stackOf = [&ownArmy, &enemyArmy](int side, int slot) -> const CStackInstance *
		{
			const auto & slots = (side == 0 ? ownArmy : enemyArmy).Slots();
			const auto it = slots.find(SlotID(slot));
			return it == slots.end() ? nullptr : it->second.get();
		};
		s.work = [definition, stackOf](int side, int slot)
		{
			const CStackInstance * stack = stackOf(side, slot);
			return stack ? spellShare(*stack, *definition) : 0.0;
		};
		s.damageFactor = [definition, stackOf](int slot)
		{
			const CStackInstance * stack = stackOf(1, slot);
			if(!stack)
				return 1.0;
			int reduction = 0;
			for(const auto & school : definition->schools)
				reduction = std::max(reduction, stack->valOfBonuses(BonusType::SPELL_DAMAGE_REDUCTION, BonusSubtypeID(school)));
			reduction = std::max(reduction, stack->valOfBonuses(BonusType::SPELL_DAMAGE_REDUCTION, BonusSubtypeID(SpellSchool::ANY)));
			return std::max(0.0, 1.0 - reduction / 100.0);
		};
		own.hero.spells.push_back(s);
	}
	std::sort(own.hero.spells.begin(), own.hero.spells.end(), [](const Spell & a, const Spell & b) { return a.id < b.id; });
}
}

Battle fromGame(const CArmedInstance & attacker, const CGHeroInstance * attackerHero, const CArmedInstance & defender, const CGHeroInstance * defenderHero, const CGTownInstance * town)
{
	Battle battle;
	battle.sides[ATTACKER] = buildSide(attacker, attackerHero);
	battle.sides[DEFENDER] = buildSide(defender, defenderHero);

	const bool inhibited = (attackerHero && attackerHero->hasBonusOfType(BonusType::BLOCK_ALL_MAGIC))
		|| (defenderHero && defenderHero->hasBonusOfType(BonusType::BLOCK_ALL_MAGIC));
	// the Recanter's Cloak of either hero limits the spells of both
	int levelLimit = GameConstants::SPELL_LEVELS;
	for(const CGHeroInstance * hero : {attackerHero, defenderHero})
		if(hero)
			for(const auto & bonus : *hero->getBonusesOfType(BonusType::BLOCK_MAGIC_ABOVE))
				levelLimit = std::min(levelLimit, bonus->val);

	if(!inhibited)
	{
		if(attackerHero)
			addSpells(battle.sides[ATTACKER], *attackerHero, attacker, defender, levelLimit);
		if(defenderHero)
			addSpells(battle.sides[DEFENDER], *defenderHero, defender, attacker, levelLimit);
	}

	if(town)
	{
		const auto fortifications = town->fortificationsLevel();
		if(fortifications.upperTowerHealth > 0)
			battle.sides[ATTACKER].walls = Walls::CASTLE;
		else if(fortifications.citadelHealth > 0)
			battle.sides[ATTACKER].walls = Walls::CITADEL;
		else if(fortifications.wallsHealth > 0)
			battle.sides[ATTACKER].walls = Walls::FORT;
	}
	return battle;
}

double heroStrength(const CGHeroInstance * hero)
{
	if(!hero)
		return 1.0;
	return std::sqrt((1 + 0.05 * hero->getPrimSkillLevel(PrimarySkill::ATTACK)) * (1 + 0.05 * hero->getPrimSkillLevel(PrimarySkill::DEFENSE)));
}

Army armyFromGame(const CArmedInstance & army)
{
	Army result;
	for(const auto & [slot, instance] : army.Slots())
	{
		if(slot.getNum() < 0 || slot.getNum() >= static_cast<int>(result.size()))
			continue;
		ArmyStack & s = result[slot.getNum()];
		s.creature = instance->getCreatureID().getNum();
		s.count = instance->getCount();
		s.aiValue = instance->getCreature()->getAIValue();
		s.speed = static_cast<int>(instance->getMovementRange());
		s.shooter = instance->hasBonusOfType(BonusType::SHOOTER);
	}
	return result;
}

double spellShare(const CStackInstance & stack, const CSpell & spell)
{
	if(immune(stack, spell))
		return 0.0;
	if(spell.isNegative() || spell.isDamage())
		return std::clamp(1.0 - stack.valOfBonuses(BonusType::MAGIC_RESISTANCE) / 100.0, 0.0, 1.0);
	return 1.0;
}

}
