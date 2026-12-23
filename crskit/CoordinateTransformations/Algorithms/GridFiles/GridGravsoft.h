#pragma once

#include <filesystem>
#include <string>

#include "../../../CrsKitExport.h"
#include "../../../Mathematics/GridInterpolation.h"
#include "../../../Mathematics/Point.h"
#include "../Geographic3DToGravityRelatedHeightEGM2008.h"

namespace CrsKit::CoordinateTransformations::Algorithms::GravityRelatedHeightEGM2008GridFiles
{
	// Reads a GRAVSOFT text geoid grid (".gri", ".gra"): whitespace-separated numbers, first a header of six
	// (south latitude, north latitude, west longitude, east longitude, latitude step and longitude step, in
	// decimal degrees) and then one height in metres per node, row by row from north to south and each row
	// from west to east. A height whose absolute value is 9999 or more marks a node without data. Line breaks have
	// no meaning. The header steps may be rounded, so the node spacing comes from the limits and the node counts.
	class GridGravsoft final
		: public Math::Transformations::GridInterpolation<float>
		, public IGridInterpolation
	{
		std::string _filePath;
		double _westLongitude{};
		double _eastLongitude{};

	public:
		explicit GridGravsoft(const char* gridFileName);

		auto Load(const char* gridFilePath) -> bool override;

		// A longitude outside the grid is shifted by 360 degrees when that puts it inside (grids with
		// longitudes from 0 to 360). Throws CoordinateOutsideDomainException outside the grid and where a node
		// without data has a weight greater than 0.
		auto ComputeUndulation(Math::Point2D<double> const& geoSexa) -> float override;
		auto GetFilePath() const -> std::string override { return _filePath; }

		// True if the file at `gridFilePath` starts with a valid GRAVSOFT header. Reads at most its first 4096 bytes.
		_modeCrsKit static auto looksLikeGravsoft(std::filesystem::path const& gridFilePath) -> bool;
	};
}
