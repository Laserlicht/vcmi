/*
 * Puzzle.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "AiState.h"

#include "../../core/kingdom/Grail.h"

namespace classicai
{

/// The tiles around the Grail that show once `pieces` of the puzzle map are gone
GrailPicture readPuzzle(const AiState & state, const GrailMap & map, int pieces);

/// Every tile of the map as the puzzle and the adventure map show it
GrailMap readGrailMap(const AiState & state);

}
