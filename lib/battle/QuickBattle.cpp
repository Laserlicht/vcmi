/*
 * QuickBattle.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "QuickBattle.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace quickbattle
{

namespace
{
constexpr int ROUNDS = 3;
constexpr int BANDS = 4;
constexpr int FIELD_WIDTH = 14;
constexpr int CHAIN_JUMPS = 3;
constexpr int DURATION_CAP = 5;
constexpr int AI_VALUE_SCALE = 100;
constexpr float HERO_SKILL_WEIGHT = 0.05f;

int truncate(double value)
{
	return static_cast<int>(std::clamp(value, -2.0e9, 2.0e9));
}

bool canCast(const Side & side)
{
	return !side.hero.spells.empty();
}

int minimumBand(const Side & side, bool & shootingPenalty)
{
	shootingPenalty = false;
	int band = 0;
	switch(side.walls)
	{
	case Walls::NONE: return 0;
	case Walls::FORT: band = 4; break;
	case Walls::CITADEL: band = 5; break;
	case Walls::CASTLE: band = 6; break;
	}
	if(side.hero.knowsEarthquake)
		return 0;
	shootingPenalty = true;
	return std::min(std::max(2, band - side.hero.ballistics), 4);
}

int speedBand(const Stack & stack, int tactics, int minBand)
{
	if(stack.shooter)
		return 0;
	const int speed = std::max(1, stack.speed);
	int band = std::min((FIELD_WIDTH - 2 * tactics + speed) / speed, BANDS);
	if(minBand > band && !stack.flyer)
		band = minBand;
	return band;
}

bool charges(const Stack & stack, int limitBand)
{
	return stack.total > 0 && !stack.shooter && stack.band <= limitBand;
}

int attack(const Side & side, int limitBand, bool shootersPinned)
{
	int result = 0;
	for(const Stack & s : side.stacks)
	{
		if(s.band > limitBand || s.total <= 0)
			continue;
		const float rate = s.band == 0 && !shootersPinned ? s.rangedRate : s.meleeRate;
		result = truncate(result + static_cast<float>(s.count) * s.value * rate);
	}
	return result;
}

int finalValue(const Side & side)
{
	int result = 0;
	for(const Stack & s : side.stacks)
		result = truncate(result + static_cast<float>(s.total) * s.finalRate);
	return result;
}

int absorbHits(Stack & stack, int hits)
{
	hits = std::min(hits, stack.total);
	stack.total -= hits;
	stack.count = (stack.total + stack.value - 1) / stack.value;
	return hits;
}

int spread(Side & side, int damage, int lowBand, int highBand)
{
	long long sum = 0;
	for(const Stack & s : side.stacks)
		if(s.band >= lowBand && s.band <= highBand)
			sum += s.total;

	for(Stack & s : side.stacks)
	{
		if(damage <= 0 || sum <= 0)
			break;
		if(s.band < lowBand || s.band > highBand || s.total <= 0)
			continue;
		const int share = static_cast<int>(static_cast<long long>(damage) * s.total / sum);
		sum -= s.total;
		damage -= absorbHits(s, share);
	}
	return damage;
}

void inflict(Side & side, int damage, int screen)
{
	side.total -= damage;
	if(side.total <= 0)
	{
		for(Stack & s : side.stacks)
		{
			s.total = 0;
			s.count = 0;
		}
		return;
	}
	if(screen > 0)
		damage = spread(side, damage, 1, screen);
	if(damage != 0)
		spread(side, damage, 0, BANDS);
}

void exchangeShots(Battle & battle)
{
	const int fromAttacker = attack(battle.sides[ATTACKER], 0, false);
	const int fromDefender = attack(battle.sides[DEFENDER], 0, false);
	inflict(battle.sides[DEFENDER], fromAttacker, 0);
	inflict(battle.sides[ATTACKER], fromDefender, 0);
}

/// One side charges, the other one is pinned
void oneSidedCharge(Battle & battle, int charger, int round)
{
	const int fromCharger = attack(battle.sides[charger], round, false);
	const int fromOther = attack(battle.sides[1 - charger], BANDS, true);
	inflict(battle.sides[charger], fromOther, round);
	inflict(battle.sides[1 - charger], fromCharger, 0);
}

void fullMelee(Battle & battle)
{
	const int fromAttacker = attack(battle.sides[ATTACKER], BANDS, true);
	const int fromDefender = attack(battle.sides[DEFENDER], BANDS, true);
	inflict(battle.sides[DEFENDER], fromAttacker, 0);
	inflict(battle.sides[ATTACKER], fromDefender, 0);
}

/// The stronger side destroys the other one; `favoured` wins a tie
void finalMelee(Battle & battle, int favoured)
{
	const int x = finalValue(battle.sides[favoured]);
	const int y = finalValue(battle.sides[1 - favoured]);
	if(x == 0 || y == 0)
		return;

	const int winner = x >= y ? favoured : 1 - favoured;
	const int winnerValue = std::max(x, y);
	const int loserValue = std::min(x, y);
	Side & loser = battle.sides[1 - winner];
	loser.total = 0;
	for(Stack & s : loser.stacks)
	{
		s.total = 0;
		s.count = 0;
	}
	inflict(battle.sides[winner], truncate(loserValue * (static_cast<double>(loserValue) / winnerValue + 0.05)), 0);
}

// ---- spells -----------------------------------------------------------------------------------

struct Cast
{
	int value = 0;
	const Spell * spell = nullptr;
	int target = -1;
	bool targetEnemy = false;
};

int spellDamage(const Spell & spell, const Stack & stack, int base, int side)
{
	if(stack.total == 0)
		return 0;
	int damage = truncate(base * (spell.work ? spell.work(side, stack.creature) : 1.0));
	if(spell.damageFactor)
		damage = truncate(damage * spell.damageFactor(stack.creature));
	damage = truncate(damage * spell.heroDamageFactor);
	if(damage == 0)
		return 0;
	return std::min(truncate(damage * stack.perHit), stack.total);
}

/// Stacks a damage spell aimed at the stack would hit, with the damage of each
std::vector<std::pair<int, int>> damageTargets(const Spell & spell, const Side & enemy, int first)
{
	std::vector<std::pair<int, int>> result = {{first, spellDamage(spell, enemy.stacks[first], spell.base, 1)}};
	const auto taken = [&](int i)
	{
		return std::any_of(result.begin(), result.end(), [i](const auto & entry) { return entry.first == i; });
	};

	if(spell.kind == SpellKind::CHAIN)
	{
		int base = spell.base;
		int current = first;
		for(int jump = 0; jump < CHAIN_JUMPS; ++jump)
		{
			base /= 2;
			int next = -1;
			for(int i = current - 1; i >= 0 && next < 0; --i)
				if(!taken(i) && spellDamage(spell, enemy.stacks[i], base, 1) > 0)
					next = i;
			for(int i = current + 1; i < static_cast<int>(enemy.stacks.size()) && next < 0; ++i)
				if(!taken(i) && spellDamage(spell, enemy.stacks[i], base, 1) > 0)
					next = i;
			if(next < 0)
				break;
			result.emplace_back(next, spellDamage(spell, enemy.stacks[next], base, 1));
			current = next;
		}
	}
	else if(spell.kind == SpellKind::AREA)
	{
		int remaining = spell.extraTargets;
		for(int i = 0; i < static_cast<int>(enemy.stacks.size()) && remaining > 0; ++i)
		{
			if(taken(i) || std::abs(enemy.stacks[i].slot - enemy.stacks[first].slot) != 1)
				continue;
			const int damage = spellDamage(spell, enemy.stacks[i], spell.base, 1);
			if(damage <= 0)
				continue;
			result.emplace_back(i, damage);
			--remaining;
		}
	}
	return result;
}

int enchantmentValue(const Spell & spell, const Stack & stack, int side)
{
	const double work = spell.work ? spell.work(side, stack.creature) : 1.0;
	return truncate(static_cast<double>(stack.total) * spell.aiValue * std::min(spell.duration, DURATION_CAP) * work / (AI_VALUE_SCALE * DURATION_CAP));
}

int bestStack(const Side & side, const std::function<int(const Stack &)> & value, int & best)
{
	int target = -1;
	best = 0;
	for(int i = static_cast<int>(side.stacks.size()) - 1; i >= 0; --i)
	{
		const int candidate = value(side.stacks[i]);
		if(candidate > best)
		{
			best = candidate;
			target = i;
		}
	}
	return target;
}

int sum(const Side & side, const std::function<int(const Stack &)> & value)
{
	long long result = 0;
	for(const Stack & s : side.stacks)
		result += value(s);
	return truncate(static_cast<double>(result));
}

Cast valueSpell(const Spell & spell, const Battle & battle, int caster, int round)
{
	const Side & own = battle.sides[caster];
	const Side & enemy = battle.sides[1 - caster];
	Cast result;
	result.spell = &spell;

	if((spell.firstRoundOnly && round != 1) || (spell.needsEnemyCaster && !canCast(enemy)))
		return result;

	switch(spell.kind)
	{
	case SpellKind::UNUSED:
		break;
	case SpellKind::DAMAGE:
	case SpellKind::CHAIN:
	case SpellKind::AREA:
	{
		int best = 0;
		result.target = bestStack(enemy, [&](const Stack & s) { return spellDamage(spell, s, spell.base, 1); }, best);
		result.targetEnemy = true;
		if(result.target >= 0)
			for(const auto & [index, damage] : damageTargets(spell, enemy, result.target))
				result.value += damage;
		break;
	}
	case SpellKind::MASS_DAMAGE:
	{
		const int enemySum = sum(enemy, [&](const Stack & s) { return spellDamage(spell, s, spell.base, 1); });
		const int ownSum = sum(own, [&](const Stack & s) { return spellDamage(spell, s, spell.base, 0); });
		if(ownSum < own.total && ownSum < enemySum)
			result.value = enemySum - ownSum;
		break;
	}
	case SpellKind::ENCHANTMENT:
	{
		const int side = spell.alignment > 0 ? 0 : 1;
		const Side & affected = side == 0 ? own : enemy;
		result.targetEnemy = side == 1;
		const auto value = [&](const Stack & s) { return enchantmentValue(spell, s, side); };
		if(spell.mass)
			result.value = sum(affected, value);
		else
			result.target = bestStack(affected, value, result.value);
		break;
	}
	case SpellKind::DISPEL:
	{
		const auto ownValue = [&](const Stack & s) { return enchantmentValue(spell, s, 0); };
		const auto enemyValue = [&](const Stack & s) { return enchantmentValue(spell, s, 1); };
		if(spell.mastery >= 3)
		{
			result.value = sum(own, ownValue) + sum(enemy, enemyValue);
			break;
		}
		result.target = bestStack(own, ownValue, result.value);
		if(spell.mastery >= 2)
		{
			int enemyBest = 0;
			const int target = bestStack(enemy, enemyValue, enemyBest);
			if(enemyBest > result.value)
			{
				result.value = enemyBest;
				result.target = target;
				result.targetEnemy = true;
			}
		}
		break;
	}
	case SpellKind::RAISE:
	{
		result.target = bestStack(own, [&](const Stack & s)
		{
			if((spell.work && spell.work(0, s.creature) <= 0) || s.value <= 0)
				return 0;
			const int health = truncate((spell.base + spell.heroBonus) * s.perHit);
			return std::min(health / s.value, s.originalCount - s.count) * s.value;
		}, result.value);
		break;
	}
	}
	return result;
}

/// Damages one stack without the wipe-out step of a physical attack
void damageStack(Side & side, int index, int damage)
{
	side.total -= absorbHits(side.stacks[index], damage);
}

void enchant(Side & side, int index, int value, bool enemy)
{
	Stack & s = side.stacks[index];
	if(s.total <= 0 || value == 0)
		return;
	const int oldTotal = s.total;
	const float oldPerHit = s.perHit;
	const int change = static_cast<int>(static_cast<long long>(value) * s.value / oldTotal);
	s.total += enemy ? -value : value;
	s.value += enemy ? -change : change;
	s.total = std::max(0, s.total);
	s.value = std::max(1, s.value);
	s.count = (s.total + s.value - 1) / s.value;
	// the original divides by the old factor instead of the hit points, which roughly inverts it
	if(oldPerHit != 0 && oldTotal != 0)
		s.perHit = static_cast<float>(s.total) / (static_cast<float>(oldTotal) * oldPerHit);
}

void apply(const Cast & cast, Battle & battle, int caster)
{
	const Spell & spell = *cast.spell;
	Side & own = battle.sides[caster];
	Side & enemy = battle.sides[1 - caster];
	Side & targeted = cast.targetEnemy ? enemy : own;
	const int targetedSide = cast.targetEnemy ? 1 : 0;

	switch(spell.kind)
	{
	case SpellKind::UNUSED:
		break;
	case SpellKind::DAMAGE:
	case SpellKind::CHAIN:
	case SpellKind::AREA:
		for(const auto & [index, damage] : damageTargets(spell, enemy, cast.target))
			damageStack(enemy, index, damage);
		break;
	case SpellKind::MASS_DAMAGE:
		for(int side : {0, 1})
		{
			Side & hit = side == 0 ? own : enemy;
			// a stack also suffers what the one handled before it has lost
			int previous = 0;
			for(int i = static_cast<int>(hit.stacks.size()) - 1; i >= 0; --i)
			{
				const int damage = spellDamage(spell, hit.stacks[i], spell.base, side);
				const int before = hit.stacks[i].total;
				damageStack(hit, i, damage + previous);
				previous = before - hit.stacks[i].total;
			}
		}
		break;
	case SpellKind::ENCHANTMENT:
	case SpellKind::DISPEL:
		if(cast.target >= 0)
			enchant(targeted, cast.target, enchantmentValue(spell, targeted.stacks[cast.target], targetedSide), cast.targetEnemy);
		else
		{
			const bool dispel = spell.kind == SpellKind::DISPEL;
			const std::array<bool, 2> affected = {dispel || !cast.targetEnemy, dispel || cast.targetEnemy};
			for(int side : {0, 1})
			{
				if(!affected[side])
					continue;
				Side & hit = side == 0 ? own : enemy;
				for(int i = 0; i < static_cast<int>(hit.stacks.size()); ++i)
					if(const int value = enchantmentValue(spell, hit.stacks[i], side); value != 0)
						enchant(hit, i, value, side == 1);
			}
		}
		break;
	case SpellKind::RAISE:
	{
		Stack & s = own.stacks[cast.target];
		const int raised = cast.value / s.value;
		s.count += raised;
		s.total += cast.value;
		break;
	}
	}
}

int fastest(const Side & side)
{
	int result = -1;
	for(const Stack & s : side.stacks)
		if(s.total > 0)
			result = std::max(result, s.speed);
	return result;
}

void castSpell(Battle & battle, int caster, int round)
{
	Side & side = battle.sides[caster];
	if(side.total == 0 || side.hero.mana <= 0 || !canCast(side))
		return;

	Cast best;
	for(const Spell & spell : side.hero.spells)
	{
		if(spell.cost > side.hero.mana)
			continue;
		const Cast cast = valueSpell(spell, battle, caster, round);
		if(cast.value > best.value)
			best = cast;
	}
	if(best.value <= 0)
		return;

	side.hero.mana -= best.spell->cost;
	const Side & enemy = battle.sides[1 - caster];
	if(enemy.hero.present && std::any_of(enemy.stacks.begin(), enemy.stacks.end(), [](const Stack & s) { return s.familiar && s.total > 0; }))
		battle.sides[1 - caster].hero.mana += best.spell->cost / 5;
	apply(best, battle, caster);
}

void castSpells(Battle & battle, int round, int tieBreaker)
{
	const int attacker = fastest(battle.sides[ATTACKER]);
	const int defender = fastest(battle.sides[DEFENDER]);
	const int first = attacker > defender ? ATTACKER : defender > attacker ? DEFENDER : tieBreaker;
	castSpell(battle, first, round);
	castSpell(battle, 1 - first, round);
}

bool bothStanding(const Battle & battle)
{
	return battle.sides[ATTACKER].total > 0 && battle.sides[DEFENDER].total > 0;
}

/// Whether the side starts its charge in this round, by playing out every first melee round
bool choosesMelee(const Battle & battle, int side, int round)
{
	const Side & own = battle.sides[side];
	if(std::none_of(own.stacks.begin(), own.stacks.end(), [round](const Stack & s) { return charges(s, round); }))
		return false;

	int bestRound = 0;
	long long bestResult = 0;
	for(int first = ROUNDS + 1; first >= round; --first)
	{
		Battle trial = battle;
		for(int r = round; r <= ROUNDS && bothStanding(trial); ++r)
		{
			castSpells(trial, r, side);
			if(r < first)
				exchangeShots(trial);
			else
				oneSidedCharge(trial, side, r);
		}
		finalMelee(trial, 1 - side);
		const long long result = trial.sides[side].total != 0 ? trial.sides[side].total : -static_cast<long long>(trial.sides[1 - side].total);
		if(bestRound == 0 || result > bestResult)
		{
			bestRound = first;
			bestResult = result;
		}
	}
	return bestRound == round;
}

long long troopWorth(const Side & side)
{
	long long result = 0;
	for(const Stack & s : side.stacks)
		result += static_cast<long long>(s.count) * s.aiValue;
	return result;
}
}

void setUp(Battle & battle)
{
	for(int index : {ATTACKER, DEFENDER})
	{
		Side & side = battle.sides[index];
		const Hero & hero = side.hero;
		const Hero & opponent = battle.sides[1 - index].hero;

		const int tactics = std::max(0, (hero.present ? hero.tactics : 0) - (opponent.present ? opponent.tactics : 0));
		const int attackLead = hero.present ? std::max(0, hero.attack - (opponent.present ? opponent.defense : 0)) : 0;
		const int defenseLead = hero.present ? std::max(0, hero.defense - (opponent.present ? opponent.attack : 0)) : 0;
		const double factor = side.modifier * std::sqrt(1 + static_cast<double>(HERO_SKILL_WEIGHT) * attackLead)
			* std::sqrt(1 + static_cast<double>(HERO_SKILL_WEIGHT) * defenseLead);

		bool penalty = false;
		const int minBand = minimumBand(side, penalty);

		side.total = 0;
		for(Stack & s : side.stacks)
		{
			const int effective = s.hitPoints + s.bonusHitPoints;
			s.value = std::max(1, truncate(s.fightRating * factor * std::sqrt(static_cast<double>(effective) / s.hitPoints)));
			s.total = truncate(static_cast<double>(s.value) * s.count);
			s.perHit = static_cast<float>(s.value) / static_cast<float>(effective);
			s.band = speedBand(s, tactics, minBand);
			const bool pinned = s.shooter && !s.noMeleePenalty;
			s.meleeRate = pinned ? 0.1f : 0.2f;
			s.finalRate = pinned ? 0.7f : 1.0f;
			s.rangedRate = 0;
			if(s.shooter)
			{
				s.rangedRate = hero.present ? hero.archery / 5 : 0.2f;
				if(s.doubleShot)
					s.rangedRate *= 2;
				if(penalty && !s.ignoresWallPenalty)
					s.rangedRate /= 2;
			}
			side.total += s.total;
		}
		std::stable_sort(side.stacks.begin(), side.stacks.end(), [](const Stack & a, const Stack & b)
		{
			return a.value != b.value ? a.value < b.value : a.slot < b.slot;
		});
	}
}

void resolve(Battle & battle)
{
	for(int round = 1; round <= ROUNDS && bothStanding(battle); ++round)
	{
		const bool attackerCharges = choosesMelee(battle, ATTACKER, round);
		const bool defenderCharges = choosesMelee(battle, DEFENDER, round);
		castSpells(battle, round, ATTACKER);
		// if only the defender charges, the original still resolves a melee of both sides
		if(defenderCharges)
			fullMelee(battle);
		else if(attackerCharges)
			oneSidedCharge(battle, ATTACKER, round);
		else
			exchangeShots(battle);
	}
	finalMelee(battle, DEFENDER);
}

bool attackerWins(const Battle & battle)
{
	const Side & attacker = battle.sides[ATTACKER];
	return attacker.total > 0 && std::any_of(attacker.stacks.begin(), attacker.stacks.end(), [](const Stack & s) { return s.count > 0; });
}

int battleValue(Battle battle, const ValueInput & input)
{
	setUp(battle);
	const Battle before = battle;
	resolve(battle);
	if(!attackerWins(battle))
		return DEFEAT;

	const Side & enemy = before.sides[DEFENDER];
	long long health = 0;
	for(const Stack & s : enemy.stacks)
		health += static_cast<long long>(s.count) * s.hitPoints;

	const long long worthBefore = troopWorth(before.sides[ATTACKER]);
	const long long raised = input.raised ? input.raised(enemy) : 0;
	const long long lost = worthBefore - troopWorth(battle.sides[ATTACKER]) - raised;
	const long long experience = static_cast<long long>(input.learningFactor * static_cast<double>(health));
	const long long learned = truncate(static_cast<double>(experience) * input.experienceRate);

	long long net = learned - lost;
	if(net < 0 && 4 * lost < worthBefore)
		net = 0;
	return truncate(static_cast<double>(net) + static_cast<double>(troopWorth(enemy)) * input.hostility) + static_cast<int>(input.objectives);
}

// ---- army order -------------------------------------------------------------------------------

namespace
{
int freeSlots(const Army & army)
{
	return static_cast<int>(std::count_if(army.begin(), army.end(), [](const ArmyStack & s) { return s.creature < 0; }));
}

void move(Army & army, std::vector<ArmyOperation> & operations, ArmyOperation::Kind kind, int from, int to, int count)
{
	operations.push_back({kind, from, to, count});
	switch(kind)
	{
	case ArmyOperation::Kind::MERGE:
		army[to].count += army[from].count;
		army[from] = ArmyStack{};
		break;
	case ArmyOperation::Kind::SPLIT:
		army[to] = army[from];
		army[to].count = count;
		army[from].count -= count;
		break;
	case ArmyOperation::Kind::SWAP:
		std::swap(army[from], army[to]);
		break;
	}
}

/// Splits the stacks of one kind into pieces of about `limit` value
void cut(Army & army, std::vector<ArmyOperation> & operations, bool shooters, long long limit, int & free)
{
	// pieces placed in slots the scan has not reached yet may be cut again
	for(int slot = 0; slot < 7 && free > 0; ++slot)
	{
		if(army[slot].creature < 0 || army[slot].shooter != shooters || limit <= 0)
			continue;
		const long long parts = std::min({static_cast<long long>(army[slot].aiValue) * army[slot].count / limit,
			static_cast<long long>(free) + 1, static_cast<long long>(army[slot].count)});
		if(parts <= 1)
			continue;
		int m = static_cast<int>(parts);
		for(int to = 0; to < 7 && m > 1; ++to)
		{
			if(army[to].creature >= 0)
				continue;
			move(army, operations, ArmyOperation::Kind::SPLIT, slot, to, army[slot].count / m);
			--m;
		}
		free -= static_cast<int>(parts) - 1;
	}
}
}

std::vector<ArmyOperation> arrangeArmy(Army & army, const ArrangeInput & input)
{
	std::vector<ArmyOperation> operations;

	for(int i = 0; i < 7; ++i)
		for(int j = i + 1; j < 7; ++j)
			if(army[i].creature >= 0 && army[j].creature == army[i].creature)
				move(army, operations, ArmyOperation::Kind::MERGE, j, i, army[j].count);

	int free = freeSlots(army);
	if(free > 0)
	{
		const double ratio = input.enemyStrength / input.ownStrength;
		long long largest = 0;
		long long shooterCount = 0;
		long long shooterSum = 0;
		for(const ArmyStack & s : input.enemy)
		{
			if(s.creature < 0)
				continue;
			const long long weighted = static_cast<long long>(static_cast<double>(s.aiValue) * s.count * ratio);
			largest = std::max(largest, weighted);
			if(s.shooter)
			{
				++shooterCount;
				shooterSum += weighted;
			}
		}

		// the split limit is passed as a signed 16 bit number, so large limits wrap
		const auto wrapped = [](long long value) { return static_cast<long long>(static_cast<int16_t>(static_cast<uint16_t>(value))); };

		cut(army, operations, true, wrapped(5 * largest), free);
		if(shooterCount > 0 && free > 0)
		{
			long long ownShooters = 0;
			int walkers = 0;
			for(const ArmyStack & s : army)
			{
				if(s.creature < 0)
					continue;
				if(s.shooter)
					ownShooters += static_cast<long long>(s.aiValue) * s.count;
				else
					++walkers;
			}
			if(ownShooters < shooterSum)
			{
				const long long needed = (shooterCount - shooterCount * ownShooters / shooterSum + 1) / 2 - walkers;
				if(needed > 0)
				{
					free = static_cast<int>(std::min<long long>(free, needed));
					cut(army, operations, false, wrapped(largest), free);
				}
			}
		}
	}

	// shooters by descending speed into every other slot, the others ascending into the rest
	std::vector<std::pair<ArmyStack, int>> shooters;
	std::vector<std::pair<ArmyStack, int>> others;
	for(int i = 0; i < 7; ++i)
		if(army[i].creature >= 0)
			(army[i].shooter ? shooters : others).emplace_back(army[i], i);
	std::sort(shooters.begin(), shooters.end(), [](const auto & a, const auto & b)
	{
		return a.first.speed != b.first.speed ? a.first.speed > b.first.speed : a.second > b.second;
	});
	std::sort(others.begin(), others.end(), [](const auto & a, const auto & b)
	{
		return a.first.speed != b.first.speed ? a.first.speed < b.first.speed : a.second < b.second;
	});

	// where the stack that was in a slot is supposed to end up
	std::array<int, 7> target;
	target.fill(-1);
	std::array<bool, 7> taken{};
	static constexpr std::array<int, 7> SHOOTER_SLOTS = {0, 2, 4, 6, 1, 3, 5};
	for(size_t i = 0; i < shooters.size(); ++i)
	{
		target[shooters[i].second] = SHOOTER_SLOTS[i];
		taken[SHOOTER_SLOTS[i]] = true;
	}
	int next = 0;
	for(const auto & [stack, slot] : others)
	{
		while(taken[next])
			++next;
		target[slot] = next;
		taken[next] = true;
	}

	for(int i = 0; i < 7; ++i)
		while(target[i] >= 0 && target[i] != i)
		{
			const int to = target[i];
			move(army, operations, ArmyOperation::Kind::SWAP, i, to, 0);
			std::swap(target[i], target[to]);
		}
	return operations;
}

}
