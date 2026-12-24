/*
 * Battle.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "Hex.h"

#include <bitset>
#include <vector>

namespace classicai
{

enum class Difficulty
{
	EASY,
	NORMAL,
	HARD,
	EXPERT,
	IMPOSSIBLE
};

enum class Machine
{
	NONE,
	CATAPULT,
	BALLISTA,
	FIRST_AID_TENT,
	AMMO_CART,
	ARROW_TOWER
};

/// Parameters of the specification that may be changed by configuration
struct Tuning
{
	int meleeRandomLow = 75;
	int meleeRandomHigh = 100;
	int spellRandomLow = 75;
	int spellRandomHigh = 100;
	int plentyOfCasts = 7;
	int normalRetreatSkipChance = 50;
	int retreatArtifactLimit = 1000;
	int retreatExperienceLimit = 2000;
	int heroPrice = 2500;
	double retreatThreshold = 0.16;
	double retreatPerDifficulty = 0.015;
	double retreatAttackerDeduction = 0.06;
	int genieSkipChance = 30;
	int incapacitatedDivisor = 10;
	int turnLimit = 5;
	int wallPreference = 3;
};

struct Stack
{
	int id = -1; ///< identifier of the unit in the game
	int side = ATTACKER; ///< side of the owner
	int slot = 0;

	int count = 0;
	int originalCount = 0;
	int hp = 1; ///< hit points per creature
	int topDamage = 0; ///< damage taken by the wounded top creature
	int forecastDamage = 0;

	Hex position = NO_HEX;
	bool wide = false;
	bool flyer = false;
	bool ignoresSlowing = false;
	bool shooter = false; ///< shooter by nature
	bool noMeleePenalty = false;
	bool strikesTwice = false;
	bool allAroundAttack = false;
	bool threeHeadedAttack = false;
	bool breathAttack = false;
	bool areaShot = false;
	bool wallBreaker = false; ///< may shoot at walls like a Cyclops
	bool noRetaliation = false; ///< enemies cannot retaliate
	bool harpy = false; ///< returns after striking
	bool charger = false; ///< Cavalier and Champion
	bool undead = false;
	bool fireImmune = false;
	bool clone = false;
	bool summoned = false;

	Machine machine = Machine::NONE;

	int speed = 0; ///< present speed
	int fightValue = 0;
	int aiValue = 0;
	int tier = 1;
	int slayerLevel = -1; ///< Slayer mastery needed to affect this creature, -1 if Slayer never does
	int tableAttack = 0;
	int tableDefense = 0;
	int minDamage = 0;
	int maxDamage = 0;
	double averageDamage = 0; ///< with bless and curse applied
	int attackMelee = 0; ///< adjusted skill without a target
	int attackRanged = 0;
	int defense = 0; ///< adjusted skill without an attacker
	float reductionMelee = 1.0f; ///< product of the damage reductions of this defender
	float reductionRanged = 1.0f;
	float fireShield = 0.0f; ///< share of a melee hit burnt back

	int retaliations = 1;
	int artilleryLevel = -1; ///< Ballista only: Artillery of the controlling hero, -1 without a hero

	bool canShoot = false; ///< shooting is possible now
	bool rangedReady = false; ///< could shoot if no enemy was adjacent
	bool shootsWhenBlocked = false;
	bool incapacitated = false;
	bool longDisabled = false; ///< blinded or petrified for more than one round
	bool petrified = false;
	bool hypnotised = false;
	bool berserk = false;
	bool bound = false;
	bool hasActed = false;
	bool waited = false;

	bool alive() const { return count > 0; }
	bool isSiegeWeapon() const { return machine != Machine::NONE; }
	bool isTower() const { return machine == Machine::ARROW_TOWER; }
	int controller() const { return hypnotised ? 1 - side : side; }
	bool attacksDisabled() const { return incapacitated || !alive() || machine == Machine::FIRST_AID_TENT || machine == Machine::AMMO_CART; }
	/// Front hex of a wide stack at the given position, NO_HEX for a single-hex stack
	Hex front(Hex base) const { return wide ? frontHex(base, side) : NO_HEX; }
	Hex front() const { return front(position); }
	bool occupies(Hex h) const { return h != NO_HEX && (h == position || h == front()); }
};

/// Expected victim of a stack, see assignTargets
struct TargetInfo
{
	int target = -1; ///< index in Battlefield::stacks
	int gain = 0;
	int distance = 0;
	std::vector<bool> reachable; ///< by stack index: can be struck this turn
};

/// Walls of a besieged town, in the order upper, mid-upper, mid-lower, lower
struct Siege
{
	static constexpr std::array<Hex, 4> WALL_AIM_HEXES = {29, 62, 130, 182};
	/// Entry hexes of the breach test: upper, mid-upper, gate, mid-lower, lower
	static constexpr std::array<Hex, 5> BREACH_HEXES = {29, 78, 96, 130, 182};

	bool active = false; ///< battle at a town with fortifications
	std::array<int, 4> wall = {0, 0, 0, 0}; ///< remaining strength
	int gate = 0;
	int keep = 0;
	int upperTower = 0;
	int lowerTower = 0;
	bool citadel = false;
	bool castle = false;
	int archerValue = 0; ///< AI value of the basic archer of the town
	int buildings = 0;
	int moatDamage = 0; ///< 0 if there is no active moat
	bool drawbridgeUp = false;
};

struct Battlefield
{
	std::vector<Stack> stacks;
	std::vector<TargetInfo> targets; ///< same indices as stacks

	Tuning tuning;
	Siege siege;
	std::vector<std::pair<Hex, int>> fireWalls; ///< hex and damage for the active stack
	std::bitset<FIELD_SIZE> moat; ///< hexes of the active moat
	std::bitset<FIELD_SIZE> placementZone;

	Difficulty difficulty = Difficulty::NORMAL;
	std::array<bool, 2> computer = {true, true};
	bool waitingPhase = false;
	bool tactics = false;

	int stackAt(Hex h) const
	{
		for(size_t i = 0; i < stacks.size(); ++i)
			if(stacks[i].alive() && stacks[i].occupies(h))
				return static_cast<int>(i);
		return -1;
	}
};

/// Game rules the AI asks the game about
class IBattleRules
{
public:
	virtual ~IBattleRules() = default;

	/// Average damage of one strike or shot by `troops` creatures, at least 1, not capped by the health of the defender
	virtual int damage(int attacker, int defender, bool ranged, int troops, int chargeDistance) const = 0;

	/// Largest expected damage of an affordable area spell of the enemy hero against the stack
	virtual int enemyAreaSpellDamage(int stack) const = 0;

	/// Worth of the best damage spell of the hero of a side against an army of the given worth, 0 if he cannot cast
	virtual int heroSpellForce(int side, int armyWorth) const = 0;

	/// Obstacles, walls and slowing hexes for the given stack. Stacks on the field are added by the caller.
	virtual void terrain(int stack, std::bitset<FIELD_SIZE> & blocked, std::bitset<FIELD_SIZE> & slowing) const = 0;
};

}
