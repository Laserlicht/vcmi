/*
 * Puzzle.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "Puzzle.h"

#include "../../../../lib/GameLibrary.h"
#include "../../../../lib/StartInfo.h"
#include "../../../../lib/callback/CCallback.h"
#include "../../../../lib/entities/faction/CFaction.h"
#include "../../../../lib/filesystem/Filesystem.h"
#include "../../../../lib/gameState/CGameState.h"
#include "../../../../lib/mapObjects/CGObjectInstance.h"
#include "../../../../lib/mapping/CMap.h"
#include "../../../../lib/mapping/TerrainTile.h"
#include "../../../../lib/vcmi_endian.h"

namespace classicai
{

namespace
{
// layout of the puzzle window: a piece lies at its position, the Grail tile at this pixel
constexpr int CENTRE_X = 304;
constexpr int CENTRE_Y = 280;
constexpr int TILE = 32;
constexpr size_t PCX_HEADER = 12;

/// Pixels of an 8 bit H3 image, colour 0 is transparent
struct PieceImage
{
	std::unique_ptr<ui8[]> data;
	int width = 0;
	int height = 0;

	bool covers(int x, int y) const
	{
		return x >= 0 && y >= 0 && x < width && y < height && data[PCX_HEADER + static_cast<size_t>(y) * width + x] != 0;
	}
};

/// Nothing if the image is replaced by a format without that palette
std::optional<PieceImage> load(const ImagePath & path)
{
	if(!CResourceHandler::get()->existsResource(path))
		return std::nullopt;
	auto content = CResourceHandler::get()->load(path)->readAll();
	if(content.second < static_cast<si64>(PCX_HEADER))
		return std::nullopt;
	const ui32 size = read_le_u32(content.first.get());
	PieceImage image;
	image.width = read_le_u32(content.first.get() + 4);
	image.height = read_le_u32(content.first.get() + 8);
	if(size != static_cast<ui32>(image.width * image.height) || content.second < static_cast<si64>(PCX_HEADER + size))
		return std::nullopt;
	image.data = std::move(content.first);
	return image;
}
}

GrailMap readGrailMap(const AiState & state)
{
	const CMap & map = state.game().getMap();
	const int3 size = state.cb->getMapSize();
	GrailMap result;
	result.width = size.x;
	result.height = size.y;
	result.levels = size.z;
	result.tiles.resize(static_cast<size_t>(size.x) * size.y * size.z);

	// the puzzle shows scenery, but nothing that can be visited
	std::vector<uint64_t> scenery(result.tiles.size(), 0);
	for(const auto & object : map.objects)
	{
		if(!object || object->isVisitable() || object->ID == Obj::HOLE)
			continue;
		for(int dy = 0; dy < object->getHeight(); ++dy)
			for(int dx = 0; dx < object->getWidth(); ++dx)
			{
				const int3 tile = object->anchorPos() - int3(dx, dy, 0);
				if(state.cb->isInTheMap(tile) && object->coveringAt(tile))
					scenery[(static_cast<size_t>(tile.z) * size.y + tile.y) * size.x + tile.x] += (object->ID.getNum() * 1000003ull + object->subID.getNum() + 1) * 2654435761ull;
			}
	}

	size_t index = 0;
	for(int z = 0; z < size.z; ++z)
		for(int y = 0; y < size.y; ++y)
			for(int x = 0; x < size.x; ++x, ++index)
			{
				const int3 position(x, y, z);
				const TerrainTile & tile = map.getTile(position);
				GrailTile & entry = result.tiles[index];
				entry.diggable = tile.getDiggingStatus(false) == EDiggingStatus::CAN_DIG && !map.isHoleAt(position);
				entry.explored = state.cb->isVisible(position);
				entry.look = scenery[index] * 31
					+ (static_cast<uint64_t>(tile.getTerrainID().getNum()) << 24)
					+ (static_cast<uint64_t>(tile.getRoadID().getNum()) << 16)
					+ (static_cast<uint64_t>(tile.getRiverID().getNum()) << 8)
					+ (tile.getDiggingStatus(false) == EDiggingStatus::CAN_DIG ? 1 : 0);
			}
	return result;
}

GrailPicture readPuzzle(const AiState & state, const GrailMap & map, int pieces)
{
	GrailPicture picture;
	const int3 grail = state.game().getMap().grailPos;
	const FactionID faction = state.cb->getStartInfo()->playerInfos.at(state.player).castle;
	if(!faction.hasValue())
		return picture;

	std::vector<std::pair<Point, PieceImage>> remaining;
	for(const SPuzzleInfo & info : faction.toFaction()->puzzleMap)
	{
		// the rule of the puzzle window
		if(info.whenUncovered <= pieces)
			continue;
		// the faction names the image, the files lie with the other window graphics
		auto image = load(info.filename.addPrefix("DATA/"));
		if(!image)
			return picture;
		remaining.emplace_back(info.position, std::move(*image));
	}

	for(int row = 0; row < PUZZLE_HEIGHT; ++row)
		for(int column = 0; column < PUZZLE_WIDTH; ++column)
		{
			const int dx = column - PUZZLE_WIDTH / 2;
			const int dy = row - PUZZLE_HEIGHT / 2;
			const int3 tile = grail + int3(dx, dy, 0);
			const bool covered = std::any_of(remaining.begin(), remaining.end(), [&](const auto & piece)
			{
				return piece.second.covers(CENTRE_X + dx * TILE - piece.first.x - 1, CENTRE_Y + dy * TILE - piece.first.y);
			});
			if(!covered && state.cb->isInTheMap(tile))
				picture.tiles[row * PUZZLE_WIDTH + column] = map.at(tile.x, tile.y, tile.z).look;
		}
	return picture;
}

}
