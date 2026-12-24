/*
 * CreatureSpells.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "CreatureSpells.h"

#include <algorithm>

namespace classicai
{

std::optional<Decision> CreatureSpellSelector::choose(int mover, int valueToBeat)
{
	const auto cast = creatureRules.ability(mover);
	if(!cast)
		return std::nullopt;

	switch(cast->kind)
	{
	case CreatureCast::Kind::RAISE:
	case CreatureCast::Kind::DEMONS:
		return raise(mover, *cast, valueToBeat);
	case CreatureCast::Kind::RANDOM_ENCHANTMENT:
	case CreatureCast::Kind::ENCHANTMENT:
		return enchant(mover, *cast, valueToBeat);
	case CreatureCast::Kind::ROLLED_DAMAGE:
		return damage(mover, *cast, valueToBeat);
	}
	return std::nullopt;
}

std::optional<Decision> CreatureSpellSelector::raise(int mover, const CreatureCast & cast, int valueToBeat)
{
	const Stack & caster = model.stack(mover);
	const int side = caster.controller();
	const Context ctx = model.context(side);
	const bool winning = ctx.ownAwake > ctx.foeAwake && ctx.roundsAhead <= 1;

	std::optional<Decision> best;
	int bestValue = valueToBeat;
	for(int i = model.size() - 1; i >= 0; --i)
	{
		const Stack & s = model.stack(i);
		if(i == mover || s.side != side || !creatureRules.canRaise(mover, i))
			continue;

		int value = 0;
		if(cast.kind == CreatureCast::Kind::RAISE)
		{
			const int fallen = s.originalCount - s.count;
			const int raised = std::min(caster.count * cast.healthPerCreature / s.hp, fallen);
			value = static_cast<int>(raised * model.perHeadValue(ctx, s, s.canShoot));
		}
		else
		{
			if(s.alive())
				continue;
			const long long health = std::min<long long>(static_cast<long long>(s.originalCount) * s.hp,
				static_cast<long long>(caster.count) * cast.healthPerCreature);
			const int demons = static_cast<int>(std::min<long long>(health / std::max(1, cast.demon.hp), s.originalCount));
			value = static_cast<int>(demons * model.perHeadValue(ctx, cast.demon, false));
		}
		if(winning)
			value *= 2;
		if(value <= bestValue)
			continue;

		bestValue = value;
		Decision decision;
		decision.kind = Decision::Kind::CAST;
		decision.spell = cast.spell.id;
		decision.target = i;
		decision.hex = s.position;
		decision.score = value;
		best = decision;
	}
	return best;
}

std::optional<Decision> CreatureSpellSelector::enchant(int mover, const CreatureCast & cast, int valueToBeat)
{
	if(valueToBeat != 0 && random.range(1, 100) <= model.field.tuning.genieSkipChance)
		return std::nullopt;

	const int side = model.stack(mover).controller();
	SpellSelector selector(decider, model, random, spellRules);
	selector.prepareView(enemy, side, mover);
	const int casterWorth = model.stackWorth(selector.view(), model.stack(mover));

	std::optional<Decision> best;
	int bestValue = valueToBeat;
	for(int i = model.size() - 1; i >= 0; --i)
	{
		const Stack & s = model.stack(i);
		if(i == mover || s.side != side || !s.alive())
			continue;
		if(bestValue > 0 && model.stackWorth(selector.view(), s) < casterWorth)
			continue;

		const std::vector<SpellData> useful = creatureRules.usefulSpells(mover, i);
		if(useful.empty())
			continue;

		long long sum = 0;
		for(const SpellData & spell : useful)
			sum += spell.mass ? selector.massValue(spell) : selector.valueOn(spell, i);
		const int value = static_cast<int>(sum / static_cast<long long>(useful.size()));

		// only a positive value counts, even if the ordinary action is worth less than nothing
		if(value <= 0 || value <= bestValue)
			continue;
		bestValue = value;
		Decision decision;
		decision.kind = Decision::Kind::CAST;
		decision.spell = cast.spell.id;
		decision.target = i;
		decision.hex = s.position;
		decision.score = value;
		best = decision;
	}
	for(auto & s : model.field.stacks)
		s.forecastDamage = 0;
	return best;
}

std::optional<Decision> CreatureSpellSelector::damage(int mover, const CreatureCast & cast, int valueToBeat)
{
	SpellSelector selector(decider, model, random, spellRules);
	selector.prepareView(enemy, model.stack(mover).controller(), mover);

	std::optional<Decision> best;
	int bestValue = valueToBeat;
	for(Hex h = 0; h < FIELD_SIZE; ++h)
	{
		if(!playable(h))
			continue;
		const int value = selector.damageValueAt(cast.spell, h);
		// the first positive hex is taken even if it does not beat the ordinary action
		if(value <= 0 || (best && value <= bestValue))
			continue;
		bestValue = value;
		Decision decision;
		decision.kind = Decision::Kind::CAST;
		decision.spell = cast.spell.id;
		decision.hex = h;
		decision.target = model.field.stackAt(h);
		decision.score = value;
		best = decision;
	}
	for(auto & s : model.field.stacks)
		s.forecastDamage = 0;
	return best;
}

}
