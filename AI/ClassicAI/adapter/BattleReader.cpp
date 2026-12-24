/*
 * BattleReader.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "BattleReader.h"
#include "SpellReader.h"
#include "../core/SpellWorth.h"

#include "../../../lib/GameLibrary.h"
#include "../../../lib/StartInfo.h"
#include "../../../lib/CStack.h"
#include "../../../lib/CCreatureHandler.h"
#include "../../../lib/battle/BattleAttackInfo.h"
#include "../../../lib/battle/CObstacleInstance.h"
#include "../../../lib/battle/CPlayerBattleCallback.h"
#include "../../../lib/battle/CUnitState.h"
#include "../../../lib/battle/IBattleState.h"
#include "../../../lib/battle/Unit.h"
#include "../../../lib/bonuses/BonusCustomTypes.h"
#include "../../../lib/bonuses/BonusSelector.h"
#include "../../../lib/callback/IGameInfoCallback.h"
#include "../../../lib/constants/EntityIdentifiers.h"
#include "../../../lib/constants/StringConstants.h"
#include "../../../lib/json/JsonNode.h"
#include "../../../lib/json/JsonUtils.h"
#include "../../../lib/entities/building/TownFortifications.h"
#include "../../../lib/modding/IdentifierStorage.h"
#include "../../../lib/modding/ModScope.h"
#include "../../../lib/mapObjects/CGHeroInstance.h"
#include "../../../lib/mapObjects/CGTownInstance.h"
#include "../../../lib/spells/CSpell.h"

namespace classicai
{

Hex BattleReader::baseOf(const battle::Unit * unit)
{
	return unit->doubleWide() ? unit->occupiedHex().toInt() : unit->getPosition().toInt();
}

Hex BattleReader::gamePosition(const Stack & stack, Hex base)
{
	return stack.wide ? stack.front(base) : base;
}

BattleReader::BattleReader(std::shared_ptr<CPlayerBattleCallback> battle, const Environment & env)
	: battle(std::move(battle))
	, env(env)
{
	auto present = this->battle->battleGetUnitsIf([](const battle::Unit * u)
	{
		return !u->isGhost();
	});

	std::sort(present.begin(), present.end(), [](const battle::Unit * a, const battle::Unit * b)
	{
		return std::make_tuple(a->unitSide(), a->unitSlot().getNum() < 0, a->unitSlot().getNum(), a->unitId())
			< std::make_tuple(b->unitSide(), b->unitSlot().getNum() < 0, b->unitSlot().getNum(), b->unitId());
	});

	const StartInfo * start = env.game()->getStartInfo();
	field.difficulty = static_cast<Difficulty>(std::clamp<int>(start->difficulty, 0, 4));
	field.computer = {true, true};

	for(const auto * u : present)
	{
		units.push_back(u);
		field.stacks.push_back(readStack(u));

		const PlayerColor owner = u->unitOwner();
		if(owner.isValidPlayer() && start->playerInfos.count(owner) && start->playerInfos.at(owner).isControlledByHuman())
			field.computer.at(static_cast<int>(u->unitSide())) = false;
	}

	readTuning();
	field.targets.resize(field.stacks.size());
	field.tactics = this->battle->battleTacticDist() > 0;
	readObstacles();
	readSiege();
}

Stack BattleReader::readStack(const battle::Unit * u) const
{
	const auto state = u->acquireState();
	const auto * creature = u->unitType();
	const auto has = [u](BonusType type) { return u->hasBonusOfType(type); };

	Stack s;
	s.id = static_cast<int>(u->unitId());
	s.side = static_cast<int>(u->unitSide());
	s.slot = u->unitSlot().getNum();
	s.count = u->alive() ? u->getCount() : 0;
	s.originalCount = u->unitBaseAmount();
	s.hp = std::max<int>(1, u->getMaxHealth());
	s.topDamage = u->alive() ? s.hp - u->getFirstHPleft() : 0;
	s.wide = u->doubleWide();
	s.position = u->getPosition().isValid() ? baseOf(u) : NO_HEX;
	s.flyer = has(BonusType::FLYING);
	s.shooter = u->isShooter();
	s.noMeleePenalty = has(BonusType::NO_MELEE_PENALTY);
	s.strikesTwice = has(BonusType::ADDITIONAL_ATTACK);
	s.allAroundAttack = has(BonusType::ATTACKS_ALL_ADJACENT);
	s.threeHeadedAttack = has(BonusType::THREE_HEADED_ATTACK);
	s.breathAttack = has(BonusType::TWO_HEX_ATTACK_BREATH);
	s.areaShot = has(BonusType::SPELL_LIKE_ATTACK);
	s.wallBreaker = has(BonusType::CATAPULT) && !u->isCatapult();
	s.noRetaliation = has(BonusType::BLOCKS_RETALIATION);
	s.harpy = has(BonusType::RETURN_AFTER_STRIKE);
	s.charger = has(BonusType::JOUSTING);
	s.undead = has(BonusType::UNDEAD);
	s.fireImmune = u->hasBonusOfType(BonusType::SPELL_SCHOOL_IMMUNITY, BonusSubtypeID(SpellSchool(SpellSchool::FIRE)));
	s.clone = u->isClone();
	s.summoned = u->unitSlot() == SlotID::SUMMONED_SLOT_PLACEHOLDER;

	if(u->isCatapult())
		s.machine = Machine::CATAPULT;
	else if(u->isBallista())
		s.machine = Machine::BALLISTA;
	else if(u->isFirstAidTent())
		s.machine = Machine::FIRST_AID_TENT;
	else if(u->isAmmoCart())
		s.machine = Machine::AMMO_CART;
	else if(u->isTurret())
		s.machine = Machine::ARROW_TOWER;

	s.speed = static_cast<int>(u->getMovementRange(0));
	s.fightValue = creature->getFightValue();
	s.aiValue = creature->getAIValue();
	s.tier = creature->getLevel();
	if(has(BonusType::KING))
		s.slayerLevel = u->valOfBonuses(BonusType::KING);
	s.tableAttack = creature->getBaseAttack();
	s.tableDefense = creature->getBaseDefense();
	s.minDamage = creature->getBaseDamageMin();
	s.maxDamage = creature->getBaseDamageMax();

	const bool ranged = u->isShooter();
	if(has(BonusType::ALWAYS_MAXIMUM_DAMAGE))
		s.averageDamage = state->getMaxDamage(ranged);
	else if(has(BonusType::ALWAYS_MINIMUM_DAMAGE))
		s.averageDamage = state->getMinDamage(ranged);
	else
		s.averageDamage = (state->getMinDamage(ranged) + state->getMaxDamage(ranged)) / 2.0;

	s.attackMelee = state->getAttack(false);
	s.attackRanged = state->getAttack(true);
	s.defense = state->getDefense(false);

	const auto reductions = u->getBonuses(Selector::type()(BonusType::GENERAL_DAMAGE_REDUCTION));
	for(const auto & bonus : *reductions)
	{
		const float factor = std::max(0.0f, 1.0f - bonus->val / 100.0f);
		const bool all = bonus->subtype == BonusSubtypeID(BonusCustomSubtype::damageTypeAll);
		if(all || bonus->subtype == BonusSubtypeID(BonusCustomSubtype::damageTypeMelee))
			s.reductionMelee *= factor;
		if(all || bonus->subtype == BonusSubtypeID(BonusCustomSubtype::damageTypeRanged))
			s.reductionRanged *= factor;
	}
	if(const auto script = LIBRARY->identifiers()->getIdentifier(ModScope::scopeGame(), "script", std::string("fireShield")))
		s.fireShield = u->valOfBonuses(BonusType::BATTLE_EVENT_TRIGGER, BonusSubtypeID(ScriptID(*script))) / 100.0f;

	s.retaliations = 0;
	if(u->alive() && u->ableToRetaliate())
		s.retaliations = state->counterAttacks.isLimited() ? state->counterAttacks.available() : 1000;

	const auto * hero = battle->battleGetOwnerHero(u);
	if(u->isBallista() && hero)
		s.artilleryLevel = hero->getSecSkillLevel(SecondarySkill::ARTILLERY);

	s.canShoot = u->alive() && battle->battleCanShoot(u);
	s.rangedReady = u->alive() && u->canShoot();
	s.shootsWhenBlocked = u->canShootBlocked();
	s.incapacitated = has(BonusType::NOT_ACTIVE) && !u->isAmmoCart();
	if(s.incapacitated)
	{
		const auto disabling = u->getBonuses(Selector::type()(BonusType::NOT_ACTIVE));
		for(const auto & bonus : *disabling)
			if(Bonus::NTurns(bonus.get()) && bonus->turnsRemain > 1)
				s.longDisabled = true;
	}
	s.petrified = u->hasBonusFrom(BonusSource::SPELL_EFFECT, BonusSourceID(SpellID(SpellID::STONE_GAZE)));
	s.hypnotised = u->alive() && u->isHypnotized();
	s.berserk = has(BonusType::ATTACKS_NEAREST_CREATURE);
	s.bound = has(BonusType::BIND_EFFECT);
	s.hasActed = u->moved(0);
	s.waited = u->waited(0);
	return s;
}

void BattleReader::readTuning()
{
	static const JsonNode settings = JsonUtils::assembleFromFiles("config/ai/classic/classicai-settings.json");
	const JsonNode & node = settings[GameConstants::DIFFICULTY_NAMES[static_cast<int>(field.difficulty)]];

	const auto read = [&node](const std::string & name, auto & value)
	{
		if(node[name].isNumber())
			value = static_cast<std::remove_reference_t<decltype(value)>>(node[name].Float());
	};

	Tuning & t = field.tuning;
	read("meleeRandomLow", t.meleeRandomLow);
	read("meleeRandomHigh", t.meleeRandomHigh);
	read("spellRandomLow", t.spellRandomLow);
	read("spellRandomHigh", t.spellRandomHigh);
	read("plentyOfCasts", t.plentyOfCasts);
	read("normalRetreatSkipChance", t.normalRetreatSkipChance);
	read("retreatArtifactLimit", t.retreatArtifactLimit);
	read("retreatExperienceLimit", t.retreatExperienceLimit);
	read("heroPrice", t.heroPrice);
	read("retreatThreshold", t.retreatThreshold);
	read("retreatPerDifficulty", t.retreatPerDifficulty);
	read("retreatAttackerDeduction", t.retreatAttackerDeduction);
	read("genieSkipChance", t.genieSkipChance);
	read("incapacitatedDivisor", t.incapacitatedDivisor);
	read("turnLimit", t.turnLimit);
	read("wallPreference", t.wallPreference);
}

void BattleReader::readObstacles()
{
	for(const auto & obstacle : battle->battleGetAllObstacles())
	{
		const auto * created = dynamic_cast<const SpellCreatedObstacle *>(obstacle.get());
		if(obstacle->obstacleType == CObstacleInstance::MOAT)
		{
			for(const auto & hex : obstacle->getAffectedTiles())
			{
				field.moat.set(hex.toInt());
				slowingHexes.set(hex.toInt());
			}
			if(created)
				field.siege.moatDamage = created->minimalDamage;
			continue;
		}

		if(obstacle->stopsMovement())
		{
			for(const auto & hex : obstacle->getStoppingTile())
				slowingHexes.set(hex.toInt());
		}
		else if(created && created->passable && created->minimalDamage > 0)
		{
			for(const auto & hex : created->getAffectedTiles())
				field.fireWalls.emplace_back(hex.toInt(), created->minimalDamage);
		}
	}
}

void BattleReader::readSiege()
{
	const auto fortifications = battle->battleGetFortifications();
	const auto * town = battle->battleGetDefendedTown();
	if(!town || fortifications.wallsHealth <= 0)
		return;

	const auto strength = [this](EWallPart part)
	{
		return std::max(0, static_cast<int>(battle->battleGetWallState(part)));
	};

	Siege & siege = field.siege;
	siege.active = true;
	siege.wall = {strength(EWallPart::UPPER_WALL), strength(EWallPart::OVER_GATE), strength(EWallPart::BELOW_GATE), strength(EWallPart::BOTTOM_WALL)};
	siege.gate = battle->battleGetGateState() == EGateState::DESTROYED ? 0 : std::max(1, strength(EWallPart::GATE));
	siege.citadel = fortifications.citadelHealth > 0;
	siege.castle = fortifications.upperTowerHealth > 0;
	siege.keep = siege.citadel ? strength(EWallPart::KEEP) : 0;
	siege.upperTower = siege.castle ? strength(EWallPart::UPPER_TOWER) : 0;
	siege.lowerTower = siege.castle ? strength(EWallPart::BOTTOM_TOWER) : 0;
	if(fortifications.citadelShooter.hasValue())
		siege.archerValue = fortifications.citadelShooter.toEntity(LIBRARY)->getAIValue();
	siege.buildings = static_cast<int>(town->getBuildings().size());

	const EGateState gate = battle->battleGetGateState();
	siege.drawbridgeUp = gate == EGateState::CLOSED || gate == EGateState::BLOCKED;
}

int BattleReader::damage(int attacker, int defender, bool ranged, int troops, int chargeDistance) const
{
	const battle::Unit * a = units.at(attacker);
	const battle::Unit * d = units.at(defender);
	const int count = a->getCount();
	if(count <= 0 || troops <= 0)
		return 1;

	auto state = a->acquireState();
	int64_t excess = state->getAvailableHealth() - static_cast<int64_t>(troops) * state->getMaxHealth();
	if(excess > 0)
		state->damage(excess);

	const BattleAttackInfo info(state.get(), d, chargeDistance, ranged);
	const DamageEstimation estimation = battle->battleEstimateDamage(info);
	int64_t average = (estimation.damage.min + estimation.damage.max) / 2;

	// simulations may ask for more creatures than are alive
	if(troops > state->getCount())
		average = average * troops / std::max(1, state->getCount());

	return static_cast<int>(std::clamp<int64_t>(average, 1, std::numeric_limits<int>::max() / 4));
}

void BattleReader::terrain(int stack, std::bitset<FIELD_SIZE> & blocked, std::bitset<FIELD_SIZE> & slowing) const
{
	const battle::Unit * u = units.at(stack);
	const AccessibilityInfo accessibility = battle->getAccessibility();
	const bool defender = u->unitSide() == BattleSide::DEFENDER;

	blocked.reset();
	for(Hex h = 0; h < FIELD_SIZE; ++h)
	{
		const EAccessibility state = accessibility.at(h);
		const bool open = state == EAccessibility::ACCESSIBLE || state == EAccessibility::ALIVE_STACK
			|| (state == EAccessibility::GATE && defender);
		if(!open)
			blocked.set(h);
	}

	slowing = slowingHexes;
	if(field.siege.active && (defender || !field.siege.drawbridgeUp))
	{
		slowing.reset(GATE_MOAT_HEX);
		slowing.reset(GATE_OUTER_MOAT_HEX);
	}
}

const CGHeroInstance * BattleReader::hero(int side) const
{
	// the specification also reads the hero of the enemy, which the player callback does not offer
	return battle->getBattle()->getSideHero(static_cast<BattleSide>(side));
}

int BattleReader::enemyAreaSpellDamage(int stack) const
{
	const SpellReader spells(*this);
	int result = 0;
	const HeroCaster enemy = spells.caster(1 - field.stacks.at(stack).controller(), false);
	for(const SpellData & spell : enemy.spells)
	{
		if(spell.type != SpellType::DAMAGE_AREA || spell.cost > enemy.mana)
			continue;
		const int damage = spells.spellDamage(spell, stack, spell.base);
		result = std::max(result, static_cast<int>(damage * spells.work(spell, stack)));
	}
	return result;
}

int BattleReader::heroSpellForce(int side, int armyWorth) const
{
	const SpellReader spells(*this);
	const HeroCaster caster = spells.caster(side, false);
	int result = 0;
	for(const SpellData & spell : caster.spells)
	{
		if(spell.type != SpellType::DAMAGE_SINGLE && spell.type != SpellType::DAMAGE_AREA)
			continue;
		SpellWorthInput input;
		input.spellClass = SpellClass::DAMAGE;
		input.aiValue = SpellID(spell.id).toSpell()->getLevelInfo(spell.mastery).aiValue;
		input.mastery = spell.mastery;
		input.power = spell.power;
		input.casts = spell.cost > 0 ? caster.mana / spell.cost : 1000;
		input.army = armyWorth;
		result = std::max(result, plainSpellWorth(input, nullptr, 0));
	}
	return result;
}

int BattleReader::indexOf(const battle::Unit * u) const
{
	for(size_t i = 0; i < units.size(); ++i)
		if(units[i]->unitId() == u->unitId())
			return static_cast<int>(i);
	return -1;
}

}
