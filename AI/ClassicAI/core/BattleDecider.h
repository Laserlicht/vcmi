/*
 * BattleDecider.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "CombatModel.h"
#include "Random.h"

#include <optional>

namespace classicai
{

struct Decision
{
	enum class Kind
	{
		NONE, ///< finished without action
		DEFEND,
		WAIT,
		MOVE,
		ATTACK,
		SHOOT,
		SHOOT_WALL,
		HEAL,
		CAST ///< creature spell
	};

	Kind kind = Kind::NONE;
	int target = -1; ///< stack index
	Hex hex = NO_HEX; ///< destination, position to attack from, or aimed hex
	int wall = -1; ///< index of Siege::wall, or 4 gate, 5 keep, 6 upper tower, 7 lower tower
	int score = 0;
	int cost = 0; ///< path cost of the position to attack from
	int reach = -1; ///< path cost at which the target was reached
	int spell = -1; ///< identifier of a creature spell
};

/// Facts about the hero of the acting side that decide about a retreat
struct RetreatInfo
{
	bool hasHero = false;
	bool shackles = false; ///< either hero wields the Shackles of War
	bool mustNotLose = false; ///< the victory condition "defeat hero" names this hero
	int townsWithTavern = 0;
	bool onlyTownBesieged = false; ///< defends, and the only town with a tavern is under siege
	bool defendsTownWithoutTunnel = false;
	long long artifactValue = 0;
	long long experience = 0;
	long long ransom = 0;
	long long gold = 0;
};

/// Value of standing on a hex for the active stack, normally 0 or negative
using ThreatMap = std::array<int, FIELD_SIZE>;

/// Spells cast by creatures instead of an ordinary action
class ICreatureSpells
{
public:
	virtual ~ICreatureSpells() = default;
	/// Cast that beats the value of the best ordinary action
	virtual std::optional<Decision> choose(int mover, int valueToBeat) = 0;
};

/// Decisions of the battle AI for one active stack (chapters "shooters and melee")
class BattleDecider
{
public:
	BattleDecider(CombatModel & model, IRandom & random) : model(model), random(random) {}

	/// Decision for an active stack: machine routines, shooter or melee
	Decision decide(int mover);

	void useCreatureSpells(ICreatureSpells * spells) { creatureSpells = spells; }

	/// Score of a melee turn with the current board
	Decision meleeTurn(int mover);
	/// Score of a melee turn if the mover could be teleported to the given hexes first
	Decision teleportTrial(int mover, const std::vector<Hex> & destinations);

	Decision shooter(int mover, const Context & ctx);
	Decision melee(int mover, const Context & ctx);
	Decision placement(int mover);

	Decision tower(int mover);
	Decision firstAidTent(int mover);
	Decision catapult(int mover, bool ballistics);

	/// Moves toward a goal and stops before dangerous hexes
	Decision advance(int mover, Hex goal, const ThreatMap * threat, bool mayWait);

	ThreatMap threatMap(int mover, const Context & ctx, std::vector<int> & dangerous);
	/// Predicts damage for the rest of the round
	void lookAhead(int side, bool bothSides);
	bool shouldRetreat(int side, const RetreatInfo & info);
	bool siegeHopeless(int side) const;

	bool rangedAdvantage(int side, const Context & ctx);
	bool holdCastle(int side, const Context & ctx);

private:
	CombatModel & model;
	IRandom & random;
	std::optional<int> realSide; ///< acting side of the real turn while looking ahead
	std::optional<std::vector<Hex>> teleport; ///< destinations of a teleport trial
	ICreatureSpells * creatureSpells = nullptr;

	CombatPath teleportPaths(int mover) const;
	std::optional<Decision> creatureSpell(int mover, const Context & ctx, int valueToBeat);

	int playOwn(const std::vector<int> & order, int first, int side);
	void forecastMelee(const Context & ctx, int attacker, const Decision & decision);

	struct AttackHex
	{
		Hex hex = NO_HEX;
		int score = 0;
		int turn = 0;
		int cost = 0;
	};

	Battlefield & field() { return model.field; }
	const Stack & stack(int index) const { return model.field.stacks.at(index); }
	bool easyComputer(int side) const;
	bool hardSide(int side) const;
	int hitsOf(int index, const Context & ctx) const { return CombatModel::hits(stack(index), ctx.forecast); }

	int splashValue(int mover, const Context & ctx, const std::vector<int> & dangerous);
	int shotDivisor(int attacker, int defender, const Context & ctx) const;
	int shotValue(int attacker, int defender, const Context & ctx) const;
	Decision bestShot(int mover, int side, const Context & ctx);
	std::optional<int> wallTarget(int mover, int side, const Context & ctx, int shotValue);
	int randomWeakestWall();

	std::vector<Hex> attackPositions(int mover, int enemy) const;
	int strikeDirection(const Stack & striker, Hex from, const std::vector<Hex> & targetHexes) const;
	int headBonus(const Context & ctx, int ownSide, int striker, Hex from, int target, const std::vector<Hex> & targetHexes, int troops);
	int breathBonus(const Context & ctx, int ownSide, int striker, Hex from, int target, const std::vector<Hex> & targetHexes, int troops);
	int blockValue(const Context & ctx, int mover, Hex hex, std::vector<bool> & counted);
	int hexScore(const Context & ctx, int mover, int enemy, Hex hex, const ThreatMap & threat);
	std::optional<AttackHex> chooseAttackHex(const Context & ctx, int mover, int enemy, const CombatPath & path, const ThreatMap & threat);
	int retaliationGift(const Context & ctx, int mover, int enemy, int side);

	std::optional<Decision> guardShooter(int mover, int side, const Context & ctx, const CombatPath & path);
	std::optional<Decision> runFromDanger(int mover, int side, const CombatPath & path, const ThreatMap & threat);
	Decision fallback(int mover, const Context & ctx, int score);
};

}
