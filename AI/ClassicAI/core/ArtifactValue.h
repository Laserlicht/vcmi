/*
 * ArtifactValue.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <vector>

namespace classicai
{

enum class ArtifactEffect
{
	MIGHT,
	POWER,
	KNOWLEDGE,
	DURATION,
	MORALE,
	LUCK,
	COMBAT,
	SHOOTERS,
	MOVEMENT,
	SCOUTING,
	CASTER,
	NECROMANCY,
	UNDEAD_CLOAK,
	ANTI_MAGIC,
	ANTI_MAGIC_PARTIAL,
	NO_MORALE,
	NO_LUCK,
	ELIXIR,
	BALLISTA,
	AMMO_CART,
	FIRST_AID_TENT,
	/// Value computed by the caller: spells, income, creature growth and troops
	GIVEN
};

struct ArtifactEffectValue
{
	ArtifactEffect effect = ArtifactEffect::GIVEN;
	int value = 0;
};

/// What the values of artifacts depend on
struct ArtifactHero
{
	long long army = 0; ///< army value
	long long shooters = 0; ///< army value of the shooters
	long long ammoUse = 0; ///< sum of AI value times count of the shooters
	int spellPower = 0; ///< value of one point of spell power
	int knowledge = 0; ///< value of one point of knowledge
	int duration = 0; ///< value of one round of spell duration
	int power = 0; ///< primary skill
	int ownMorale = 0;
	int ownLuck = 0;
	bool wisdom = false;
	int dailyMovement = 0;
	bool necromancer = false;
	double necromancyShare = 0;
	int undeadSkeletonValue = 1;
	int undeadRaisedValue = 1; ///< AI value of the creature raised with the cloak
	int attack = 0;
	int artillery = 0;
	int skillSum = 0;
	long long tentBestValue = 0; ///< value the First Aid Tent can save
};

/// Sum of the effects of an artifact for a hero.
/// `worn`: the hero already benefits. `exact`: primary skills, morale, luck and spells are counted elsewhere.
int artifactValue(const std::vector<ArtifactEffectValue> & effects, const ArtifactHero & hero, bool worn, bool exact);

}
