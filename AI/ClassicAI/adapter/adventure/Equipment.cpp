/*
 * Equipment.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "Equipment.h"

#include "../../../../lib/callback/CCallback.h"
#include "../../../../lib/entities/artifact/ArtifactUtils.h"
#include "../../../../lib/entities/artifact/CArtifact.h"
#include "../../../../lib/entities/artifact/CArtifactInstance.h"
#include "../../../../lib/gameState/CGameState.h"
#include "../../../../lib/mapObjects/CGHeroInstance.h"

namespace classicai
{

namespace
{
constexpr size_t BACKPACK = 64;

bool backpackFull(const CGHeroInstance & hero)
{
	return hero.artifactsInBackpack.size() >= BACKPACK;
}

ArtifactPosition backpackEnd(const CGHeroInstance & hero)
{
	return ArtifactPosition(ArtifactPosition::BACKPACK_START + static_cast<int>(hero.artifactsInBackpack.size()));
}

/// Spell book, catapult and the fifth miscellaneous slot are never touched
bool usable(const ArtifactPosition & slot)
{
	return ArtifactUtils::isSlotEquipment(slot) && slot != ArtifactPosition::SPELLBOOK && slot != ArtifactPosition::MACH4
		&& slot != ArtifactPosition::MISC5;
}

/// Worn items that may be taken off, in slot order
std::vector<ArtifactPosition> removable(const CGHeroInstance & hero)
{
	std::vector<ArtifactPosition> result;
	for(const auto & [position, slot] : hero.artifactsWorn)
		if(usable(position) && !slot.locked && slot.getArt() && !slot.getArt()->getType()->isBig())
			result.push_back(position);
	std::sort(result.begin(), result.end(), [](const auto & a, const auto & b) { return a.getNum() < b.getNum(); });
	return result;
}

/// Where the item is, or PRE_FIRST
ArtifactPosition positionOf(const CGHeroInstance & hero, const ArtifactInstanceID & item)
{
	const CArtifactInstance * instance = hero.getArtByInstanceId(item);
	return instance ? hero.getArtPos(instance) : ArtifactPosition(ArtifactPosition::PRE_FIRST);
}

/// Slots of the hero the artifact may go to, in order, stopping after the first empty one
std::vector<ArtifactPosition> targets(const CGHeroInstance & hero, const CArtifact & artifact)
{
	std::vector<ArtifactPosition> result;
	const auto possible = artifact.getPossibleSlots().find(ArtBearer::HERO);
	if(possible == artifact.getPossibleSlots().end() || artifact.isBig())
		return result;
	for(const ArtifactPosition & slot : possible->second)
	{
		const CArtifactInstance * present = hero.getArt(slot);
		if(!usable(slot) || (present && present->getType()->isBig()) || !artifact.canBePutAt(&hero, slot, true))
			continue;
		result.push_back(slot);
		if(!present)
			break;
	}
	return result;
}

ArtifactInstanceID itemAt(const CGHeroInstance & hero, const ArtifactPosition & slot)
{
	const CArtifactInstance * present = hero.getArt(slot);
	return present ? present->getId() : ArtifactInstanceID();
}
}

bool Equipment::move(const CGHeroInstance & from, const ArtifactPosition & source, const CGHeroInstance & to, const ArtifactPosition & target)
{
	const ArtifactInstanceID item = itemAt(from, source);
	if(source == ArtifactPosition::PRE_FIRST || !item.hasValue())
		return false;
	state.cb->swapArtifacts(ArtifactLocation(from.id, source), ArtifactLocation(to.id, target));
	afterAction();
	return to.getArtByInstanceId(item) != nullptr;
}

void Equipment::takeOff(const CGHeroInstance & hero)
{
	for(const ArtifactPosition & slot : removable(hero))
	{
		if(backpackFull(hero))
			return;
		const ArtifactInstanceID item = itemAt(hero, slot);
		if(!item.hasValue())
			continue;
		const long long before = values.freshWorth(hero);
		move(hero, slot, hero, backpackEnd(hero));
		if(values.freshWorth(hero) <= before)
			move(hero, positionOf(hero, item), hero, slot);
	}
}

void Equipment::putOn(const CGHeroInstance & hero)
{
	std::vector<ArtifactInstanceID> stored;
	for(const auto & slot : hero.artifactsInBackpack)
		stored.push_back(slot.getArt()->getId());

	for(auto it = stored.rbegin(); it != stored.rend(); ++it)
	{
		if(backpackFull(hero))
			return;
		const CArtifactInstance * instance = hero.getArtByInstanceId(*it);
		if(!instance)
			continue;
		long long best = values.freshWorth(hero);
		ArtifactPosition target = ArtifactPosition::PRE_FIRST;
		for(const ArtifactPosition & slot : targets(hero, *instance->getType()))
		{
			const ArtifactInstanceID displaced = itemAt(hero, slot);
			if(!move(hero, positionOf(hero, *it), hero, slot))
				continue;
			const long long value = values.freshWorth(hero);
			if(value > best)
			{
				best = value;
				target = slot;
			}
			if(displaced.hasValue())
				move(hero, positionOf(hero, displaced), hero, slot);
			else
				move(hero, slot, hero, backpackEnd(hero));
		}
		if(target != ArtifactPosition::PRE_FIRST)
			move(hero, positionOf(hero, *it), hero, target);
	}
}

void Equipment::equip(const CGHeroInstance & hero)
{
	++depth;
	takeOff(hero);
	putOn(hero);
	--depth;
}

void Equipment::offer(const CGHeroInstance & giver, const CGHeroInstance & taker, const ArtifactInstanceID & item, long long threshold)
{
	const CArtifactInstance * instance = giver.getArtByInstanceId(item);
	if(!instance || backpackFull(taker))
		return;
	const CArtifact & artifact = *instance->getType();
	const ArtifactPosition freed = positionOf(giver, item);
	const long long takenBefore = values.freshWorth(taker);

	long long best = threshold;
	ArtifactPosition target = ArtifactPosition::PRE_FIRST;
	bool returns = false;
	ArtifactPosition returnSlot = ArtifactPosition::PRE_FIRST;
	for(const ArtifactPosition & slot : targets(taker, artifact))
	{
		const ArtifactInstanceID displaced = itemAt(taker, slot);
		if(!move(giver, positionOf(giver, item), taker, slot))
			continue;
		long long gain = values.freshWorth(taker) - takenBefore;

		// the giver may take the displaced item into the slot his item left
		bool back = false;
		ArtifactPosition place = ArtifactPosition::PRE_FIRST;
		const CArtifactInstance * old = displaced.hasValue() ? taker.getArtByInstanceId(displaced) : nullptr;
		if(old)
		{
			const auto places = targets(giver, *old->getType());
			if(!places.empty())
			{
				place = places.back();
				const long long given = values.freshWorth(giver);
				if(!giver.getArt(place) && move(taker, positionOf(taker, displaced), giver, place))
				{
					const long long extra = values.freshWorth(giver) - given;
					if(extra > 0)
					{
						gain += extra;
						back = true;
					}
					else
						move(giver, place, taker, backpackEnd(taker));
				}
			}
		}
		if(gain > best)
		{
			best = gain;
			target = slot;
			returns = back;
			returnSlot = place;
		}

		if(back)
			move(giver, place, taker, slot);
		else if(displaced.hasValue())
			move(taker, positionOf(taker, displaced), taker, slot);
		else
			move(taker, slot, taker, backpackEnd(taker));
		move(taker, positionOf(taker, item), giver, backpackEnd(giver));
	}

	if(target == ArtifactPosition::PRE_FIRST)
	{
		// put it back where it was worn
		if(freed.getNum() < ArtifactPosition::BACKPACK_START && positionOf(giver, item) != freed)
			move(giver, positionOf(giver, item), giver, freed);
		return;
	}
	const ArtifactInstanceID displaced = itemAt(taker, target);
	if(!move(giver, positionOf(giver, item), taker, target))
		return;
	if(returns && displaced.hasValue())
		move(taker, positionOf(taker, displaced), giver, returnSlot);
	// a part that went into a free slot completes its combination at once
	if(!displaced.hasValue())
		assemble(taker, target);
}

void Equipment::swapArtifacts(const CGHeroInstance & giver, const CGHeroInstance & taker)
{
	++depth;
	takeOff(giver);
	takeOff(taker);

	for(const ArtifactPosition & slot : removable(giver))
	{
		if(backpackFull(taker) || backpackFull(giver))
			break;
		const ArtifactInstanceID item = itemAt(giver, slot);
		if(!item.hasValue())
			continue;
		// what the giver loses by taking it off is the price of the item
		const long long before = values.freshWorth(giver);
		if(!move(giver, slot, giver, backpackEnd(giver)))
			continue;
		const long long loss = before - values.freshWorth(giver);
		offer(giver, taker, item, loss);
		if(giver.getArtByInstanceId(item) && positionOf(giver, item).getNum() >= ArtifactPosition::BACKPACK_START)
			move(giver, positionOf(giver, item), giver, slot);
	}

	std::vector<ArtifactInstanceID> stored;
	for(const auto & slot : giver.artifactsInBackpack)
		stored.push_back(slot.getArt()->getId());
	for(auto it = stored.rbegin(); it != stored.rend(); ++it)
		offer(giver, taker, *it, 0);
	--depth;
}

void Equipment::assemble(const CGHeroInstance & hero, const ArtifactPosition & slot)
{
	const CArtifactInstance * part = hero.getArt(slot);
	if(!part || !ArtifactUtils::isSlotEquipment(slot))
		return;
	const auto combined = ArtifactUtils::assemblyPossibilities(state.game().getSettings(), &hero, part->getTypeId(), true);
	if(combined.empty())
		return;
	state.cb->assembleArtifacts(hero.id, slot, true, combined.front()->getId());
	afterAction();
}

}
