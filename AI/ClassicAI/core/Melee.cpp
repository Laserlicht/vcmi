/*
 * Melee.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "BattleDecider.h"

#include <algorithm>
#include <climits>

namespace classicai
{

namespace
{
constexpr int UNREACHABLE_TURN = 100;

std::vector<Hex> bodyHexes(const Stack & s, Hex base)
{
	std::vector<Hex> result = {base};
	if(const Hex front = s.front(base); front != NO_HEX)
		result.push_back(front);
	return result;
}

/// Direction of the line of a breath attack that starts in a contact direction
int lineDirection(int contact, int side)
{
	if(contact == 6)
		return side == ATTACKER ? 5 : 0;
	if(contact == 7)
		return side == ATTACKER ? 3 : 2;
	return contact;
}

int worstOfBody(const Stack & s, Hex base, const ThreatMap & threat)
{
	int result = threat.at(base);
	if(const Hex front = s.front(base); front != NO_HEX)
		result = std::min(result, threat.at(front));
	return result;
}

bool bodyInMoat(const Stack & s, Hex base, const std::bitset<FIELD_SIZE> & moat)
{
	const Hex front = s.front(base);
	return moat.test(base) || (front != NO_HEX && moat.test(front));
}
}

std::vector<Hex> BattleDecider::attackPositions(int mover, int enemy) const
{
	const Stack & s = stack(mover);
	const Stack & e = stack(enemy);
	std::vector<Hex> result;

	for(const Hex target : bodyHexes(e, e.position))
		for(int direction = 0; direction < 6; ++direction)
			if(const Hex h = neighbour(target, direction); h != NO_HEX)
				result.push_back(h);

	if(s.wide)
	{
		// positions where only the front hex touches the enemy
		const bool frontOnRear = e.wide && e.side != s.side;
		const Hex nearest = frontOnRear ? e.front() : e.position;
		const Hex beyond = neighbour(nearest, s.side == ATTACKER ? 4 : 1);
		const std::array<int, 3> directions = s.side == ATTACKER ? std::array<int, 3>{3, 4, 5} : std::array<int, 3>{0, 1, 2};
		for(const int direction : directions)
			if(const Hex h = neighbour(beyond, direction); h != NO_HEX)
				result.push_back(h);
	}
	return result;
}

int BattleDecider::headBonus(const Context & ctx, int ownSide, int striker, Hex from, int target, const std::vector<Hex> & targetHexes, int troops)
{
	const Stack & s = stack(striker);
	const int direction = strikeDirection(s, from, targetHexes);
	const auto & ring = contactRing(s.wide);

	std::vector<int> directions = ring;
	if(s.threeHeadedAttack)
	{
		const auto it = std::find(ring.begin(), ring.end(), direction);
		if(it == ring.end())
			return 0;
		const size_t index = it - ring.begin();
		directions = {ring[(index + ring.size() - 1) % ring.size()], ring[index], ring[(index + 1) % ring.size()]};
	}

	int result = 0;
	std::vector<bool> counted(model.size(), false);
	for(const int head : directions)
	{
		const Hex h = contactHex(from, s.wide, s.side, head);
		const int other = h == NO_HEX ? -1 : model.field.stackAt(h);
		if(other < 0 || counted[other] || other == target || other == striker || stack(other).side == ownSide)
			continue;
		counted[other] = true;
		int damage = model.estimate(striker, other, false, troops, true, 0);
		if(ctx.forecast)
			damage = std::min(damage, hitsOf(other, ctx));
		result += model.lossValue(ctx, stack(other), false, damage, false);
	}
	return result;
}

int BattleDecider::breathBonus(const Context & ctx, int ownSide, int striker, Hex from, int target, const std::vector<Hex> & targetHexes, int troops)
{
	const Stack & s = stack(striker);
	const int direction = strikeDirection(s, from, targetHexes);
	if(direction < 0)
		return 0;

	const Hex contact = contactHex(from, s.wide, s.side, direction);
	const Hex behind = neighbour(contact, lineDirection(direction, s.side));
	const int other = behind == NO_HEX ? -1 : model.field.stackAt(behind);
	if(other < 0 || other == target || other == striker)
		return 0;

	int damage = model.estimate(striker, other, false, troops, true, 0);
	if(ctx.forecast)
		damage = std::min(damage, hitsOf(other, ctx));
	const int value = model.lossValue(ctx, stack(other), false, damage, ctx.bodyCount);
	return stack(other).side == ownSide ? -value : value;
}

int BattleDecider::blockValue(const Context & ctx, int mover, Hex hex, std::vector<bool> & counted)
{
	if(hex == NO_HEX)
		return 0;

	const int side = realSide.value_or(stack(mover).controller());
	int result = 0;
	for(int direction = 0; direction < 6; ++direction)
	{
		const Hex adjacent = neighbour(hex, direction);
		const int i = adjacent == NO_HEX ? -1 : model.field.stackAt(adjacent);
		if(i < 0 || counted[i] || stack(i).side == side || !stack(i).rangedReady)
			continue;
		counted[i] = true;

		const Stack & e = stack(i);
		if(!e.shootsWhenBlocked)
		{
			bool blockedByOthers = false;
			for(const Hex body : bodyHexes(e, e.position))
				for(int d = 0; d < 6; ++d)
				{
					const Hex h = neighbour(body, d);
					const int other = h == NO_HEX ? -1 : model.field.stackAt(h);
					if(other >= 0 && other != mover && stack(other).side != e.controller())
						blockedByOthers = true;
				}
			if(blockedByOthers)
				continue;
		}

		const float difference = model.perHeadValue(ctx, e, true) - model.perHeadValue(ctx, e, false);
		result += std::max(1, static_cast<int>(difference * static_cast<float>(hitsOf(i, ctx)) / static_cast<float>(e.hp)));
	}
	return result;
}

int BattleDecider::hexScore(const Context & ctx, int mover, int enemy, Hex hex, const ThreatMap & threat)
{
	const Stack & s = stack(mover);
	const Stack & e = stack(enemy);
	int score = worstOfBody(s, hex, threat);
	if(easyComputer(s.controller()))
		return score;

	std::vector<bool> counted(model.size(), false);
	score += blockValue(ctx, mover, hex, counted);
	if(s.wide)
		score += blockValue(ctx, mover, s.front(hex), counted);

	const std::vector<Hex> enemyHexes = bodyHexes(e, e.position);
	const int troops = (hitsOf(mover, ctx) + s.hp - 1) / s.hp;
	const int ownSide = realSide.value_or(s.side);
	if(s.allAroundAttack || s.threeHeadedAttack)
		score += headBonus(ctx, ownSide, mover, hex, enemy, enemyHexes, troops);
	if(s.breathAttack)
		score += breathBonus(ctx, ownSide, mover, hex, enemy, enemyHexes, troops);

	if((e.allAroundAttack || e.threeHeadedAttack || e.breathAttack) && model.strikesBack(e, s))
	{
		const int enemyHits = hitsOf(enemy, ctx);
		const int damage = model.damageFromHits(mover, hitsOf(mover, ctx), enemy, false, 0);
		int after = (std::max(0, enemyHits - damage) + e.hp - 1) / e.hp;
		after = std::max(after, 0);
		const std::vector<Hex> moverHexes = bodyHexes(s, hex);
		// a destroyed enemy still counts with a minimal damage per victim
		if(e.breathAttack)
			score -= breathBonus(ctx, e.side, enemy, e.position, mover, moverHexes, after);
		else
			score -= headBonus(ctx, e.side, enemy, e.position, mover, moverHexes, after);
	}
	return score;
}

std::optional<BattleDecider::AttackHex> BattleDecider::chooseAttackHex(const Context & ctx, int mover, int enemy, const CombatPath & path, const ThreatMap & threat)
{
	const Stack & s = stack(mover);
	const Stack & e = stack(enemy);
	const std::vector<Hex> enemyHexes = bodyHexes(e, e.position);
	const bool preferLongPath = s.charger && !easyComputer(s.controller());

	std::optional<AttackHex> best;
	for(const Hex hex : attackPositions(mover, enemy))
	{
		if(!path.canStop(hex) || strikeDirection(s, hex, enemyHexes) < 0)
			continue;

		AttackHex candidate;
		candidate.hex = hex;
		candidate.cost = path.cost[hex];
		if(s.speed <= 0)
			candidate.turn = hex == s.position ? 1 : UNREACHABLE_TURN;
		else
		{
			const bool moat = !s.flyer && !s.ignoresSlowing && model.field.moat.test(hex);
			candidate.turn = std::max(1, (candidate.cost + s.speed - 1) / s.speed + (moat ? 1 : 0));
		}
		candidate.score = hexScore(ctx, mover, enemy, hex, threat);

		bool better = !best;
		if(best)
		{
			if(candidate.turn != best->turn)
				better = candidate.turn < best->turn;
			else if(candidate.score != best->score)
				better = candidate.score > best->score;
			else if(candidate.cost != best->cost)
				better = preferLongPath ? candidate.cost > best->cost : candidate.cost < best->cost;
		}
		if(better)
			best = candidate;
	}
	return best;
}

int BattleDecider::retaliationGift(const Context & ctx, int mover, int enemy, int side)
{
	const Stack & e = stack(enemy);
	if(e.petrified || e.retaliations != 1)
		return 0;

	const int remaining = hitsOf(enemy, ctx) - model.damageFromHits(mover, hitsOf(mover, ctx), enemy, false, 0);
	if(remaining <= 0)
		return 0;

	int sum = 0;
	int largestOther = 0;
	for(int i = 0; i < model.size(); ++i)
	{
		const Stack & a = stack(i);
		const TargetInfo & info = model.field.targets.at(i);
		if(i == mover || a.side != side || !a.alive() || a.isTower() || info.reachable.empty() || !info.reachable[enemy])
			continue;

		const int damage = std::min(remaining, model.damageFromHits(i, hitsOf(i, ctx), enemy, false, 0));
		const float perHead = model.perHeadValue(ctx, e, false);
		int extra = 0;
		if(ctx.bodyCount)
			extra = static_cast<int>(static_cast<float>((damage + remaining % e.hp) / e.hp) * perHead) - info.gain;
		else
			extra = static_cast<int>(static_cast<float>(damage) * perHead / static_cast<float>(e.hp)) - info.gain;

		if(info.target == enemy)
			sum += std::max(0, extra);
		else
			largestOther = std::max(largestOther, extra);
	}
	return sum + largestOther;
}

bool BattleDecider::rangedAdvantage(int side, const Context & ctx)
{
	const auto force = [&](int of)
	{
		long long total = 0;
		int army = 0;
		for(int i = 0; i < model.size(); ++i)
		{
			const Stack & s = stack(i);
			if(s.side != of || s.isTower() || !s.alive() || s.attacksDisabled())
				continue;
			const int worth = model.stackWorth(ctx, s);
			army += worth;
			if(s.canShoot)
				total += worth;
		}
		total += model.rules.heroSpellForce(of, army);

		const Siege & siege = model.field.siege;
		if(of == DEFENDER && siege.active)
		{
			const int archers = 4 + siege.buildings;
			if((siege.citadel || siege.castle) && siege.keep > 0)
				total += static_cast<long long>(siege.archerValue) * archers;
			if(siege.castle)
			{
				for(const int tower : {siege.upperTower, siege.lowerTower})
					if(tower > 0)
						total += static_cast<long long>(siege.archerValue) * ((archers + 1) / 2);
			}
		}
		return total;
	};

	return force(side) > force(1 - side);
}

bool BattleDecider::holdCastle(int side, const Context & ctx)
{
	const Siege & siege = model.field.siege;
	if(side != DEFENDER || !siege.active)
		return false;

	const std::array<int, 5> strength = {siege.wall[0], siege.wall[1], siege.gate, siege.wall[2], siege.wall[3]};
	for(size_t i = 0; i < strength.size(); ++i)
		if(strength[i] <= 0 && model.field.stackAt(Siege::BREACH_HEXES[i]) < 0)
			return false;

	for(const auto & s : model.field.stacks)
		if(s.side == side && s.alive() && !s.isTower() && !inCastle(s.position))
			return false;

	return rangedAdvantage(side, ctx);
}

Decision BattleDecider::advance(int mover, Hex goal, const ThreatMap * threat, bool mayWait)
{
	const Stack & s = stack(mover);
	Decision defend;
	defend.kind = Decision::Kind::DEFEND;
	if(s.bound || s.speed <= 0)
		return defend;

	const bool placing = model.field.tactics;
	const int speed = placing ? 1000 : s.speed;
	const CombatPath path = model.searchPaths(mover, speed, placing ? 1000 : 127);
	const std::vector<Hex> way = path.pathTo(goal);
	if(way.empty())
		return defend;

	const int length = static_cast<int>(way.size());
	int range = placing ? length : std::min(length, speed);
	if(!placing && !s.flyer)
	{
		for(int i = 0; i < range; ++i)
		{
			if(path.canStop(way[i]) && bodyInMoat(s, way[i], model.field.moat))
			{
				range = i + 1;
				break;
			}
		}
	}
	const int freePart = placing ? length : 1 + (length - 1) % speed;

	const int side = s.controller();
	const bool waiting = mayWait && threat && !placing && !model.field.waitingPhase && hardSide(side);
	const auto danger = [&](Hex h) { return threat ? worstOfBody(s, h, *threat) : 0; };

	Hex stop = waiting ? s.position : NO_HEX;
	for(int i = 0; i < range; ++i)
	{
		const Hex h = way[i];
		if(!path.canStop(h))
			continue;
		if(placing && !model.field.placementZone.test(h))
			continue;

		const bool notWorse = stop == NO_HEX || danger(h) >= danger(stop);
		const bool free = i < freePart;
		if(free ? (!waiting || notWorse) : notWorse)
			stop = h;
	}

	Decision result;
	if(stop == NO_HEX)
		return defend;
	if(waiting && (stop == s.position || (stop != way[range - 1] && danger(stop) >= danger(s.position))))
	{
		result.kind = Decision::Kind::WAIT;
		return result;
	}
	result.kind = Decision::Kind::MOVE;
	result.hex = stop;
	return result;
}

std::optional<Decision> BattleDecider::guardShooter(int mover, int side, const Context & ctx, const CombatPath & path)
{
	const Stack & s = stack(mover);

	struct Client
	{
		Hex guard = NO_HEX;
		int time = 0;
		int weight = 0;
	};
	std::optional<Client> chosen;
	Hex lastGuard = NO_HEX;

	for(int c = 0; c < model.size(); ++c)
	{
		const Stack & client = stack(c);
		if(c == mover || client.side != side || !client.alive() || client.isTower() || client.machine == Machine::CATAPULT)
			continue;
		if(!client.canShoot || client.noMeleePenalty)
			continue;

		Client candidate;
		int bestCover = 0;
		int bestForward = 0;
		int openSides = 0;
		for(const int direction : contactRing(client.wide))
		{
			const Hex contact = contactHex(client.position, client.wide, client.side, direction);
			if(contact == NO_HEX)
				continue;
			const int occupant = model.field.stackAt(contact);
			if(occupant < 0 || occupant == mover)
				++openSides;

			if(!path.canStop(contact))
				continue;

			const int time = model.field.tactics ? 1 : CombatModel::turns(path.cost[contact], s.speed);
			const Hex front = s.front(contact);
			bool coversTwo = false;
			if(front != NO_HEX)
				for(const int other : contactRing(client.wide))
					if(contactHex(client.position, client.wide, client.side, other) == front)
						coversTwo = true;
			const int cover = coversTwo ? 2 : 1;
			const int position = column(contact) * 2 + (row(contact) % 2 == 0 ? 1 : 0);
			const int forward = client.side == ATTACKER ? position : -position;

			const bool better = candidate.guard == NO_HEX || time < candidate.time
				|| (time == candidate.time && (cover > bestCover || (cover == bestCover && forward >= bestForward)));
			if(better)
			{
				candidate.guard = contact;
				candidate.time = time;
				bestCover = cover;
				bestForward = forward;
			}
		}
		lastGuard = candidate.guard;
		if(candidate.guard == NO_HEX)
			continue;

		candidate.weight = model.stackWorth(ctx, client) / std::max(1, openSides);
		if(!chosen || candidate.time < chosen->time || (candidate.time == chosen->time && candidate.weight >= chosen->weight))
			chosen = candidate;
	}

	if(!chosen)
		return std::nullopt;

	// the original tests the guard hex of the last client examined
	if(s.position == lastGuard)
	{
		Decision result;
		result.kind = Decision::Kind::DEFEND;
		return result;
	}
	return advance(mover, chosen->guard, nullptr, false);
}

std::optional<Decision> BattleDecider::runFromDanger(int mover, int side, const CombatPath & path, const ThreatMap & threat)
{
	const Stack & s = stack(mover);
	if(!hardSide(side))
		return std::nullopt;

	const int current = worstOfBody(s, s.position, threat);
	if(current >= 0 || s.incapacitated || s.bound)
		return std::nullopt;

	Hex best = s.position;
	int bestValue = current;
	int bestCost = 0;
	for(Hex h = 0; h < FIELD_SIZE; ++h)
	{
		if(!path.canStop(h) || path.cost[h] > s.speed)
			continue;
		const int value = worstOfBody(s, h, threat);
		if(value > bestValue || (value == bestValue && path.cost[h] <= bestCost))
		{
			best = h;
			bestValue = value;
			bestCost = path.cost[h];
		}
	}
	if(best == s.position)
		return std::nullopt;
	return advance(mover, best, &threat, false);
}

std::optional<Decision> BattleDecider::creatureSpell(int mover, const Context & ctx, int valueToBeat)
{
	if(!creatureSpells || ctx.forecast || model.field.tactics || teleport)
		return std::nullopt;
	return creatureSpells->choose(mover, valueToBeat);
}

Decision BattleDecider::fallback(int mover, const Context & ctx, int score)
{
	if(const auto cast = creatureSpell(mover, ctx, score))
		return *cast;

	const Stack & s = stack(mover);
	Decision result;
	const bool defends = model.field.waitingPhase
		|| (model.field.computer.at(s.controller()) && model.field.difficulty < Difficulty::HARD);
	result.kind = defends ? Decision::Kind::DEFEND : Decision::Kind::WAIT;
	return result;
}

CombatPath BattleDecider::teleportPaths(int mover) const
{
	const Stack & s = stack(mover);
	CombatPath path;
	for(const Hex h : *teleport)
	{
		if(!playable(h) || h == s.position)
			continue;
		path.visited.set(h);
		path.numbered.set(h);
		path.cost[h] = 1;
	}
	for(const auto & e : model.field.stacks)
	{
		if(e.side == s.controller() || !e.alive() || e.position == NO_HEX)
			continue;
		for(const Hex h : *teleport)
		{
			for(const int direction : contactRing(s.wide))
			{
				const Hex contact = contactHex(h, s.wide, s.side, direction);
				if(contact != NO_HEX && h != s.position && e.occupies(contact))
				{
					path.numbered.set(e.position);
					path.cost[e.position] = 1;
				}
			}
		}
	}
	return path;
}

Decision BattleDecider::meleeTurn(int mover)
{
	return melee(mover, model.context(stack(mover).controller()));
}

Decision BattleDecider::teleportTrial(int mover, const std::vector<Hex> & destinations)
{
	teleport = destinations;
	const Decision result = meleeTurn(mover);
	teleport.reset();
	return result;
}

Decision BattleDecider::melee(int mover, const Context & ctx)
{
	const Stack & s = stack(mover);
	const int side = s.controller();
	const bool placing = model.field.tactics;

	model.assignTargets(side, mover, true, ctx);
	std::vector<int> dangerous;
	const ThreatMap threat = threatMap(mover, ctx, dangerous);
	const CombatPath path = teleport ? teleportPaths(mover)
		: model.searchPaths(mover, placing ? 1000 : s.speed, s.incapacitated ? 0 : (placing ? 1000 : 127));
	const bool held = holdCastle(side, ctx);

	struct Candidate
	{
		int enemy = -1;
		AttackHex hex;
		int value = 0;
		int share = 0;
		int hexShare = 0;
		bool blocking = false;
	};
	std::optional<Candidate> winner;

	for(int i = 0; i < model.size(); ++i)
	{
		const Stack & e = stack(i);
		if(e.side == side || !e.alive() || e.isTower() || e.position == NO_HEX || i == mover)
			continue;
		if(ctx.forecast && CombatModel::hits(e, true) == 0)
			continue;
		if((s.bound || s.speed == 0) && path.enemyCost(e.position, e.front()) > 0)
			continue;
		if(held && !inCastle(e.position) && (e.front() == NO_HEX || !inCastle(e.front())))
			continue;
		const auto hex = chooseAttackHex(ctx, mover, i, path, threat);
		if(!hex)
			continue;

		const int reach = path.enemyCost(e.position, e.front());
		int gain = 0;
		if(!s.attacksDisabled())
		{
			gain = model.attackEffect(ctx, mover, i, false, hex->turn == 1 ? hex->cost : 0);
			const bool multiHeaded = s.allAroundAttack || s.threeHeadedAttack;
			if(reach >= 0 && reach <= s.speed && !multiHeaded && hardSide(side))
				gain += retaliationGift(ctx, mover, i, side);
		}

		int raw = 0;
		bool blocking = false;
		if(hex->score <= 0 || s.summoned || easyComputer(side))
			raw = gain + hex->score;
		else if(s.harpy)
		{
			raw = std::max(gain, hex->score);
			blocking = gain < hex->score;
		}
		else if(gain < 0 && rangedAdvantage(side, ctx))
		{
			raw = hex->score;
			blocking = true;
		}
		else
			raw = gain + hex->score;

		if(raw < 0 && hex->score < threat.at(hex->hex) && !easyComputer(side))
			continue;

		const int factor = random.range(model.field.tuning.meleeRandomLow, model.field.tuning.meleeRandomHigh);
		Candidate candidate;
		candidate.enemy = i;
		candidate.hex = *hex;
		candidate.value = static_cast<int>(static_cast<long long>(raw) * factor / 100);
		candidate.share = candidate.value / hex->turn;
		candidate.hexShare = static_cast<int>(static_cast<long long>(hex->score) * factor / (static_cast<long long>(hex->turn) * 100));
		candidate.blocking = blocking;

		bool wins = !winner;
		if(winner)
		{
			const Stack & holder = stack(winner->enemy);
			if(e.incapacitated != holder.incapacitated)
				wins = !e.incapacitated;
			else if(candidate.hex.turn != winner->hex.turn)
				wins = candidate.hex.turn < winner->hex.turn;
			// the holder enters with its value per turn, the challenger with its full value
			else if(winner->share != candidate.value)
				wins = candidate.value > winner->share;
			else if(e.topDamage != holder.topDamage)
				wins = e.topDamage > holder.topDamage;
			else if(candidate.hex.cost != winner->hex.cost)
				wins = candidate.hex.cost < winner->hex.cost;
			else
				wins = true;
		}
		if(wins)
			winner = candidate;
	}

	int score = winner ? std::max(winner->share, winner->hexShare) : 0;

	if(teleport)
	{
		Decision result;
		result.score = score;
		result.kind = Decision::Kind::DEFEND;
		if(winner && score >= 0)
		{
			result.kind = Decision::Kind::ATTACK;
			result.target = winner->enemy;
			result.hex = winner->hex.hex;
		}
		return result;
	}

	if(const auto cast = creatureSpell(mover, ctx, score))
		return *cast;

	const auto moveTo = [&](const Candidate & target, int moveScore)
	{
		if(s.position == target.hex.hex)
			return fallback(mover, ctx, moveScore);
		Decision result = advance(mover, target.hex.hex, &threat, !ctx.forecast && target.hex.turn > 1);
		result.score = moveScore;
		return result;
	};

	if(winner && winner->blocking)
		return moveTo(*winner, winner->hexShare);

	const bool siegeAttacker = model.field.siege.active && side == ATTACKER;
	if(!winner && siegeAttacker)
	{
		const CombatPath longRange = model.searchPaths(mover, s.speed, 127);
		for(Hex h = WALL_HEXES[row(s.position)]; column(h) > column(s.position); --h)
		{
			if(!longRange.canStop(h) || bodyInMoat(s, h, model.field.moat))
				continue;
			return advance(mover, h, &threat, false);
		}
		Decision result;
		result.kind = Decision::Kind::DEFEND;
		return result;
	}

	const bool poor = !winner || (winner->share < 0 && winner->share < winner->hexShare);
	if(poor && !s.summoned && !easyComputer(side) && rangedAdvantage(side, ctx))
	{
		score = 0;
		if(!ctx.forecast && splashValue(mover, ctx, dangerous) == 0)
			if(const auto guard = guardShooter(mover, side, ctx, path))
				return *guard;
		if(!winner)
		{
			if(!ctx.forecast)
				if(const auto run = runFromDanger(mover, side, path, threat))
					return *run;
			return fallback(mover, ctx, score);
		}
	}

	if(!winner)
		return fallback(mover, ctx, 0);

	score = winner->share;
	if(winner->hex.turn > 1 || placing)
		return moveTo(*winner, score);

	Decision result;
	result.kind = Decision::Kind::ATTACK;
	result.target = winner->enemy;
	result.hex = winner->hex.hex;
	result.score = score;
	result.cost = winner->hex.cost;
	result.reach = path.enemyCost(stack(winner->enemy).position, stack(winner->enemy).front());
	return result;
}

}
