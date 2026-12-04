#pragma once

#include "../CrsKitExport.h"
#include "../CoordinateTransformations/Algorithms/MapProjectionBase.h"
#include "ProjectedCoordinateSystem.h"

namespace CrsKit::CoordinateSystems
{
	using CoordinateTransformations::Algorithms::MapProjections::PointScaleFactorAndConvergence;

	// Returns true when the projection of 'crs' computes k and gamma: with a formula for Transverse Mercator (EPSG 9807,
	// when _FORMULAS_JHS is defined), its Zoned Grid System (9824) and South Orientated (9808) forms, Lambert Conformal Conic
	// 1SP (9801), 2SP (9802), 1SP variant B (1102), West Orientated (9826), 2SP Michigan (1051) and 2SP Belgium (9803),
	// Mercator 1SP (9804) and 2SP (9805), Oblique Stereographic (9809), Polar Stereographic variants A, B and C (9810, 9829,
	// 9830) and Hotine Oblique Mercator variants A and B (9812, 9815), and numerically for the other methods that
	// MapProjectionBase::IsConformal marks as conformal: Krovak (9819, 1041), Laborde Oblique Mercator (9813) and New Zealand
	// Map Grid (9811).
	[[nodiscard]] _modeCrsKit auto SupportsPointScaleFactorAndConvergence(ProjectedCoordinateSystem const& crs) -> bool;

	// Point scale factor (dimensionless) and meridian convergence (radians, grid north clockwise from true north) of 'crs'
	// at a point whose longitude is in degrees from Greenwich and whose latitude is in degrees from the equator, whatever
	// the angular unit, the prime meridian or the axis order of the base geographic CRS. The projection is built on every
	// call. Throws OperationNotSupportedException when SupportsPointScaleFactorAndConvergence(crs) is false. Throws
	// CoordinateOutsideDomainException when ScaleFactor or ConvergenceRadians is not finite, or ScaleFactor is not positive, and when longitudeDegrees or latitudeDegrees is not finite, or when the latitude is
	// less than MapProjectionBase::kMinimumDistanceToPoleRadians (2e-6 rad) from a pole or beyond it, as the numerical
	// computation does, except for Transverse Mercator (9807, 9808, 9824), whose formula is valid at the poles, and for the pole
	// of projection of Polar Stereographic (9810, 9829, 9830), where ScaleFactor is the scale factor at the natural origin.
	[[nodiscard]] _modeCrsKit auto GetPointScaleFactorAndConvergence(ProjectedCoordinateSystem const& crs, double longitudeDegrees, double latitudeDegrees) -> PointScaleFactorAndConvergence;

	// The same point and result as GetPointScaleFactorAndConvergence, always computed with
	// MapProjectionBase::GetNumericalPointScaleFactorAndConvergence, also for the methods with a formula and for the methods
	// that are not conformal (then it throws OperationNotSupportedException where the scales or the angle of the images of
	// the meridian and the parallel show that the map is not conformal).
	[[nodiscard]] _modeCrsKit auto GetNumericalPointScaleFactorAndConvergence(ProjectedCoordinateSystem const& crs, double longitudeDegrees, double latitudeDegrees) -> PointScaleFactorAndConvergence;
}
