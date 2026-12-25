/*
 * QuickBattleSetup.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "QuickBattle.h"

class CArmedInstance;
class CSpell;
class CStackInstance;
class CGHeroInstance;
class CGTownInstance;

/// Builds the quick battle model from the objects of a game, for the server and for computer players
namespace quickbattle
{

/// `town` is the attacked town, its walls count against the attacker only
DLL_LINKAGE Battle fromGame(const CArmedInstance & attacker, const CGHeroInstance * attackerHero,
	const CArmedInstance & defender, const CGHeroInstance * defenderHero, const CGTownInstance * town);

/// Strength of a hero as used for army order: sqrt((1+0.05 attack)(1+0.05 defense)), 1 without a hero
DLL_LINKAGE double heroStrength(const CGHeroInstance * hero);

DLL_LINKAGE Army armyFromGame(const CArmedInstance & army);

/// Share of a spell that reaches the stack: 0 if immune, less with magic resistance
DLL_LINKAGE double spellShare(const CStackInstance & stack, const CSpell & spell);

}
