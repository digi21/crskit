#pragma once

#include <cmath>
#include <memory>
#include <numbers>
#include <vector>

#include "../../CoordinateSystems/IProjection.h"
#include "../MathTransformBase.h"

namespace CrsKit::CoordinateTransformations::Algorithms::MapProjections
{
	// Clamps to [-1, 1] so asin/acos do not return NaN when floating-point rounding pushes an argument
	// that is mathematically within range a hair past the limit (e.g. sin(b)*cosh(eta) at the domain edge).
	[[nodiscard]] inline auto clampToUnit(double value) -> double
	{
		return value < -1.0 ? -1.0 : (value > 1.0 ? 1.0 : value);
	}

	// lambda - lambdaO wrapped to [-pi, pi]. A CRS whose area crosses the antimeridian (central meridian -176 deg, point at
	// 177 deg) gives 353 deg by plain subtraction.
	[[nodiscard]] inline auto LongitudeFromOrigin(double lambda, double lambdaO) -> double
	{
		return std::remainder(lambda - lambdaO, 2 * std::numbers::pi);
	}

	// Point scale factor k (dimensionless; 1 where the map keeps true lengths) and meridian convergence at a point.
	// ConvergenceRadians is the bearing of grid north measured clockwise from true north: positive east of the central
	// meridian in the northern hemisphere and negative east of it in the southern hemisphere (Transverse Mercator and Lambert Conformal Conic).
	struct PointScaleFactorAndConvergence
	{
		double ScaleFactor;
		double ConvergenceRadians;
	};

	class MapProjectionBase : public MathTransformBase
	{
	public:
		MapProjectionBase(std::shared_ptr<CoordinateSystems::IProjection> const& parameters, bool inverse);

	public:
		auto Transform(std::vector<double> const& point) const -> std::vector<double> override;

		virtual auto Geo2Proj(double lambda, double phi, double& x, double& y) const -> void = 0;
		virtual auto Proj2Geo(double x, double y, double& lambda, double& phi) const -> void = 0;

		// False unless the class overrides GetPointScaleFactorAndConvergence.
		[[nodiscard]] virtual auto SupportsPointScaleFactorAndConvergence() const -> bool { return false; }

		// lambda and phi in radians, as in Geo2Proj: lambda is measured from the prime meridian of the base geographic CRS
		// and each class subtracts its own central meridian. Throws OperationNotSupportedException when
		// SupportsPointScaleFactorAndConvergence() is false.
		[[nodiscard]] virtual auto GetPointScaleFactorAndConvergence(double lambda, double phi) const -> PointScaleFactorAndConvergence;

	protected:
		// Newton on Geo2Proj from (lambda, phi): refines a reverse conversion given by a truncated series until the
		// forward conversion reproduces (x, y) to 1e-9 m.
		auto RefineReverse(double x, double y, double& lambda, double& phi) const -> void;
	};
}
