/*
 * ArtifactReader.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <vcmi/Environment.h>

class CGHeroInstance;
class CArtifact;
class PlayerState;

namespace classicai
{

/// Value of an artifact to the best hero of the player (relicWorth of the specification)
int relicWorth(const CArtifact & artifact, const PlayerState & player);

}
