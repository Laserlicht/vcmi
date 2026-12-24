/*
 * Spells.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "Spells.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace classicai
{

namespace
{
constexpr unsigned ALL_SCHOOLS = ~0U;

int truncated(double value)
{
	return static_cast<int>(std::clamp(value, -2.0e9, 2.0e9));
}
}

namespace
{
/// Weighs the losses of the enemy against the own ones
int areaValue(long long enemyLoss, long long ownLoss, long long own, long long foe)
{
	ownLoss = std::max(0LL, ownLoss);
	if(enemyLoss <= ownLoss || ownLoss >= own)
		return 0;
	if(foe > 0 && static_cast<double>(enemyLoss) / foe <= static_cast<double>(ownLoss) / std::max(1LL, own))
		return 0;
	return truncated(static_cast<double>(enemyLoss - ownLoss));
}
}

bool SpellSelector::targetNow(int t) const
{
	const TargetInfo & info = targetOf(t);
	return info.target >= 0 && !info.reachable.empty() && info.reachable[info.target];
}

double SpellSelector::covered(int turns, bool moved) const
{
	double c = turns >= ctx.roundsAhead ? 1.0 : static_cast<double>(turns) / ctx.roundsAhead;
	if(moved)
		c = std::max(0.0, c - 1.0 / ctx.roundsAhead);
	return c;
}

int SpellSelector::moveRank(int index) const
{
	const auto it = std::find(order.begin(), order.end(), index);
	return it == order.end() ? 0 : static_cast<int>(order.end() - it);
}

int SpellSelector::boostAttack(int s, int e, int oldDamage, int turns, double ratio) const
{
	int newDamage = truncated(oldDamage * ratio);
	if(newDamage <= oldDamage || oldDamage == 0)
		return 0;
	const int health = CombatModel::hits(stack(e));
	if(newDamage > health)
	{
		newDamage = health;
		if(newDamage <= oldDamage)
			return 0;
		ratio = static_cast<double>(newDamage) / oldDamage;
	}
	return truncated((std::sqrt(ratio) - 1) * total(s) * covered(turns, stack(s).hasActed));
}

int SpellSelector::boostDefense(int s, int e, int turns, double ratio) const
{
	if(e < 0 || ratio <= 0)
		return 0;
	const Stack & own = stack(s);
	int oldDamage = model.estimate(e, s, stack(e).canShoot, stack(e).count, false, 0);
	const int reduced = truncated(oldDamage / ratio);
	const int health = CombatModel::hits(own);
	if(oldDamage > health)
	{
		oldDamage = health;
		ratio = static_cast<double>(oldDamage) / std::max(1, reduced);
	}
	if(reduced >= oldDamage)
		return 0;
	if(victoryNear && own.topDamage + own.forecastDamage < own.hp)
		return 0;
	if((melee[s].sum + ranged[s].sum) * ctx.roundsAhead + own.topDamage < own.hp)
		return 0;
	return truncated(covered(turns, false) * total(s) * (std::sqrt(ratio) - 1));
}

int SpellSelector::estimate100(int attacker, int defender, bool shot, int attackBonus, int defenseBonus) const
{
	const Stack & a = stack(attacker);
	const Stack & d = stack(defender);
	const int difference = (shot ? a.attackRanged : a.attackMelee) + attackBonus - d.defense - defenseBonus;
	const double skill = difference >= 0 ? 1 + std::min(3.0, 0.05 * difference) : std::max(0.3, 1 + 0.025 * difference);
	const int damage = truncated(100 * skill);
	return std::max(1, truncated(damage * static_cast<double>(shot ? d.reductionRanged : d.reductionMelee)));
}

int SpellSelector::attackPointGain(int s, int e, int turns, int bonus) const
{
	if(victoryNear)
		return 0;
	const bool shot = stack(s).canShoot;
	const double ratio = static_cast<double>(estimate100(s, e, shot, bonus, 0)) / estimate100(s, e, shot, 0, 0);
	const int oldDamage = model.estimate(s, e, shot, stack(s).count, true, 0);
	return boostAttack(s, e, oldDamage, turns, ratio);
}

int SpellSelector::defensePointGain(int s, int turns, int bonus) const
{
	const int e = melee[s].worstDamage >= ranged[s].worstDamage ? melee[s].worst : ranged[s].worst;
	if(e < 0)
		return 0;
	const bool shot = stack(e).canShoot;
	const double ratio = static_cast<double>(estimate100(e, s, shot, 0, 0)) / estimate100(e, s, shot, 0, bonus);
	return boostDefense(s, e, turns, ratio);
}

void SpellSelector::strikeLists()
{
	const size_t count = model.field.stacks.size();
	melee.assign(count, AttackList{});
	ranged.assign(count, AttackList{});
	canAttack.assign(count, false);

	const auto addEntry = [&](AttackList & list, int attacker, int damage)
	{
		++list.count;
		list.sum += damage;
		if(list.worst < 0 || damage > list.worstDamage)
		{
			list.worst = attacker;
			list.worstDamage = damage;
		}
	};

	// the original seeds every melee list with the opponent of the first own stack
	int first = -1;
	for(int i = 0; i < model.size(); ++i)
		if(stack(i).side == side)
		{
			first = i;
			break;
		}
	int seeded = -1;
	if(first >= 0)
	{
		const Stack & s = stack(first);
		if(!s.attacksDisabled() && !s.hypnotised && !s.canShoot && targetNow(first))
			seeded = targetOf(first).target;
	}
	const int seededDamage = seeded >= 0 ? model.estimate(seeded, first, false, stack(seeded).count, false, 0) : 0;

	for(int i = 0; i < model.size(); ++i)
	{
		const Stack & own = stack(i);
		if(own.side != side || !own.alive() || own.isTower())
			continue;
		if(seeded >= 0)
			addEntry(melee[i], seeded, seededDamage);

		for(int j = 0; j < model.size(); ++j)
		{
			const Stack & e = stack(j);
			if(e.side == side || e.attacksDisabled() || e.hypnotised || e.isTower() || CombatModel::hits(e, true) == 0)
				continue;
			if(e.canShoot)
			{
				addEntry(ranged[i], j, model.estimate(j, i, true, e.count, false, 0));
				canAttack[j] = true;
			}
			else if(j != seeded && !targetOf(j).reachable.empty() && targetOf(j).reachable[i])
			{
				addEntry(melee[i], j, model.estimate(j, i, false, e.count, false, 0));
				canAttack[j] = true;
			}
		}
	}
}

void SpellSelector::prepare(int ownSide, int activeStack, bool partingShot)
{
	active = activeStack;
	side = ownSide;
	ctx = model.context(side);
	if(partingShot)
		ctx.bodyCount = true;
	order = model.moveOrder(activeStack);

	decider.lookAhead(side, false);

	victoryNear = std::none_of(model.field.stacks.begin(), model.field.stacks.end(), [&](const Stack & s)
	{
		return s.side != side && s.alive() && !s.isSiegeWeapon() && CombatModel::hits(s, true) > 0;
	});

	model.assignTargets(side, -1, false, ctx);
	model.assignTargets(1 - side, -1, false, model.context(1 - side));

	side = 1 - ownSide;
	strikeLists();
	swapViews();
	side = ownSide;
	strikeLists();
}

void SpellSelector::swapViews()
{
	melee.swap(enemyMelee);
	ranged.swap(enemyRanged);
	canAttack.swap(enemyCanAttack);
}

int SpellSelector::hitValue(const SpellData & spell, int amount, int t) const
{
	const Stack & s = stack(t);
	if(!s.alive() || s.isTower())
		return 0;
	const int damage = rules.spellDamage(spell, t, amount);
	if(damage <= 0)
		return 0;
	const int w = model.lossValue(ctx, s, s.canShoot, std::min(CombatModel::hits(s), truncated(damage * rules.work(spell, t))), ctx.bodyCount);
	if(!s.attacksDisabled())
		return w;
	// against a helpless target what survives counts against the spell
	return w - std::max(0, total(t) - w);
}

int SpellSelector::hasteValue(int s, int increase, int turns) const
{
	const TargetInfo & info = targetOf(s);
	const Stack & own = stack(s);
	if(info.target < 0 || victoryNear)
		return 0;
	if(own.hasActed)
		--turns;
	if(turns <= 0)
		return 0;

	const int newSpeed = own.speed + increase;
	int before = model.targetTime(s, own.speed);
	const int after = model.targetTime(s, newSpeed);
	if(after > ctx.roundsAhead)
		return 0;

	int value = 0;
	const int enemySpeed = stack(info.target).speed;
	if(after == 1 && own.speed <= enemySpeed && enemySpeed < newSpeed)
		value = std::max(0, model.duel(ctx, s, info.target, 0) + model.duel(ctx, info.target, s, 0));
	if(after < before)
	{
		before = std::min(before, ctx.roundsAhead + 1);
		value += total(s) * (ctx.roundsAhead - after + 1) / ctx.roundsAhead - total(s) * (ctx.roundsAhead - before + 1) / ctx.roundsAhead;
	}
	return value;
}

int SpellSelector::slowValue(const SpellData & spell, int e) const
{
	const Stack & enemy = stack(e);
	if(targetOf(e).target < 0 || victoryNear)
		return 0;
	const int before = model.targetTime(e, enemy.speed);
	if(before > ctx.roundsAhead)
		return 0;
	int turns = spell.duration;
	if(enemy.hasActed)
		--turns;
	if(turns <= 0)
		return 0;

	const int newSpeed = std::max(1, enemy.speed * spell.masteryValue / 100);
	int value = 0;
	// no stack has the scratch copy as its target
	if(before == 1 && !pricing)
	{
		for(int a = 0; a < model.size(); ++a)
		{
			const Stack & own = stack(a);
			if(own.side != side || own.attacksDisabled() || targetOf(a).target != e || !(newSpeed < own.speed && own.speed <= enemy.speed))
				continue;
			value = std::max(value, model.duel(ctx, a, e, 0) + model.duel(ctx, e, a, 0));
		}
	}
	if(!enemy.canShoot)
	{
		const int delay = std::min(model.targetTime(e, newSpeed) - before, turns);
		if(delay > 0)
		{
			const int after = std::min(before + delay, ctx.roundsAhead + 1);
			value += total(e) * (ctx.roundsAhead - before + 1) / ctx.roundsAhead - total(e) * (ctx.roundsAhead - after + 1) / ctx.roundsAhead;
		}
	}
	return truncated(value * workOn(spell, e));
}

int SpellSelector::fortuneValue(const SpellData & spell, int s) const
{
	if(!targetNow(s))
		return 0;
	const int e = targetOf(s).target;
	const int luck = rules.luck(s);
	int bonus = spell.masteryValue;
	if(luck >= 3 || luck + bonus <= -3)
		return 0;
	bonus = std::min(bonus, 3 - luck);
	const int damage = model.estimate(s, e, stack(s).canShoot, stack(s).count, false, 0);

	int value = 0;
	if(luck < 0)
	{
		const int k = luck + bonus > 0 ? -luck : bonus;
		value = boostAttack(s, e, damage / 2, spell.duration, 2.0) * k / 24;
	}
	if(luck + bonus > 0)
	{
		const int k = luck < 0 ? luck + bonus : bonus;
		value += boostAttack(s, e, damage, spell.duration, 2.0) * k / 24;
	}
	return value;
}

int SpellSelector::counterstrikeValue(const SpellData & spell, int s) const
{
	const Stack & own = stack(s);
	// Royal Griffins already retaliate without limit
	if(own.retaliations >= 100 || victoryNear)
		return 0;
	const int k = std::max(1, own.retaliations);
	const int b = std::min(melee[s].count - k, spell.masteryValue);
	if(b <= 0)
		return 0;
	const int a = melee[s].worst;
	if(a < 0)
		return 0;
	const int health = CombatModel::hits(own) - model.estimate(a, s, false, stack(a).count, true, 0);
	if(health <= 0)
		return 0;
	const int n = std::min(model.damageFromHits(s, health, a, false, 0), CombatModel::hits(stack(a)));
	const int oldDamage = model.estimate(s, a, false, own.count, true, 0) + n * k + (own.strikesTwice && !own.shooter ? n : 0);
	if(oldDamage <= 0)
		return 0;
	return boostAttack(s, a, oldDamage, spell.duration, static_cast<double>(oldDamage + static_cast<long long>(n) * b) / oldDamage);
}

int SpellSelector::protectValue(const SpellData & spell, int s, unsigned schools, int levelCap, int keep) const
{
	const Stack & own = stack(s);
	if(!enemyCaster || victoryNear || own.clone)
		return 0;

	int best = 0;
	for(const SpellData & threat : enemyCaster->spells)
	{
		if(!threat.damageSpell || (threat.schools & schools) == 0 || threat.level > levelCap || threat.cost > enemyCaster->mana)
			continue;
		if(rules.work(threat, s) <= 0)
			continue;
		// the original applies the hero bonuses of the protected side to the spell of the enemy
		SpellData applied = threat;
		applied.casterSide = own.side;
		int damage = rules.spellDamage(applied, s, threat.base);
		if(damage == 0)
			continue;
		const int kept = damage * keep / 100;
		damage = std::min(damage, CombatModel::hits(own));
		if(kept >= damage)
			continue;
		damage = truncated((damage - kept) * rules.work(threat, s));
		best = std::max(best, model.lossValue(ctx, own, own.canShoot, damage, false));
	}
	return truncated(best * covered(spell.duration, own.hasActed));
}

int SpellSelector::enchantmentValue(const SpellData & spell, int t)
{
	const Stack & s = stack(t);
	const int m = spell.masteryValue;
	const int turns = spell.duration;
	const int e = targetOf(t).target;
	const bool now = targetNow(t);
	const double work = workOn(spell, t);
	const auto withWork = [work](int value) { return truncated(value * work); };

	switch(spell.type)
	{
	case SpellType::DAMAGE_SINGLE:
		return hitValue(spell, spell.base, t);
	case SpellType::BLESS:
	{
		if(!now || s.averageDamage <= 0)
			return 0;
		const int oldDamage = model.estimate(t, e, s.canShoot, s.count, true, 0);
		return boostAttack(t, e, oldDamage, turns, (s.maxDamage + m) / s.averageDamage);
	}
	case SpellType::BLOODLUST:
		return !s.canShoot && now ? attackPointGain(t, e, turns, m) : 0;
	case SpellType::PRECISION:
		return s.canShoot && now ? attackPointGain(t, e, turns, m) : 0;
	case SpellType::SLAYER:
	{
		if(!now)
			return 0;
		const int needed = stack(e).slayerLevel;
		return needed >= 0 && needed <= spell.mastery ? attackPointGain(t, e, turns, m) : 0;
	}
	case SpellType::FRENZY:
	{
		if(!now)
			return 0;
		const int oldDamage = model.damageFromHits(t, CombatModel::hits(s), e, s.canShoot, 0);
		int ownHits = CombatModel::hits(s);
		int enemyHits = CombatModel::hits(stack(e));
		model.exchange(ctx, t, ownHits, e, enemyHits, s.canShoot, 0);
		if(ownHits == 0 || oldDamage <= 0)
			return 0;
		int newDamage = model.damageFromHits(t, ownHits, e, s.canShoot, 0);
		if(s.canShoot && s.strikesTwice)
			newDamage /= 2;
		return boostAttack(t, e, oldDamage, turns, static_cast<double>(newDamage + oldDamage) / oldDamage);
	}
	case SpellType::PRAYER:
		return defensePointGain(t, turns, m) + hasteValue(t, m, turns) + (now ? attackPointGain(t, e, turns, m) : 0);
	case SpellType::STONE_SKIN:
		return defensePointGain(t, turns, m);
	case SpellType::SHIELD:
	case SpellType::AIR_SHIELD:
	{
		const bool shield = spell.type == SpellType::SHIELD;
		const AttackList & list = shield ? melee[t] : ranged[t];
		if(list.count == 0)
			return 0;
		const long long meleeSum = melee[t].sum;
		const long long rangedSum = ranged[t].sum;
		const long long remaining = shield ? meleeSum * m / 100 + rangedSum : rangedSum * m / 100 + meleeSum;
		if(remaining <= 0)
			return 0;
		return boostDefense(t, list.worst, turns, static_cast<double>(meleeSum + rangedSum) / static_cast<double>(remaining));
	}
	case SpellType::FIRE_SHIELD:
	{
		if(victoryNear)
			return 0;
		const int q = m - (s.fireShield > 0 ? 20 : 0);
		const int a = melee[t].worst;
		if(q <= 0 || a < 0 || stack(a).fireImmune)
			return 0;
		const int struck = model.estimate(a, t, false, stack(a).count, true, 0);
		const int back = std::min(struck * q / 100, CombatModel::hits(stack(a)));
		const int oldDamage = model.estimate(t, a, false, s.count, false, 0);
		if(oldDamage <= 0)
			return 0;
		return boostAttack(t, a, oldDamage, turns, static_cast<double>(melee[t].count * static_cast<long long>(back) + oldDamage) / oldDamage);
	}
	case SpellType::COUNTERSTRIKE:
		return counterstrikeValue(spell, t);
	case SpellType::HASTE:
		return hasteValue(t, m, turns);
	case SpellType::MIRTH:
		if(rules.immuneToMorale(t))
			return 0;
		return truncated(total(t) * covered(turns, s.hasActed) * moraleGain(rules.morale(t), m));
	case SpellType::FORTUNE:
		return fortuneValue(spell, t);
	case SpellType::CURE:
	{
		int healed = std::min(spell.base, s.topDamage);
		if(victoryNear && s.topDamage + s.forecastDamage < s.hp)
			healed = 0;
		const int removed = pricing ? 0 : cancelValue(t, true);
		return removed + truncated(model.perHeadValue(ctx, stack(t), stack(t).canShoot) * healed / stack(t).hp);
	}
	case SpellType::PROTECTION:
		return protectValue(spell, t, spell.schools, 5, m);
	case SpellType::ANTI_MAGIC:
		return (pricing ? 0 : cancelValue(t, false)) + protectValue(spell, t, ALL_SCHOOLS, m, 0);
	case SpellType::MAGIC_MIRROR:
		return protectValue(spell, t, ALL_SCHOOLS, 5, 100 - 2 * m);
	case SpellType::CLONE:
		if(victoryNear || s.hasActed || !now)
			return 0;
		return model.lossValue(ctx, stack(e), stack(e).canShoot, model.estimate(t, e, s.canShoot, s.count, true, 0), ctx.bodyCount);
	case SpellType::CURSE:
	{
		if(!canAttack[t] || ctx.bodyCount || victoryNear || s.averageDamage <= 0)
			return 0;
		const int lowest = std::max(1, s.minDamage - m);
		const int value = truncated(total(t) - total(t) * std::sqrt(lowest / s.averageDamage));
		return withWork(truncated(value * covered(turns, s.hasActed)));
	}
	case SpellType::WEAKNESS:
		// priced through the rule of the attacking side, ignoring the success chance
		if(!canAttack[t] || ctx.bodyCount || !now)
			return 0;
		return attackPointGain(t, e, turns, std::min(m, s.attackMelee));
	case SpellType::SORROW:
		if(rules.immuneToMorale(t) || !canAttack[t] || ctx.bodyCount || victoryNear)
			return 0;
		return truncated(total(t) * covered(turns, s.hasActed) * -moraleGain(rules.morale(t), -m) * work);
	case SpellType::MISFORTUNE:
		if(!canAttack[t] || ctx.bodyCount)
			return 0;
		return truncated(total(t) * covered(turns, s.hasActed) * -luckGain(rules.luck(t), -m) * work);
	case SpellType::SLOW:
		return slowValue(spell, t);
	case SpellType::BLIND:
	{
		if(!canAttack[t] || victoryNear)
			return 0;
		if(total(t) >= ctx.foeAwake)
			return withWork(truncated(total(t) * (0.5 - std::sqrt(m / 400.0))));
		return withWork(truncated(total(t) * covered(turns, s.hasActed)));
	}
	case SpellType::FORGETFULNESS:
	{
		if(ctx.bodyCount || victoryNear || !s.canShoot || s.clone)
			return 0;
		const double value = CombatModel::hits(s) * static_cast<double>(model.perHeadValue(ctx, s, true) - model.perHeadValue(ctx, s, false)) / s.hp;
		return withWork(truncated(value * covered(turns, s.hasActed)));
	}
	case SpellType::DISRUPTING_RAY:
	{
		if(ctx.bodyCount || pricing)
			return 0;
		bool targeted = false;
		for(int i = 0; i < model.size(); ++i)
			if(stack(i).side == side && targetOf(i).target == t)
				targeted = true;
		if(!targeted)
			return 0;
		return withWork(truncated(total(t) - total(t) * std::sqrt(std::max(0.0, 1 - 0.05 * m))));
	}
	case SpellType::DISPEL:
		return pricing ? 0 : cancelValue(t, false);
	case SpellType::HYPNOTIZE:
		return hypnotizeValue(spell, t);
	case SpellType::POISON:
		return victoryNear ? 0 : model.lossValue(ctx, s, s.canShoot, (s.hp - s.topDamage) / 2, ctx.bodyCount);
	case SpellType::AGING:
		return victoryNear ? 0 : total(t) / 3;
	case SpellType::DISEASE:
		if(!canAttack[t] || ctx.bodyCount)
			return 0;
		return truncated((total(t) - 0.9 * total(t)) * turns);
	case SpellType::NONE:
	case SpellType::SACRIFICE:
	case SpellType::TELEPORT:
	case SpellType::BERSERK_EFFECT:
	case SpellType::CHAIN_LIGHTNING:
	case SpellType::DAMAGE_AREA:
	case SpellType::DAMAGE_MASS:
	case SpellType::RESURRECTION:
	case SpellType::SUMMON:
	case SpellType::EARTHQUAKE:
		break;
	}
	return 0;
}

bool SpellSelector::strikeNow(int e) const
{
	if(ctx.bodyCount)
		return true;

	const auto canStillAct = [&](int i)
	{
		const Stack & s = stack(i);
		return !s.isSiegeWeapon() && s.alive() && !s.incapacitated && !s.hasActed;
	};

	bool others = false;
	for(int i = 0; i < model.size(); ++i)
		if(i != active && stack(i).side == side && canStillAct(i))
			others = true;
	if(!others)
		return true;

	if(active >= 0 && stack(active).side == side && targetNow(active) && targetOf(active).target == e
		&& !stack(active).canShoot && !stack(active).noRetaliation)
		return true;
	if(!canAttack[e])
		return false;
	for(int i = 0; i < model.size(); ++i)
	{
		const Stack & s = stack(i);
		if(i != active && s.side == side && s.alive() && !s.attacksDisabled() && !s.isTower() && moveRank(i) > moveRank(e))
			return false;
	}
	return true;
}

bool SpellSelector::castNowOnOwn(const SpellData & spell, int t) const
{
	if(t == active || spell.atOnce || spell.type == SpellType::HASTE)
		return true;
	for(int i = 0; i < model.size(); ++i)
	{
		const Stack & s = stack(i);
		if(i != active && s.side == side && !s.isSiegeWeapon() && s.alive() && !s.incapacitated && !s.hasActed)
			return false;
	}
	return true;
}

SpellChoice SpellSelector::enchantment(const SpellData & spell)
{
	SpellChoice best;
	best.spell = spell.id;
	long long massTotal = 0;

	const auto consider = [&](int wantedSide, bool harmful)
	{
		for(int t = 0; t < model.size(); ++t)
		{
			const Stack & s = stack(t);
			if((s.side == side) != (wantedSide == side) || s.attacksDisabled() || s.isTower() || s.position == NO_HEX)
				continue;
			const bool repeatable = spell.type == SpellType::DAMAGE_SINGLE || spell.type == SpellType::DISPEL || spell.type == SpellType::CURE;
			if(rules.work(spell, t) <= 0 || (!repeatable && rules.hasEffect(spell, t)))
				continue;

			int value = enchantmentValue(spell, t);
			// a single-target spell may be thrown back by an active Magic Mirror
			if(!spell.mass && harmful && value > 0 && spell.type != SpellType::DISPEL)
			{
				for(const SpellData & effect : rules.activeEffects(t))
					if(effect.type == SpellType::MAGIC_MIRROR)
						value = truncated(static_cast<double>(value) * (100 - 2 * effect.masteryValue) / 100);
			}
			if(spell.mass)
			{
				massTotal += value;
				continue;
			}
			if(value > 0 && (best.target < 0 || value > best.score))
			{
				best.score = value;
				best.target = t;
				best.hex = s.position;
				best.castNow = harmful ? strikeNow(t) : castNowOnOwn(spell, t);
			}
		}
	};

	if(spell.type == SpellType::DISPEL)
	{
		consider(side, false);
		// from Advanced on enemies may be dispelled too; at Expert the original keeps only their sum
		if(spell.mastery >= 2)
		{
			if(spell.mass)
				massTotal = 0;
			consider(1 - side, true);
		}
	}
	else
	{
		if(spell.alignment >= 0)
			consider(side, false);
		if(spell.alignment <= 0)
			consider(1 - side, true);
	}

	if(spell.mass)
	{
		best.score = truncated(static_cast<double>(massTotal));
		best.castNow = true;
		best.target = -1;
	}
	return best;
}

long long SpellSelector::areaLosses(const SpellData & spell, Hex centre) const
{
	long long enemyLoss = 0;
	long long ownLoss = 0;
	for(int t = 0; t < model.size(); ++t)
	{
		const Stack & s = stack(t);
		if(!s.alive() || s.position == NO_HEX)
			continue;
		if(centre != NO_HEX)
		{
			const auto touches = [&](Hex h)
			{
				return onField(h) && hexDistance(centre, h) <= spell.radius && (spell.hitsCentre || h != centre);
			};
			if(!touches(s.position) && !touches(s.front()))
				continue;
		}
		if(rules.work(spell, t) <= 0)
			continue;
		(s.side == side ? ownLoss : enemyLoss) += hitValue(spell, spell.base, t);
	}
	return areaValue(enemyLoss, ownLoss, ctx.own, ctx.foe);
}

SpellChoice SpellSelector::area(const SpellData & spell)
{
	SpellChoice best;
	best.spell = spell.id;
	best.castNow = true;

	const auto valueOf = [&](Hex centre) { return static_cast<int>(areaLosses(spell, centre)); };

	if(spell.type == SpellType::DAMAGE_MASS)
	{
		best.score = valueOf(NO_HEX);
		return best;
	}

	for(Hex h = 0; h < FIELD_SIZE; ++h)
	{
		if(!playable(h))
			continue;
		const int value = valueOf(h);
		if(value > best.score)
		{
			best.score = value;
			best.hex = h;
		}
	}
	return best;
}

int SpellSelector::chainFrom(const SpellData & spell, int start) const
{
	const int jumps = spell.mastery >= 2 ? 5 : 4;
	const auto centre = [&](int t)
	{
		const Stack & s = stack(t);
		int x = 44 * column(s.position) + (row(s.position) % 2 == 0 ? 22 : 0);
		if(s.wide)
			x += s.side == ATTACKER ? 22 : -22;
		return std::make_pair(x, 42 * row(s.position));
	};

	if(!stack(start).alive() || rules.work(spell, start) <= 0)
		return 0;

	long long enemyLoss = 0;
	long long ownLoss = 0;
	std::vector<bool> hit(model.size(), false);
	int current = start;
	int amount = spell.base;
	for(int jump = 0; jump < jumps && current >= 0; ++jump)
	{
		hit[current] = true;
		(stack(current).side == side ? ownLoss : enemyLoss) += hitValue(spell, amount, current);
		amount /= 2;

		int next = -1;
		int nextDistance = 0;
		for(int t = 0; t < model.size(); ++t)
		{
			if(hit[t] || !stack(t).alive() || rules.work(spell, t) <= 0)
				continue;
			const auto a = centre(current);
			const auto b = centre(t);
			const int dx = a.first - b.first;
			const int dy = a.second - b.second;
			const int distance = static_cast<int>(std::sqrt(static_cast<double>(dx * dx + dy * dy)));
			if(next < 0 || distance < nextDistance)
			{
				next = t;
				nextDistance = distance;
			}
		}
		current = next;
	}
	return areaValue(enemyLoss, ownLoss, ctx.own, ctx.foe);
}

SpellChoice SpellSelector::chain(const SpellData & spell)
{
	SpellChoice best;
	best.spell = spell.id;
	best.castNow = true;

	for(int start = 0; start < model.size(); ++start)
	{
		if(stack(start).side == side || !stack(start).alive())
			continue;
		const int value = chainFrom(spell, start);
		if(value > best.score)
		{
			best.score = value;
			best.target = start;
			best.hex = stack(start).position;
		}
	}
	return best;
}

SpellChoice SpellSelector::revive(const SpellData & spell)
{
	SpellChoice best;
	best.spell = spell.id;

	for(int i = 0; i < model.size(); ++i)
	{
		const Stack & s = stack(i);
		if(s.side != side || s.position == NO_HEX || rules.work(spell, i) <= 0)
			continue;

		int n = spell.base / s.hp;
		const int dead = s.originalCount - s.count;
		if(n > dead && dead < s.originalCount * 3 / 4 && !victoryNear)
			continue;
		n = std::min(n, dead);
		if(n < 1)
			continue;

		// revived creatures that vanish again are of no use once the battle is nearly won
		if(spell.temporary && victoryNear)
			continue;

		int value = truncated(model.perHeadValue(ctx, s, s.canShoot) * n);
		if(ctx.ownAwake > ctx.foeAwake && ctx.roundsAhead <= 1)
			value *= 2;
		if(value <= best.score)
			continue;

		best.score = value;
		best.target = i;
		best.hex = s.position;
		best.castNow = i == active || victoryNear || nobodyElseActs();
	}
	return best;
}

bool SpellSelector::nobodyElseActs() const
{
	for(int j = 0; j < model.size(); ++j)
		if(j != active && stack(j).side == side && stack(j).alive() && !stack(j).attacksDisabled() && !stack(j).hasActed)
			return false;
	return true;
}

SpellChoice SpellSelector::sacrifice(const SpellData & spell)
{
	SpellChoice best;
	best.spell = spell.id;

	for(int r = 0; r < model.size(); ++r)
	{
		const Stack & receiver = stack(r);
		const int dead = receiver.originalCount - receiver.count;
		if(receiver.side != side || receiver.position == NO_HEX || dead < 1 || rules.work(spell, r) <= 0)
			continue;
		for(int d = 0; d < model.size(); ++d)
		{
			const Stack & donor = stack(d);
			if(d == r || donor.side != side || !donor.alive() || donor.isSiegeWeapon() || donor.summoned || donor.undead)
				continue;

			long long n = static_cast<long long>(spell.power + spell.masteryValue + donor.hp) * donor.count / receiver.hp;
			if(n > dead && dead < receiver.originalCount * 3 / 4 && !victoryNear)
				continue;
			n = std::min<long long>(n, dead);
			if(n < 1)
				continue;

			// the original takes the ability to shoot from the donor
			int value = truncated(model.perHeadValue(ctx, receiver, donor.canShoot) * n) - total(d);
			if(value <= 0)
				continue;
			if(ctx.ownAwake > ctx.foeAwake && ctx.roundsAhead <= 1)
				value *= 2;
			if(value <= best.score)
				continue;

			best.score = value;
			best.target = r;
			best.secondTarget = d;
			best.hex = receiver.position;
			best.castNow = r == active || victoryNear || nobodyElseActs();
		}
	}
	return best;
}

SpellChoice SpellSelector::teleport(const SpellData & spell)
{
	SpellChoice best;
	best.spell = spell.id;

	for(int i = 0; i < model.size(); ++i)
	{
		const Stack & s = stack(i);
		if(s.side != side || !s.alive() || s.hasActed || s.canShoot || s.isSiegeWeapon() || rules.work(spell, i) <= 0)
			continue;

		const Decision old = decider.meleeTurn(i);
		const Decision trial = decider.teleportTrial(i, rules.teleportHexes(spell, i));
		if(trial.kind != Decision::Kind::ATTACK)
			continue;

		const int value = trial.score - old.score;
		if(value > best.score)
		{
			best.score = value;
			best.target = i;
			best.hex = trial.hex;
			best.castNow = i == active || s.incapacitated || nobodyElseActs();
		}
	}

	model.assignTargets(side, -1, false, ctx);
	model.assignTargets(1 - side, -1, false, model.context(1 - side));
	return best;
}

int SpellSelector::turncoat(int e, int x) const
{
	if(stack(x).side == side)
		return 0;
	const Stack & a = stack(e);
	const bool shot = a.canShoot;
	int ownHits = CombatModel::hits(a);
	int otherHits = CombatModel::hits(stack(x));
	model.exchange(ctx, e, ownHits, x, otherHits, shot, 0);
	return model.lossValue(ctx, a, shot, CombatModel::hits(a) - ownHits, ctx.bodyCount)
		+ model.lossValue(ctx, stack(x), shot, CombatModel::hits(stack(x)) - otherHits, ctx.bodyCount);
}

int SpellSelector::hypnotizeValue(const SpellData & spell, int t)
{
	const Stack & s = stack(t);
	if(victoryNear || s.attacksDisabled())
		return 0;
	static constexpr std::array<int, 4> TURNS = {1, 1, 2, 3};
	int turns = std::min(TURNS.at(std::clamp(spell.mastery, 0, 3)), ctx.roundsAhead);
	if(s.hasActed)
		--turns;
	if(turns <= 0)
		return 0;

	const int limit = s.speed * turns;
	const CombatPath path = model.searchPaths(t, s.speed, limit, side);
	int best = 0;
	for(int x = 0; x < model.size(); ++x)
	{
		const Stack & other = stack(x);
		if(x == t || other.side == side || !other.alive() || other.isTower())
			continue;
		const int cost = path.enemyCost(other.position, other.front());
		if(!s.canShoot && (cost < 0 || cost > limit))
			continue;
		best = std::max(best, turncoat(t, x));
	}
	return best;
}

void SpellSelector::removeEffect(Stack & s, const SpellData & effect)
{
	const int m = effect.masteryValue;
	const double tableAverage = (s.minDamage + s.maxDamage) / 2.0;
	switch(effect.type)
	{
	case SpellType::STONE_SKIN:
		s.defense -= m;
		break;
	case SpellType::BLOODLUST:
		s.attackMelee -= m;
		break;
	case SpellType::PRECISION:
		s.attackRanged -= m;
		break;
	case SpellType::WEAKNESS:
		s.attackMelee += m;
		break;
	case SpellType::PRAYER:
		s.attackMelee -= m;
		s.attackRanged -= m;
		s.defense -= m;
		s.speed -= m;
		break;
	case SpellType::HASTE:
		s.speed -= m;
		break;
	case SpellType::SLOW:
		if(m > 0)
			s.speed = s.speed * 100 / m;
		break;
	case SpellType::SHIELD:
		if(m > 0)
			s.reductionMelee *= 100.0f / static_cast<float>(m);
		break;
	case SpellType::AIR_SHIELD:
		if(m > 0)
			s.reductionRanged *= 100.0f / static_cast<float>(m);
		break;
	case SpellType::BLESS:
	case SpellType::CURSE:
		s.averageDamage = tableAverage;
		break;
	case SpellType::FIRE_SHIELD:
		s.fireShield = 0;
		break;
	case SpellType::BLIND:
		s.incapacitated = false;
		s.longDisabled = false;
		break;
	default:
		// Disrupting Ray stays and the remaining effects do not change the values of a stack
		break;
	}
}

int SpellSelector::cancelValue(int t, bool harmfulOnly)
{
	std::vector<SpellData> effects = rules.activeEffects(t);
	std::stable_sort(effects.begin(), effects.end(), [](const SpellData & a, const SpellData & b) { return a.id < b.id; });

	const Stack original = model.stack(t);
	const Context ownView = ctx;
	const int ownSide = side;
	const Context enemyView = model.context(1 - side);
	const bool mine = original.side == side;

	long long sum = 0;
	pricing = true;
	for(const SpellData & effect : effects)
	{
		const bool harmful = effect.alignment < 0;
		if(harmfulOnly ? !harmful : effect.type == SpellType::POISON)
			continue;
		if(effect.type != SpellType::DISRUPTING_RAY)
			removeEffect(model.stack(t), effect);

		const bool byEnemy = harmful == mine;
		side = byEnemy ? 1 - ownSide : ownSide;
		ctx = byEnemy ? enemyView : ownView;
		if(byEnemy)
			swapViews();

		long long price = 0;
		if(effect.type == SpellType::BERSERK_EFFECT)
			price = turncoat(t, t);
		else
			price = enchantmentValue(effect, t);
		sum += byEnemy ? price : -price;
		if(byEnemy)
			swapViews();

		side = ownSide;
		ctx = ownView;
	}
	pricing = false;
	model.stack(t) = original;
	return truncated(static_cast<double>(sum));
}

void SpellSelector::prepareView(const HeroCaster & enemy, int ownSide, int activeStack)
{
	enemyCaster = &enemy;
	prepare(ownSide, activeStack, false);
}

int SpellSelector::massValue(const SpellData & spell)
{
	SpellData mass = spell;
	mass.mass = true;
	return enchantment(mass).score;
}

int SpellSelector::damageValueAt(const SpellData & spell, Hex hex)
{
	switch(spell.type)
	{
	case SpellType::DAMAGE_AREA:
		return static_cast<int>(areaLosses(spell, hex));
	case SpellType::CHAIN_LIGHTNING:
	{
		const int start = model.field.stackAt(hex);
		return start < 0 ? 0 : chainFrom(spell, start);
	}
	default:
	{
		const int t = model.field.stackAt(hex);
		return t < 0 || stack(t).side == side || rules.work(spell, t) <= 0 ? 0 : hitValue(spell, spell.base, t);
	}
	}
}

SpellChoice SpellSelector::summon(const SpellData & spell)
{
	SpellChoice best;
	best.spell = spell.id;
	best.castNow = true;
	if(victoryNear || rules.work(spell, -1) <= 0)
		return best;
	const int count = spell.masteryValue * spell.power;
	best.score = ctx.bodyCount ? count * 1000 : truncated(static_cast<double>(count) * spell.summonValue);
	return best;
}

SpellChoice SpellSelector::earthquake(const SpellData & spell)
{
	SpellChoice best;
	best.spell = spell.id;
	best.castNow = true;

	const Siege & siege = model.field.siege;
	if(side != ATTACKER || !siege.active || victoryNear)
		return best;

	const std::array<int, 8> parts = {siege.wall[0], siege.wall[1], siege.wall[2], siege.wall[3], siege.gate, siege.keep, siege.upperTower, siege.lowerTower};
	const int sum = std::accumulate(parts.begin(), parts.end(), 0);
	const int weakest = *std::min_element(parts.begin(), parts.end());
	if(sum == 0)
		return best;
	const bool defendersInside = std::any_of(model.field.stacks.begin(), model.field.stacks.end(), [&](const Stack & s)
	{
		return s.side != side && s.alive() && !s.isTower() && inCastle(s.position);
	});
	if(!defendersInside)
		return best;

	const int damage = std::min(spell.masteryValue, sum);
	for(int i = 0; i < model.size(); ++i)
	{
		const Stack & s = stack(i);
		if(s.side != side || s.attacksDisabled() || s.isTower())
			continue;
		const int target = targetOf(i).target;
		if(target < 0)
		{
			if(weakest > 0)
				best.score += total(i);
		}
		else if(s.canShoot && inCastle(stack(target).position))
			best.score += total(i) * damage / (3 * sum);
	}
	return best;
}

SpellChoice SpellSelector::evaluate(const SpellData & spell, int mana)
{
	SpellChoice choice;
	switch(spell.type)
	{
	case SpellType::NONE:
		return choice;
	case SpellType::CHAIN_LIGHTNING:
		choice = chain(spell);
		break;
	case SpellType::DAMAGE_AREA:
	case SpellType::DAMAGE_MASS:
		choice = area(spell);
		break;
	case SpellType::RESURRECTION:
		choice = revive(spell);
		break;
	case SpellType::SUMMON:
		choice = summon(spell);
		break;
	case SpellType::EARTHQUAKE:
		choice = earthquake(spell);
		break;
	case SpellType::SACRIFICE:
		choice = sacrifice(spell);
		break;
	case SpellType::TELEPORT:
		choice = teleport(spell);
		break;
	default:
		choice = enchantment(spell);
		break;
	}

	if(choice.score <= 0)
		return SpellChoice{};

	const Tuning & tuning = model.field.tuning;
	long long weighted = 0;
	if(spell.cost <= 0 || mana >= tuning.plentyOfCasts * spell.cost)
		weighted = static_cast<long long>(choice.score) * 5 / 2;
	else
		weighted = static_cast<long long>(choice.score * std::sqrt(static_cast<double>(mana / spell.cost)));
	choice.score = static_cast<int>(weighted * random.range(tuning.spellRandomLow, tuning.spellRandomHigh) / 100);
	return choice;
}

SpellChoice SpellSelector::select(const HeroCaster & caster, const HeroCaster & enemy, int activeStack, const std::function<bool()> & retreats)
{
	enemyCaster = &enemy;
	prepare(caster.side, activeStack, false);

	// a hero about to flee casts a last damage spell; only damage is counted then
	const bool partingShot = retreats && retreats();
	if(partingShot)
		ctx.bodyCount = true;

	const bool nothingToLose = victoryNear && std::none_of(model.field.stacks.begin(), model.field.stacks.end(), [&](const Stack & s)
	{
		return s.side == side && s.alive() && !s.isTower() && s.topDamage + s.forecastDamage >= s.hp;
	});

	std::vector<SpellData> spells = caster.spells;
	std::stable_sort(spells.begin(), spells.end(), [](const SpellData & a, const SpellData & b) { return a.id < b.id; });

	SpellChoice best;
	for(const SpellData & spell : spells)
	{
		if(spell.cost > caster.mana)
			continue;
		if(partingShot && !spell.damageSpell)
			continue;
		if(nothingToLose && spell.type != SpellType::RESURRECTION)
			continue;

		const SpellChoice choice = evaluate(spell, caster.mana);
		if(choice.spell >= 0 && choice.score > best.score)
			best = choice;
	}
	if(partingShot && best.spell >= 0)
		best.castNow = true;

	for(auto & s : model.field.stacks)
		s.forecastDamage = 0;
	return best;
}

}
