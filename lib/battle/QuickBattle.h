/*
 * QuickBattle.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <array>
#include <functional>
#include <vector>

// exported from the library; tests compile the model on their own
#ifndef DLL_LINKAGE
#define DLL_LINKAGE
#endif

/// Abstract battle model without hexes: every stack is a pool of value that melts under attacks.
/// Free of game types, so that the server, any computer player and tests can use it.
namespace quickbattle
{

struct Stack
{
	int slot = 0;
	int creature = 0; ///< identifier of the creature in the game
	int count = 0;
	int originalCount = 0;
	int hitPoints = 1; ///< of the creature, without hero bonuses
	int bonusHitPoints = 0; ///< from the hero
	int fightRating = 0;
	int aiValue = 0;
	int speed = 0; ///< effective speed
	bool shooter = false;
	bool noMeleePenalty = false;
	bool doubleShot = false;
	bool flyer = false;
	bool ignoresWallPenalty = false; ///< shoots over walls without loss
	bool familiar = false; ///< gives its hero a share of the mana of enemy spells

	// filled by the model
	int value = 1;
	int total = 0;
	float perHit = 1;
	int band = 0;
	float meleeRate = 0.2f;
	float finalRate = 1.0f;
	float rangedRate = 0.0f;
};

enum class SpellKind
{
	UNUSED,
	DAMAGE,
	CHAIN,
	AREA, ///< hits `extraTargets` neighbouring stacks as well
	MASS_DAMAGE,
	ENCHANTMENT,
	DISPEL,
	RAISE ///< Resurrection and Animate Dead
};

struct Spell
{
	int id = 0; ///< spells are tried in ascending order
	SpellKind kind = SpellKind::UNUSED;
	int level = 1;
	int cost = 0;
	int base = 0; ///< damage or healed health with the spell power of the hero
	int aiValue = 0; ///< at the mastery of the hero, percent
	int duration = 0;
	int alignment = 0;
	int extraTargets = 0;
	bool mass = false; ///< affects all stacks at this mastery
	bool firstRoundOnly = false;
	bool needsEnemyCaster = false; ///< useless if the enemy cannot cast
	int mastery = 0;
	int heroBonus = 0; ///< added to the healed health by a speciality
	double heroDamageFactor = 1.0; ///< school orb and Sorcery
	/// success chance and creature modifiers by side (0 own, 1 enemy) and stack of the sorted army
	std::function<double(int side, int creature)> work;
	std::function<double(int creature)> damageFactor;
};

struct Hero
{
	bool present = false;
	int attack = 0;
	int defense = 0;
	int tactics = 0;
	float archery = 0; ///< bonus of the Archery skill, 0 without it
	int ballistics = 0;
	bool knowsEarthquake = false;
	int mana = 0;
	std::vector<Spell> spells; ///< combat spells, empty without a spell book or if casting is impossible
};

enum class Walls
{
	NONE,
	FORT,
	CITADEL,
	CASTLE
};

struct Side
{
	Hero hero;
	std::vector<Stack> stacks;
	double modifier = 1.0;
	Walls walls = Walls::NONE; ///< only for the attacker of a town

	int total = 0; ///< sideTotal of the model
};

constexpr int ATTACKER = 0;
constexpr int DEFENDER = 1;

struct Battle
{
	std::array<Side, 2> sides;
};

/// Fills the values of the stacks, sorts them by ascending value and sets the side totals
DLL_LINKAGE void setUp(Battle & battle);

/// Fights the battle; afterwards the counts of the stacks and the mana of the heroes are the result
DLL_LINKAGE void resolve(Battle & battle);

/// Whether the attacker is left standing
DLL_LINKAGE bool attackerWins(const Battle & battle);

struct ValueInput
{
	double experienceRate = 0; ///< value of one experience point for the hero
	double learningFactor = 1.0;
	double hostility = 0; ///< bonus for hurting the owner of the enemy
	long long objectives = 0;
	/// AI value of the creatures raised by necromancy after winning against the enemy army
	std::function<long long(const Side & enemyBefore)> raised;
};

constexpr int DEFEAT = -1000000000;
constexpr int DEFEAT_CUTOFF = -500000000;

/// "Should I attack?" in the currency of the adventure map; `battle` is given before setUp
DLL_LINKAGE int battleValue(Battle battle, const ValueInput & input);

// ---- army order before a battle -------------------------------------------------------------

struct ArmyStack
{
	int creature = -1; ///< -1 for an empty slot
	int count = 0;
	int aiValue = 0;
	int speed = 0;
	bool shooter = false;
};

using Army = std::array<ArmyStack, 7>;

struct ArmyOperation
{
	enum class Kind
	{
		MERGE, ///< all of `from` into `to`
		SPLIT, ///< `count` creatures of `from` into the empty slot `to`
		SWAP
	};
	Kind kind = Kind::SWAP;
	int from = 0;
	int to = 0;
	int count = 0;
};

struct ArrangeInput
{
	double ownStrength = 1.0; ///< sqrt((1+0.05 attack)(1+0.05 defense)) of the own hero
	double enemyStrength = 1.0;
	Army enemy;
};

/// Merges equal stacks, splits against the enemy army and places shooters apart.
/// Returns the operations in the order they have to be done; `army` is left as they result.
DLL_LINKAGE std::vector<ArmyOperation> arrangeArmy(Army & army, const ArrangeInput & input);

}
