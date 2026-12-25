/*
 * Targeting.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <cstdint>

namespace classicai
{

constexpr int LETHAL_CUTOFF = -500000000;
constexpr int LETHAL_DANGER = -1000000000;
/// Lethal danger is reduced to this where an objective is worth it
constexpr int OBJECTIVE_DANGER = -2500000;

/// How much of a prize of value `value` is felt at a tile reached from it at cost `cost`
/// Whether a lethal danger is taken for the sake of an objective, which then stays for the tile
bool acceptsDanger(int influence, int barrier, int danger);

int influenceShare(int value, int cost, int near);

struct NetInput
{
	int influence = 0;
	int barrier = 0;
	int danger = 0;
	int monsterValue = 0; ///< unpaid monster beside the destination, 0 if it holds the hero
	bool currentTarget = false;
	bool objective = false;
};

/// Net value of a destination; `factor` is 75 + random(1..25) and used for other targets only
int netValue(const NetInput & input, int factor);

/// Value per 100 movement points
int targetScore(int net, int cost);

struct TargetCandidate
{
	int value = 0; ///< collected prize, not the score
	int score = 0;
	int realCost = 0;
	bool near = false;
	bool critical = false;
};

/// Whether the challenger replaces the holder of the choice
bool challengerWins(const TargetCandidate & holder, const TargetCandidate & challenger);

/// First search distance of a choice and its upper bound
struct SearchRange
{
	int first = 1000;
	int bound = 32000;
};
SearchRange searchRange(bool hasTarget, int targetDistance, int movementLeft, bool lastHero);

}
