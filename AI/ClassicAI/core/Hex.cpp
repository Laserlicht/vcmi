/*
 * Hex.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "Hex.h"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>

namespace classicai
{

Hex neighbour(Hex h, int direction)
{
	if(!onField(h))
		return NO_HEX;

	int x = column(h);
	int y = row(h);
	const bool even = y % 2 == 0;

	switch(direction)
	{
	case 0: x += even ? 1 : 0; --y; break;
	case 1: ++x; break;
	case 2: x += even ? 1 : 0; ++y; break;
	case 3: x += even ? 0 : -1; ++y; break;
	case 4: --x; break;
	case 5: x += even ? 0 : -1; --y; break;
	default: throw std::invalid_argument("invalid hex direction");
	}

	if(x < 0 || x >= FIELD_COLUMNS || y < 0 || y >= FIELD_ROWS)
		return NO_HEX;
	return y * FIELD_COLUMNS + x;
}

int hexDistance(Hex a, Hex b)
{
	const int xa = column(a);
	const int ya = row(a);
	const int xb = column(b);
	const int yb = row(b);
	const int u = (xb - (yb + 1) / 2) - (xa - (ya + 1) / 2);
	const int v = (xb + yb / 2) - (xa + ya / 2);
	if((u < 0) == (v < 0))
		return std::max(std::abs(u), std::abs(v));
	return std::abs(u) + std::abs(v);
}

Hex frontHex(Hex base, int side)
{
	return neighbour(base, side == ATTACKER ? 1 : 4);
}

Hex contactHex(Hex base, bool wide, int side, int direction)
{
	if(!wide)
		return direction < 6 ? neighbour(base, direction) : NO_HEX;

	const Hex front = frontHex(base, side);
	if(direction == 6)
		return neighbour(front, side == ATTACKER ? 5 : 0);
	if(direction == 7)
		return neighbour(front, side == ATTACKER ? 3 : 2);

	const bool forward = side == ATTACKER ? direction <= 2 : direction >= 3;
	return neighbour(forward ? front : base, direction);
}

const std::vector<int> & contactRing(bool wide)
{
	static const std::vector<int> single = {0, 1, 2, 3, 4, 5};
	static const std::vector<int> doubled = {0, 1, 2, 7, 3, 4, 5, 6};
	return wide ? doubled : single;
}

}
