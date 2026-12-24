/*
 * Random.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

namespace classicai
{

class IRandom
{
public:
	virtual ~IRandom() = default;
	/// Uniform integer including both ends
	virtual int range(int low, int high) = 0;
};

}
