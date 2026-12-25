/*
 * Values.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "Values.h"

#include "../ArtifactReader.h"
#include "../../core/CombatModel.h"
#include "../../core/SpellWorth.h"

#include "../../../../lib/CCreatureHandler.h"
#include "../../../../lib/CPlayerState.h"
#include "../../../../lib/CSkillHandler.h"
#include "../../../../lib/GameConstants.h"
#include "../../../../lib/GameLibrary.h"
#include "../../../../lib/IGameSettings.h"
#include "../../../../lib/StartInfo.h"
#include "../../../../lib/TerrainHandler.h"
#include "../../../../lib/battle/QuickBattleSetup.h"
#include "../../../../lib/callback/CCallback.h"
#include "../../../../lib/entities/artifact/CArtifact.h"
#include "../../../../lib/entities/artifact/CArtifactInstance.h"
#include "../../../../lib/entities/hero/CHeroClass.h"
#include "../../../../lib/entities/hero/CHeroHandler.h"
#include "../../../../lib/entities/ResourceTypeHandler.h"
#include "../../../../lib/gameState/CGameState.h"
#include "../../../../lib/json/JsonNode.h"
#include "../../../../lib/mapObjects/CGHeroInstance.h"
#include "../../../../lib/mapObjects/CGTownInstance.h"
#include "../../../../lib/mapping/CMap.h"
#include "../../../../lib/mapping/CMapHeader.h"
#include "../../../../lib/spells/CSpell.h"
#include "../../../../lib/spells/CSpellHandler.h"

namespace classicai
{

namespace
{
constexpr int LEVEL_BASE = 2500;
constexpr int SKILL_SCALE = 40;

SpellClass spellClass(const SpellID & id)
{
	if(id == SpellID::MAGIC_ARROW || id == SpellID::ICE_BOLT || id == SpellID::LIGHTNING_BOLT || id == SpellID::IMPLOSION
		|| id == SpellID::FROST_RING || id == SpellID::FIREBALL || id == SpellID::METEOR_SHOWER)
		return SpellClass::DAMAGE;
	if(id == SpellID::CHAIN_LIGHTNING || id == SpellID::INFERNO)
		return SpellClass::FIRST_ROUND_DAMAGE;
	if(id == SpellID::DEATH_RIPPLE || id == SpellID::DESTROY_UNDEAD || id == SpellID::ARMAGEDDON)
		return SpellClass::MASS_DAMAGE;
	if(id == SpellID::SUMMON_FIRE_ELEMENTAL || id == SpellID::SUMMON_EARTH_ELEMENTAL || id == SpellID::SUMMON_WATER_ELEMENTAL
		|| id == SpellID::SUMMON_AIR_ELEMENTAL || id == SpellID::HYPNOTIZE || id == SpellID::RESURRECTION || id == SpellID::ANIMATE_DEAD)
		return SpellClass::SUMMONING;
	const CSpell * spell = id.toSpell();
	if(id == SpellID::EARTHQUAKE || travelSpell(*spell) != TravelSpell::NONE)
		return SpellClass::SPECIAL;
	if(spell->isCombat() && !spell->isDamage() && id != SpellID::SACRIFICE && id != SpellID::FORGETFULNESS
		&& id != SpellID::REMOVE_OBSTACLE && id != SpellID::QUICKSAND && id != SpellID::LAND_MINE
		&& id != SpellID::FORCE_FIELD && id != SpellID::FIRE_WALL)
		return SpellClass::ENCHANTMENT;
	return SpellClass::NONE;
}

bool massAt(const SpellID & id, int mastery)
{
	static const std::set<SpellID> single = {SpellID::FIRE_SHIELD, SpellID::ANTI_MAGIC, SpellID::MAGIC_MIRROR, SpellID::SLAYER,
		SpellID::FRENZY, SpellID::DISRUPTING_RAY, SpellID::BLIND, SpellID::TELEPORT, SpellID::CLONE};
	if(id == SpellID::BERSERK)
		return true;
	return mastery >= 3 && !single.count(id);
}

/// Classes of single-target damage, first-round damage and mass damage are compared separately
bool isDamageClass(SpellClass c)
{
	return c == SpellClass::DAMAGE || c == SpellClass::FIRST_ROUND_DAMAGE || c == SpellClass::MASS_DAMAGE;
}
}

TravelSpell travelSpell(const CSpell & spell)
{
	if(!spell.isAdventure())
		return TravelSpell::NONE;
	const JsonNode & effect = spell.getLevelInfo(0).adventureEffect;
	const std::string type = effect["type"].String();
	if(type == "summonBoat")
		return TravelSpell::SUMMON_BOAT;
	if(type == "dimensionDoor")
		return TravelSpell::DIMENSION_DOOR;
	if(type == "townPortal")
		return TravelSpell::TOWN_PORTAL;
	for(const auto & [name, bonus] : effect["bonuses"].Struct())
	{
		if(bonus["type"].String() == "FLYING_MOVEMENT")
			return TravelSpell::FLY;
		if(bonus["type"].String() == "WATER_WALKING")
			return TravelSpell::WATER_WALK;
	}
	return TravelSpell::NONE;
}

const CGameState & AiState::game() const
{
	const IGameInfoCallback & info = *cb;
	return info.gameState();
}

const PlayerState & AiState::self() const
{
	return *cb->getPlayerState(player);
}

int AiState::difficulty() const
{
	return std::clamp<int>(cb->getStartInfo()->difficulty, 0, 4);
}

bool AiState::alliedWithHuman() const
{
	for(const auto & [color, settings] : cb->getStartInfo()->playerInfos)
		if(settings.isControlledByHuman() && cb->getPlayerRelations(player, color) != PlayerRelations::ENEMIES)
			return true;
	return false;
}

std::vector<const CGHeroInstance *> AiState::myHeroes() const
{
	return self().getHeroes();
}

std::vector<const CGTownInstance *> AiState::myTowns() const
{
	return self().getTowns();
}

bool guardsObjective(const AiState & state, const CGHeroInstance & hero, const CGTownInstance & town)
{
	if(state.difficulty() == 0 || state.myHeroes().size() < 2 || (state.threats.count(town.id) && state.threats.at(town.id) > 0))
		return false;

	bool named = false;
	for(const auto & event : state.cb->getMapHeader()->triggeredEvents)
		if(event.effect.type == EventEffect::VICTORY)
			event.trigger.test([&](const EventCondition & condition)
			{
				if(condition.condition == EventCondition::CONTROL && (condition.objectID == town.id || condition.position == town.anchorPos()))
					named = true;
				return false;
			});
	if(!named)
		return false;

	const int skill = Values::skillSum(hero);
	const CGHeroInstance * strongest = nullptr;
	for(const auto * other : state.myHeroes())
		if(!strongest || Values::skillSum(*other) >= Values::skillSum(*strongest))
			strongest = other;
	const CGHeroInstance * guard = town.getGarrisonHero();
	return strongest != &hero && (!guard || guard == &hero || Values::skillSum(*guard) < skill);
}

bool AiState::owns(ObjectInstanceID hero) const
{
	const auto heroes = myHeroes();
	return std::any_of(heroes.begin(), heroes.end(), [hero](const CGHeroInstance * present) { return present->id == hero; });
}

HeroMemory & AiState::memory(const CGHeroInstance * hero)
{
	return heroes[hero->id];
}

long long Values::worth(const CCreatureSet & set)
{
	long long result = 0;
	for(const auto & [slot, stack] : set.Slots())
		result += static_cast<long long>(stack->getCreature()->getAIValue()) * stack->getCount();
	return result;
}

ArmyCreature Values::creature(const CreatureID & id, int count)
{
	const auto * type = id.toEntity(LIBRARY);
	const auto * data = id.toCreature();
	ArmyCreature result;
	result.id = id.getNum();
	result.count = count;
	result.aiValue = type->getAIValue();
	result.faction = data->getFactionID().getNum();
	result.speed = static_cast<int>(data->getMovementRange());
	result.shooter = data->hasBonusOfType(BonusType::SHOOTER);
	result.undead = data->hasBonusOfType(BonusType::UNDEAD);
	result.feelsMorale = !result.undead && !data->hasBonusOfType(BonusType::NON_LIVING) && !data->hasBonusOfType(BonusType::NO_MORALE);
	result.necropolis = data->getFactionID() == FactionID::NECROPOLIS;
	return result;
}

ArmySlots Values::army(const CCreatureSet & set) const
{
	ArmySlots result;
	for(const auto & [slot, stack] : set.Slots())
		if(slot.getNum() >= 0 && slot.getNum() < 7)
			result[slot.getNum()] = creature(stack->getCreatureID(), stack->getCount());
	return result;
}

ArmyContext Values::armyContext(const CGHeroInstance * hero, bool hasNeighbour) const
{
	ArmyContext result;
	result.hasNeighbour = hasNeighbour;
	if(hero)
		result.heroMorale = std::clamp(hero->valOfBonuses(BonusType::MORALE), -3, 3);
	for(const int points : state.cb->getSettings().getVector(EGameSettings::HEROES_MOVEMENT_POINTS_LAND))
		result.landMovement.push_back(points);
	return result;
}

int Values::addValue(const CGHeroInstance & hero, const CreatureID & id, int count, bool hasNeighbour) const
{
	return classicai::addValue(army(hero), creature(id, count), armyContext(&hero, hasNeighbour), false).value;
}

double Values::aggression(const CGHeroInstance & hero)
{
	HeroMemory & memory = state.memory(&hero);
	if(memory.aggression <= 0)
		memory.aggression = hero.getHeroClass()->aggression * state.random->range(75, 100) / state.random->range(100, 125);
	return memory.aggression;
}

int Values::skillSum(const CGHeroInstance & hero)
{
	int result = 0;
	for(const auto skill : {PrimarySkill::ATTACK, PrimarySkill::DEFENSE, PrimarySkill::SPELL_POWER, PrimarySkill::KNOWLEDGE})
		result += hero.getPrimSkillLevel(skill);
	return result;
}

double Values::experienceRate(const CGHeroInstance & hero, long long armyWorth) const
{
	const auto step = LIBRARY->heroh->reqExp(hero.level + 1) - LIBRARY->heroh->reqExp(hero.level);
	if(step <= 0)
		return 0;
	return static_cast<double>(LEVEL_BASE + armyWorth) / (static_cast<double>(SKILL_SCALE) * static_cast<double>(step));
}

int Values::resource(const GameResID & id, int amount) const
{
	const int r = id.getNum();
	if(r < 0 || r >= 7)
		return 0;
	return static_cast<int>(std::clamp(amount * state.prices.price[r], -2.0e9, 2.0e9));
}

int Values::resourceValue(const ResourceSet & set) const
{
	Resources amount{};
	for(int r = 0; r < 7; ++r)
		amount[r] = set[GameResID(r)];
	return classicai::resourceValue(amount, state.prices);
}

int Values::goldValue(int gold) const
{
	return resource(GameResID(GOLD), gold);
}

// ---- battles ----------------------------------------------------------------------------------

int Values::battleValue(const CGHeroInstance & hero, quickbattle::Battle battle, const CCreatureSet & enemy, PlayerColor enemyOwner,
	const CGHeroInstance * opposingHero, const CGTownInstance * town, long long objectives)
{
	const bool humanInvolved = [&]()
	{
		if(!enemyOwner.isValidPlayer())
			return false;
		const auto * other = state.game().getPlayerState(enemyOwner);
		return other && other->isHuman();
	}();

	double own = aggression(hero);
	bool mustDefeat = false;
	for(const auto & event : state.cb->getMapHeader()->triggeredEvents)
	{
		event.trigger.test([&](const EventCondition & condition)
		{
			if(condition.condition == EventCondition::DESTROY && condition.objectID == hero.id && event.effect.type == EventEffect::VICTORY)
				own *= 0.5;
			if(opposingHero && condition.condition == EventCondition::DESTROY && condition.objectID == opposingHero->id)
				mustDefeat = true;
			return false;
		});
	}

	static constexpr std::array<double, 5> HUMAN_ENEMY = {0.5, 0.5, 1.0, 1.25, 1.25};
	battle.sides[quickbattle::ATTACKER].modifier = own;
	battle.sides[quickbattle::DEFENDER].modifier = humanInvolved ? HUMAN_ENEMY.at(state.difficulty()) : 1.25;

	quickbattle::ValueInput input;
	const long long ownWorth = worth(hero);
	input.experienceRate = experienceRate(hero, ownWorth);
	input.learningFactor = static_cast<double>(hero.calculateXp(1000)) / 1000.0;
	input.objectives = objectives + (mustDefeat ? 5000000 : 0);
	if((opposingHero || town) && enemyOwner.isValidPlayer())
	{
		static constexpr std::array<double, 5> AGAINST_COMPUTERS = {1.0, 0.5, 0.25, 0, -0.25};
		static constexpr std::array<double, 5> AGAINST_HUMANS = {-0.4, 0.5, 0.75, 1.0, 1.25};
		input.hostility = (humanInvolved ? AGAINST_HUMANS : AGAINST_COMPUTERS).at(state.difficulty());
	}

	const int necromancy = hero.valOfBonuses(BonusType::UNDEAD_RAISE_PERCENTAGE);
	if(necromancy > 0)
	{
		input.raised = [necromancy](const quickbattle::Side & fallen)
		{
			const auto skeleton = CreatureID(CreatureID::SKELETON).toEntity(LIBRARY);
			const int raisedHealth = std::max<int>(1, skeleton->getBaseHitPoints());
			long long total = 0;
			for(const auto & stack : fallen.stacks)
			{
				const long long raised = std::min<long long>(stack.count,
					static_cast<long long>(std::min(stack.hitPoints, raisedHealth) * static_cast<double>(stack.count) * (necromancy / 100.0 + 0.02) / raisedHealth));
				total += raised;
			}
			return total * skeleton->getAIValue();
		};
	}
	return quickbattle::battleValue(battle, input);
}

int Values::battleValue(const CGHeroInstance & hero, const CGHeroInstance * opposingHero, const CCreatureSet & enemy,
	PlayerColor enemyOwner, const CGTownInstance * town, long long objectives)
{
	if(enemy.stacksCount() == 0)
		return 0;
	const auto * armed = dynamic_cast<const CArmedInstance *>(&enemy);
	if(!armed)
		return 0;
	quickbattle::Battle battle = quickbattle::fromGame(hero, &hero, *armed, opposingHero, town);
	return battleValue(hero, std::move(battle), enemy, enemyOwner, opposingHero, town, objectives);
}

int Values::monsterValue(const CGHeroInstance & hero, const CreatureID & id, int count)
{
	const auto * data = id.toCreature();
	quickbattle::Battle battle = quickbattle::fromGame(hero, &hero, hero, nullptr, nullptr);
	quickbattle::Side & enemy = battle.sides[quickbattle::DEFENDER];
	enemy = quickbattle::Side{};

	const long long total = static_cast<long long>(data->getAIValue()) * count;
	const double q = total > 0 ? static_cast<double>(worth(hero)) / static_cast<double>(total) : 2.0;
	int stacks = q < 0.5 ? 7 : q < 0.67 ? 6 : q < 1 ? 5 : q < 1.5 ? 4 : q < 2 ? 3 : 2;
	const int roll = state.random->range(1, 100);
	if(roll <= 20)
		--stacks;
	else if(roll >= 80)
		stacks = std::min(7, stacks + 1);
	stacks = std::max(1, std::min(stacks, count));

	int remaining = count;
	// the estimate spreads wandering creatures over all seven slots
	for(int slot = 0; slot < 7 && remaining > 0; ++slot)
	{
		const int size = remaining / (7 - slot);
		if(size <= 0)
			continue;
		remaining -= size;
		quickbattle::Stack s;
		s.slot = slot;
		s.creature = slot;
		s.count = size;
		s.originalCount = size;
		s.hitPoints = std::max(1, data->getBaseHitPoints());
		s.fightRating = data->getFightValue();
		s.aiValue = data->getAIValue();
		s.speed = static_cast<int>(data->getMovementRange());
		s.shooter = data->hasBonusOfType(BonusType::SHOOTER);
		s.noMeleePenalty = data->hasBonusOfType(BonusType::NO_MELEE_PENALTY);
		s.doubleShot = data->hasBonusOfType(BonusType::ADDITIONAL_ATTACK);
		s.flyer = data->hasBonusOfType(BonusType::FLYING);
		enemy.stacks.push_back(s);
	}
	for(auto & spell : battle.sides[quickbattle::ATTACKER].hero.spells)
	{
		// wandering creatures have no special protections the model would have to look up
		spell.work = nullptr;
		spell.damageFactor = nullptr;
	}
	return battleValue(hero, std::move(battle), hero, PlayerColor::NEUTRAL, nullptr, nullptr, 0);
}

// ---- spells -----------------------------------------------------------------------------------

int Values::plainSpellWorth(const CGHeroInstance & hero, const CSpell & spell, int power, int duration, int mana) const
{
	if(!hero.hasSpellbook() || hero.hasBonusOfType(BonusType::BLOCK_ALL_MAGIC))
		return 0;

	const int mastery = std::clamp<int>(hero.getSpellSchoolLevel(&spell), 0, 3);
	const int cost = hero.getSpellCost(&spell);

	SpellWorthInput input;
	input.spellClass = spellClass(spell.getId());
	input.mass = massAt(spell.getId(), mastery);
	input.aiValue = spell.getLevelInfo(mastery).aiValue;
	input.mastery = mastery;
	input.power = power;
	input.duration = duration;
	input.casts = cost > 0 ? mana / cost : 1000;
	input.army = static_cast<int>(std::min<long long>(worth(hero), 100000000));
	// Sorcery, specialties and orbs as the game applies them
	input.damageFactor = static_cast<double>(hero.getSpellBonus(&spell, 1000, nullptr)) / 1000;

	// how much of the spell reaches each stack
	const auto reaches = [&hero, &spell](const SlotID & slot)
	{
		return quickbattle::spellShare(*hero.Slots().at(slot), spell);
	};

	// by value, an immune stack still takes up its place
	std::vector<std::pair<int, double>> ranked;
	for(const auto & [slot, stack] : hero.Slots())
		ranked.emplace_back(static_cast<int>(std::min<long long>(static_cast<long long>(stack->getCreature()->getAIValue()) * stack->getCount(), 100000000)), reaches(slot));
	std::sort(ranked.begin(), ranked.end(), [](const auto & a, const auto & b) { return a.first > b.first; });
	std::vector<int> stacks;
	for(const auto & [value, share] : ranked)
		stacks.push_back(share > 0 ? value : 0);

	if(input.spellClass == SpellClass::MASS_DAMAGE)
	{
		// only the part of the army the spell spares counts
		long long spared = 0;
		for(const auto & [slot, stack] : hero.Slots())
			spared += static_cast<long long>(static_cast<double>(stack->getCreature()->getAIValue()) * stack->getCount() * (1 - reaches(slot)));
		if(spared == 0)
			return 0;
		const int whole = input.army;
		input.army = static_cast<int>(spared);
		input.spellClass = SpellClass::DAMAGE;
		return static_cast<int>(std::max<long long>(0, spared - whole + classicai::plainSpellWorth(input, nullptr, 0)));
	}
	return classicai::plainSpellWorth(input, stacks.data(), static_cast<int>(stacks.size()));
}

int Values::bestSpell(const CGHeroInstance & hero, int power, int duration, int mana) const
{
	if(power <= 0)
		return 0;
	const bool recanter = hero.hasBonusOfType(BonusType::BLOCK_MAGIC_ABOVE);
	int result = 0;
	for(const SpellID & id : hero.getSpellsInSpellbook())
	{
		const CSpell * spell = id.toSpell();
		if(recanter && spell->getLevel() > 2)
			continue;
		result = std::max(result, plainSpellWorth(hero, *spell, power, duration, mana));
	}
	return result;
}

int Values::spellWorth(const CGHeroInstance & hero, const CSpell & spell) const
{
	const int power = hero.getPrimSkillLevel(PrimarySkill::SPELL_POWER);
	if(!hero.hasSpellbook() || power <= 0 || hero.hasBonusOfType(BonusType::BLOCK_ALL_MAGIC))
		return 0;

	const int value = plainSpellWorth(hero, spell, power, power, hero.manaLimit());
	const SpellClass wanted = spellClass(spell.getId());
	if(!isDamageClass(wanted))
		return value;

	int best = 0;
	for(const SpellID & id : hero.getSpellsInSpellbook())
		if(spellClass(id) == wanted)
			best = std::max(best, plainSpellWorth(hero, *id.toSpell(), power, power, hero.manaLimit()));
	return value > best ? value - best : 1;
}

int Values::learningValue(const CGHeroInstance & hero, const SpellID & id) const
{
	if(!id.hasValue() || !hero.hasSpellbook() || hero.spellbookContainsSpell(id))
		return 0;
	const CSpell * spell = id.toSpell();
	if(spell->getLevel() > hero.getSecSkillLevel(SecondarySkill::WISDOM) + 2)
		return 0;
	return spellWorth(hero, *spell);
}

// ---- hero values ------------------------------------------------------------------------------

void Values::refresh(const CGHeroInstance & hero)
{
	HeroMemory & memory = state.memory(&hero);
	memory.experienceRate = experienceRate(hero, worth(hero));

	const int power = hero.getPrimSkillLevel(PrimarySkill::SPELL_POWER);
	const int mana = hero.manaLimit();
	const int base = bestSpell(hero, power, power, mana);
	memory.powerValue = std::max(10, bestSpell(hero, power + 1, power + 1, mana) - base);
	memory.knowledgeValue = std::max(10, (bestSpell(hero, power, power, mana + 30) - base) / 3);
}

int Values::experience(const CGHeroInstance & hero, long long amount)
{
	return static_cast<int>(std::clamp(static_cast<double>(amount) * state.memory(&hero).experienceRate, -2.0e9, 2.0e9));
}

int Values::levelValue(const CGHeroInstance & hero)
{
	return experience(hero, LIBRARY->heroh->reqExp(hero.level + 1) - LIBRARY->heroh->reqExp(hero.level));
}

namespace
{
bool allUndead(const CGHeroInstance & hero)
{
	return std::all_of(hero.Slots().begin(), hero.Slots().end(), [](const auto & entry)
	{
		return entry.second->hasBonusOfType(BonusType::UNDEAD);
	});
}
}

int Values::moraleValue(const CGHeroInstance & hero, int change) const
{
	if(allUndead(hero))
		return 0;
	const int current = std::clamp(hero.valOfBonuses(BonusType::MORALE), -3, 3);
	const long long scaled = worth(hero) * (skillSum(hero) + SKILL_SCALE) / SKILL_SCALE;
	return static_cast<int>(moraleGain(current, change) * static_cast<double>(scaled));
}

int Values::luckValue(const CGHeroInstance & hero, int change) const
{
	int current = std::clamp(hero.valOfBonuses(BonusType::LUCK), -3, 3);
	// the original replaces the current luck by the remaining room
	if(current + change > 3)
		current = 3 - current;
	const long long scaled = worth(hero) * (skillSum(hero) + SKILL_SCALE) / SKILL_SCALE;
	return static_cast<int>(luckGain(current, change) * static_cast<double>(scaled));
}

int Values::manaValue(const CGHeroInstance & hero, int mana) const
{
	if(hero.mana >= mana)
		return 0;
	const int power = hero.getPrimSkillLevel(PrimarySkill::SPELL_POWER);
	return bestSpell(hero, power, power, mana) - bestSpell(hero, power, power, hero.mana);
}

int Values::horsesValue(const CGHeroInstance & hero) const
{
	// the original counts stacks, not creatures
	int result = 0;
	for(const auto & [slot, stack] : hero.Slots())
	{
		const auto * creature = stack->getCreature();
		if(creature->getJsonKey() != "core:cavalier" || creature->upgrades.empty())
			continue;
		const auto * champion = creature->upgrades.begin()->toEntity(LIBRARY);
		int gain = champion->getAIValue() - creature->getAIValue();
		for(const auto & [other, present] : hero.Slots())
			if(present->getCreatureID() == *creature->upgrades.begin())
				gain = gain * 6 / 5;
		result += gain;
	}
	return result;
}

// ---- skills -----------------------------------------------------------------------------------

void Values::computeShares() const
{
	if(roughShare[3] >= 0)
		return;
	const auto size = state.cb->getMapSize();
	long long passable = 0;
	long long water = 0;
	std::array<long long, 3> rough = {0, 0, 0};
	const auto & game = state.game();
	for(int z = 0; z < size.z; ++z)
		for(int y = 0; y < size.y; ++y)
			for(int x = 0; x < size.x; ++x)
			{
				const TerrainTile * tile = game.getTile(int3(x, y, z));
				if(!tile || tile->getTerrain()->isRock() || !tile->entrableTerrain())
					continue;
				++passable;
				if(tile->isWater())
				{
					++water;
					continue;
				}
				for(int level = 0; level < 3; ++level)
					if(tile->getTerrain()->moveCost - 25 * level > 100)
						++rough[level];
			}
	for(int level = 0; level < 3; ++level)
		roughShare[level] = passable > 0 ? static_cast<double>(rough[level]) / static_cast<double>(passable) : 0;
	roughShare[3] = passable > 0 ? static_cast<double>(water) / static_cast<double>(passable) : 0;
}

SkillHero Values::skillHero(const CGHeroInstance & hero) const
{
	computeShares();
	SkillHero result;
	result.owned = hero.getOwner().isValidPlayer();
	result.army = worth(hero);
	for(const auto & [slot, stack] : hero.Slots())
		if(stack->hasBonusOfType(BonusType::SHOOTER))
			result.shooters += static_cast<long long>(stack->getCreature()->getAIValue()) * stack->getCount();
	result.power = hero.getPrimSkillLevel(PrimarySkill::SPELL_POWER);
	result.knowledge = hero.getPrimSkillLevel(PrimarySkill::KNOWLEDGE);
	result.attack = hero.getPrimSkillLevel(PrimarySkill::ATTACK);
	const auto it = state.heroes.find(hero.id);
	result.spellPointValue = it == state.heroes.end() ? 10 : it->second.powerValue;
	result.knowledgeValue = it == state.heroes.end() ? 10 : it->second.knowledgeValue;
	result.hasBallista = hero.getArt(ArtifactPosition::MACH1) != nullptr;
	result.hasTent = hero.getArt(ArtifactPosition::MACH3) != nullptr;
	result.goldFactor = state.prices.price[GOLD];
	result.roughShare = {roughShare[0], roughShare[1], roughShare[2]};
	result.waterShare = roughShare[3];

	for(const auto & [skill, level] : hero.secSkills)
		if(skill.getNum() >= 0 && skill.getNum() < SKILL_COUNT)
			result.level[skill.getNum()] = level;
	for(int i = 0; i < SKILL_COUNT; ++i)
	{
		const auto & chances = hero.getHeroClass()->secSkillProbability;
		const auto chance = chances.find(SecondarySkill(i));
		result.learnable[i] = chance != chances.end() && chance->second > 0;
	}

	// a school of magic is worth the gain of the best spell
	const int power = result.power;
	const int mana = hero.manaLimit();
	static constexpr std::array<int, 4> SCHOOLS = {1, 0, 2, 3}; // fire, air, water, earth as SpellSchool numbers
	for(int school = 0; school < 4; ++school)
	{
		const SpellSchool id(SCHOOLS[school]);
		const int level = result.level[static_cast<int>(Skill::FIRE_MAGIC) + school];
		long long before = 0;
		long long after = 0;
		for(const SpellID & spell : hero.getSpellsInSpellbook())
		{
			const CSpell * definition = spell.toSpell();
			const int worthNow = plainSpellWorth(hero, *definition, power, power, mana);
			before = std::max<long long>(before, worthNow);
			long long better = worthNow;
			if(definition->schools.count(id))
			{
				const int current = std::clamp<int>(hero.getSpellSchoolLevel(definition), 0, 3);
				const int target = level == 0 ? 3 : std::min(3, current + 1);
				const int oldValue = definition->getLevelInfo(current).aiValue;
				if(oldValue > 0)
					better = static_cast<long long>(worthNow) * definition->getLevelInfo(target).aiValue / oldValue;
			}
			after = std::max(after, better);
		}
		result.schoolGain[school] = after - before;
	}
	return result;
}

int Values::secondarySkillValue(const CGHeroInstance & hero, const SecondarySkill & skill) const
{
	if(skill.getNum() < 0 || skill.getNum() >= SKILL_COUNT)
		return 0;
	return skillValue(static_cast<Skill>(skill.getNum()), skillHero(hero));
}

// ---- artifacts --------------------------------------------------------------------------------

int Values::artifactValue(const CGHeroInstance & hero, const CArtifact & artifact) const
{
	return equipValue(artifact, hero, state.self());
}

int Values::relicValue(const CArtifact & artifact) const
{
	return relicWorth(artifact, state.self());
}

long long Values::freshWorth(const CGHeroInstance & hero) const
{
	const double strength = std::sqrt((1 + 0.05 * hero.getPrimSkillLevel(PrimarySkill::ATTACK)) * (1 + 0.05 * hero.getPrimSkillLevel(PrimarySkill::DEFENSE)));
	double army = 0;
	for(const auto & [slot, stack] : hero.Slots())
		army += static_cast<double>(stack->getCreature()->getAIValue()) * stack->getCount()
			* (1 + moraleGain(0, std::clamp(stack->moraleVal(), -3, 3)))
			* (1 + luckGain(0, std::clamp(stack->luckVal(), -3, 3))) * strength;

	long long result = static_cast<long long>(army);
	const int power = hero.getPrimSkillLevel(PrimarySkill::SPELL_POWER);
	int best = 0;
	int special = 0;
	for(const SpellID & id : hero.getSpellsInSpellbook())
	{
		const int value = plainSpellWorth(hero, *id.toSpell(), power, power, hero.manaLimit());
		if(spellClass(id) == SpellClass::SPECIAL)
			special = std::max(special, value);
		else
			best = std::max(best, value);
	}
	result += best + special;
	for(const auto & [position, slot] : hero.artifactsWorn)
		if(!slot.locked && slot.getArt())
			result += artifactWorth(*slot.getArt()->getType(), hero, state.self(), true, true);
	return result;
}

}
