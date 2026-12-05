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

	// Directions of the outputs (x, y) of Geo2Proj.
	enum class Geo2ProjAxes
	{
		EastingNorthing,
		WestingNorthing,
		WestingSouthing,
		SouthingWesting,
	};

	class MapProjectionBase : public MathTransformBase
	{
	public:
		MapProjectionBase(std::shared_ptr<CoordinateSystems::IProjection> const& parameters, bool inverse);

	public:
		auto Transform(std::vector<double> const& point) const -> std::vector<double> override;

		virtual auto Geo2Proj(double lambda, double phi, double& x, double& y) const -> void = 0;
		virtual auto Proj2Geo(double x, double y, double& lambda, double& phi) const -> void = 0;

		[[nodiscard]] virtual auto GetGeo2ProjAxes() const -> Geo2ProjAxes { return Geo2ProjAxes::EastingNorthing; }

		// True when the Guidance Note 7-2 describes the method of the class as conformal.
		[[nodiscard]] virtual auto IsConformal() const -> bool { return false; }

		// True when GetPointScaleFactorAndConvergence computes k and gamma: the class overrides it with a formula, or the
		// method is conformal and the numerical computation applies.
		[[nodiscard]] virtual auto SupportsPointScaleFactorAndConvergence() const -> bool { return IsConformal(); }

		// lambda and phi in radians, as in Geo2Proj: lambda is measured from the prime meridian of the base geographic CRS
		// and each class subtracts its own central meridian. Without an override, returns
		// GetNumericalPointScaleFactorAndConvergence when IsConformal() is true and throws OperationNotSupportedException
		// otherwise.
		[[nodiscard]] virtual auto GetPointScaleFactorAndConvergence(double lambda, double phi) const -> PointScaleFactorAndConvergence;

		// k and gamma from fourth-order central differences of Geo2Proj with respect to phi and lambda, on the ellipsoid of
		// the parameters semi_major and semi_minor: k is the scale along the meridian. Throws CoordinateOutsideDomainException
		// for a non-finite point, for |phi| > pi / 2 and for a latitude less than kMinimumDistanceToPoleRadians from a pole;
		// throws OperationNotSupportedException when the scales along the meridian and the parallel differ by more than
		// kRelativeScaleDifferenceTolerance times the first, when the cosine of the angle between the images of the meridian and the
		// parallel exceeds kAbsoluteMeridianParallelCosineTolerance in absolute value, or when dE/dlambda * dN/dphi - dN/dlambda * dE/dphi is not positive.
		// Near a pole the projected parallel displacement is short, and coordinate rounding in Geo2Proj can cause the numerical scale or
		// orthogonality checks to fail (Transverse Mercator: 0.001 degrees from the pole).
		[[nodiscard]] auto GetNumericalPointScaleFactorAndConvergence(double lambda, double phi) const -> PointScaleFactorAndConvergence;

		static constexpr double kMinimumDistanceToPoleRadians = 2e-6;
		static constexpr double kRelativeScaleDifferenceTolerance = 1e-8;
		static constexpr double kAbsoluteMeridianParallelCosineTolerance = 1e-8;

		// Throws CoordinateOutsideDomainException when lambda or phi is not finite, when |phi| > pi / 2 or when phi is less than
		// kMinimumDistanceToPoleRadians from a pole. The formulas of GetPointScaleFactorAndConvergence call it, except those of
		// Transverse Mercator and of the pole of projection of Polar Stereographic: near a pole the cancellation of
		// (1 + sin(phi)) / (1 - sin(phi)) and of cos(phi) gives a finite but false k.
		static auto ThrowIfInvalidPointScaleFactorCoordinates(double lambda, double phi) -> void;

		// In the forward direction, Transform clamps a finite latitude to the nearest pole when the latitude exceeds the pole by at
		// most this many radians, and throws CoordinateOutsideDomainException for a larger excess.
		static constexpr double kLatitudeBeyondPoleToleranceRadians = 1e-12;

	protected:
		// True when phi is less than kMinimumDistanceToPoleRadians from pole (pi / 2 or -pi / 2). Geo2Proj of a projection
		// whose image of that pole is at infinity (Polar Stereographic, Mercator, Lambert Conic Conformal) returns infinite
		// coordinates for such a phi; the formulas return finite values there because tan(pi / 2) is about 1.6e16 in double
		// precision.
		[[nodiscard]] static auto IsNearPole(double phi, double pole) -> bool { return std::fabs(phi - pole) < kMinimumDistanceToPoleRadians; }

		// Newton on Geo2Proj from (lambda, phi): refines a reverse conversion given by a truncated series until the
		// forward conversion reproduces (x, y) to 1e-9 m.
		auto RefineReverse(double x, double y, double& lambda, double& phi) const -> void;
	};
}
