#pragma once

#include "../CrsKitExport.h"
#include "../CoordinateTransformations/Algorithms/MapProjectionBase.h"
#include "ProjectedCoordinateSystem.h"

namespace CrsKit::CoordinateSystems
{
	using CoordinateTransformations::Algorithms::MapProjections::PointScaleFactorAndConvergence;

	// Returns true for Transverse Mercator (EPSG 9807) when _FORMULAS_JHS is defined, and for Lambert Conformal Conic
	// 1SP (9801) and 2SP (9802), Mercator 1SP (9804) and 2SP (9805).
	[[nodiscard]] _modeCrsKit auto SupportsPointScaleFactorAndConvergence(ProjectedCoordinateSystem const& crs) -> bool;

	// Point scale factor (dimensionless) and meridian convergence (radians, grid north clockwise from true north) of 'crs'
	// at a point whose longitude is in degrees from Greenwich and whose latitude is in degrees from the equator, whatever
	// the angular unit, the prime meridian or the axis order of the base geographic CRS. The projection is built on every
	// call. Throws OperationNotSupportedException when SupportsPointScaleFactorAndConvergence(crs) is false.
	[[nodiscard]] _modeCrsKit auto GetPointScaleFactorAndConvergence(ProjectedCoordinateSystem const& crs, double longitudeDegrees, double latitudeDegrees) -> PointScaleFactorAndConvergence;
}
