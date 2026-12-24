/*
 * ArtifactValue.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "ArtifactValue.h"

#include "CombatModel.h"

#include <algorithm>
#include <cmath>

namespace classicai
{

int artifactValue(const std::vector<ArtifactEffectValue> & effects, const ArtifactHero & hero, bool worn, bool exact)
{
	long long total = 0;
	const double army = static_cast<double>(hero.army);

	for(const auto & [effect, n] : effects)
	{
		long long value = 0;
		switch(effect)
		{
		case ArtifactEffect::MIGHT:
			value = exact ? 0 : hero.army * n / 40;
			break;
		case ArtifactEffect::POWER:
			value = exact ? 0 : static_cast<long long>(hero.spellPower) * n;
			break;
		case ArtifactEffect::KNOWLEDGE:
			value = exact ? 0 : static_cast<long long>(hero.knowledge) * n;
			break;
		case ArtifactEffect::DURATION:
			value = exact ? 0 : static_cast<long long>(hero.duration) * n;
			break;
		case ArtifactEffect::MORALE:
			value = exact ? 0 : static_cast<long long>(moraleGain(hero.ownMorale - (worn ? n : 0), n) * army);
			break;
		case ArtifactEffect::LUCK:
			value = exact ? 0 : static_cast<long long>(luckGain(hero.ownLuck - (worn ? n : 0), n) * army);
			break;
		case ArtifactEffect::COMBAT:
			value = hero.army * n / 100;
			break;
		case ArtifactEffect::SHOOTERS:
			value = hero.shooters * n / 100;
			break;
		case ArtifactEffect::MOVEMENT:
			value = (hero.army + 2500) * n / 100;
			break;
		case ArtifactEffect::SCOUTING:
			value = static_cast<long long>(hero.dailyMovement) * n / 100;
			break;
		case ArtifactEffect::CASTER:
			value = hero.wisdom ? hero.army * n / 100 : 0;
			break;
		case ArtifactEffect::NECROMANCY:
		case ArtifactEffect::UNDEAD_CLOAK:
		{
			const bool cloak = effect == ArtifactEffect::UNDEAD_CLOAK;
			if(!hero.necromancer && !cloak)
				break;
			int room = static_cast<int>((1 - hero.necromancyShare) * 100);
			room = worn ? std::min(room, 0) + n : std::min(room, n);
			value = hero.army * std::max(0, room) / 250;
			if(cloak && hero.necromancer)
				value = value * (hero.undeadRaisedValue - hero.undeadSkeletonValue) / std::max(1, hero.undeadSkeletonValue);
			break;
		}
		case ArtifactEffect::ANTI_MAGIC:
			value = hero.army / 5 - (worn && !exact ? hero.power * 50 : 0);
			break;
		case ArtifactEffect::ANTI_MAGIC_PARTIAL:
			value = hero.army / 8 - (worn && !exact ? hero.power * 25 : 0);
			break;
		case ArtifactEffect::NO_MORALE:
		case ArtifactEffect::NO_LUCK:
		{
			const bool morale = effect == ArtifactEffect::NO_MORALE;
			const auto gain = morale ? moraleGain : luckGain;
			const int own = morale ? hero.ownMorale : hero.ownLuck;
			value = static_cast<long long>(army * gain(0, 2));
			if(!exact && own > 0)
				value += static_cast<long long>(army * gain(own, -own));
			break;
		}
		case ArtifactEffect::ELIXIR:
			value = hero.army / 8;
			break;
		case ArtifactEffect::BALLISTA:
		{
			long long shot = static_cast<long long>(500 * std::sqrt(hero.attack + 1));
			shot += shot * hero.artillery / 2;
			const long long side = hero.army * (hero.skillSum + 40) / 40;
			value = side + shot > 0 ? shot * side / (side + shot) : 0;
			break;
		}
		case ArtifactEffect::AMMO_CART:
			value = hero.ammoUse / 40;
			break;
		case ArtifactEffect::FIRST_AID_TENT:
			value = hero.tentBestValue;
			break;
		case ArtifactEffect::GIVEN:
			value = n;
			break;
		}
		total += value;
	}
	return static_cast<int>(std::clamp<long long>(total, -1000000000, 1000000000));
}

}
