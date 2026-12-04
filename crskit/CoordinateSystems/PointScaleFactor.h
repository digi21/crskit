#pragma once

#include "../CrsKitExport.h"
#include "../CoordinateTransformations/Algorithms/MapProjectionBase.h"
#include "ProjectedCoordinateSystem.h"

namespace CrsKit::CoordinateSystems
{
	using CoordinateTransformations::Algorithms::MapProjections::PointScaleFactorAndConvergence;

	// Returns true when the projection of 'crs' computes k and gamma: with a formula for Transverse Mercator (EPSG 9807,
	// when _FORMULAS_JHS is defined), Lambert Conformal Conic 1SP (9801) and 2SP (9802), Mercator 1SP (9804) and 2SP (9805),
	// and numerically for the other methods that MapProjectionBase::IsConformal marks as conformal.
	[[nodiscard]] _modeCrsKit auto SupportsPointScaleFactorAndConvergence(ProjectedCoordinateSystem const& crs) -> bool;

	// Point scale factor (dimensionless) and meridian convergence (radians, grid north clockwise from true north) of 'crs'
	// at a point whose longitude is in degrees from Greenwich and whose latitude is in degrees from the equator, whatever
	// the angular unit, the prime meridian or the axis order of the base geographic CRS. The projection is built on every
	// call. Throws OperationNotSupportedException when SupportsPointScaleFactorAndConvergence(crs) is false.
	[[nodiscard]] _modeCrsKit auto GetPointScaleFactorAndConvergence(ProjectedCoordinateSystem const& crs, double longitudeDegrees, double latitudeDegrees) -> PointScaleFactorAndConvergence;

	// The same point and result as GetPointScaleFactorAndConvergence, always computed with
	// MapProjectionBase::GetNumericalPointScaleFactorAndConvergence, also for the methods with a formula and for the methods
	// that are not conformal (then it throws OperationNotSupportedException where the scales or the angle of the images of
	// the meridian and the parallel show that the map is not conformal).
	[[nodiscard]] _modeCrsKit auto GetNumericalPointScaleFactorAndConvergence(ProjectedCoordinateSystem const& crs, double longitudeDegrees, double latitudeDegrees) -> PointScaleFactorAndConvergence;
}
