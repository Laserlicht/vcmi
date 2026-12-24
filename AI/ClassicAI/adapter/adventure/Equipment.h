/*
 * Equipment.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "Values.h"

#include <functional>

class CArtifact;

namespace classicai
{

/// Equipping and exchanging artifacts (specification 12.6): every change is made, the hero is valued,
/// and it is taken back unless it gains
class Equipment
{
public:
	Equipment(AiState & state, Values & values, std::function<void()> afterAction)
		: state(state), values(values), afterAction(std::move(afterAction))
	{}

	void equip(const CGHeroInstance & hero);
	/// Items move from `giver` to `taker` where the taker gains more than the giver loses
	void swapArtifacts(const CGHeroInstance & giver, const CGHeroInstance & taker);
	/// Combines the artifact in the slot if all parts are worn
	void assemble(const CGHeroInstance & hero, const ArtifactPosition & slot);
	/// Whether items are being tried out, which must not assemble anything
	bool trying() const { return depth > 0; }

private:
	AiState & state;
	Values & values;
	std::function<void()> afterAction;
	int depth = 0;

	void takeOff(const CGHeroInstance & hero);
	void putOn(const CGHeroInstance & hero);
	void offer(const CGHeroInstance & giver, const CGHeroInstance & taker, const ArtifactInstanceID & item, long long threshold);
	bool move(const CGHeroInstance & from, const ArtifactPosition & source, const CGHeroInstance & to, const ArtifactPosition & target);
};

}
