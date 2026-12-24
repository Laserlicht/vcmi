/*
 * BattleReader.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../core/CombatModel.h"

#include <vcmi/Environment.h>

class CBattleCallback;
class CPlayerBattleCallback;
class CGHeroInstance;
class CSpell;

namespace battle
{
class Unit;
}

namespace classicai
{

/// Snapshot of a running battle and the game rules of VCMI behind it
class BattleReader : public IBattleRules
{
public:
	Battlefield field;

	BattleReader(std::shared_ptr<CPlayerBattleCallback> battle, const Environment & env);

	int damage(int attacker, int defender, bool ranged, int troops, int chargeDistance) const override;
	void terrain(int stack, std::bitset<FIELD_SIZE> & blocked, std::bitset<FIELD_SIZE> & slowing) const override;
	int enemyAreaSpellDamage(int stack) const override;
	int heroSpellForce(int side, int armyWorth) const override;

	const CPlayerBattleCallback & game() const { return *battle; }
	const CGHeroInstance * hero(int side) const;

	/// Stack index of the unit, -1 if it is not part of the snapshot
	int indexOf(const battle::Unit * unit) const;
	const battle::Unit * unit(int index) const { return units.at(index); }

	/// The game places a wide unit by its front hex, the AI by its rear hex
	static Hex baseOf(const battle::Unit * unit);
	static Hex gamePosition(const Stack & stack, Hex base);

private:
	std::shared_ptr<CPlayerBattleCallback> battle;
	const Environment & env;
	std::vector<const battle::Unit *> units;
	std::bitset<FIELD_SIZE> slowingHexes;

	Stack readStack(const battle::Unit * unit) const;
	void readObstacles();
	void readSiege();
	void readTuning();
};

}
