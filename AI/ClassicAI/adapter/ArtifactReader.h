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

/// Sum of the effects of an artifact for the hero, see artifactValue
int artifactWorth(const CArtifact & artifact, const CGHeroInstance & hero, const PlayerState & player, bool worn, bool exact);

/// Value of equipping the artifact: its own value, minus what it replaces (equipValue of the specification)
int equipValue(const CArtifact & artifact, const CGHeroInstance & hero, const PlayerState & player);

/// Value of an artifact to the best hero of the player (relicWorth of the specification)
int relicWorth(const CArtifact & artifact, const PlayerState & player);

}
