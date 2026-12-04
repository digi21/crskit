#pragma once

#include <memory>
#include <vector>

#include "../../CoordinateSystems/IProjection.h"
#include "MapProjectionBase.h"

namespace CrsKit::CoordinateTransformations::Algorithms::MapProjections
{
	// k and gamma of Hotine Oblique Mercator variants A (9812) and B (9815), which differ only in the origin of u. The
	// arguments are the constants of GN7-2, July 2026 revision, section 3.5.4.1: B, A (it contains kc), H, gammaO, lambdaO and
	// gammaC. B and H are dimensionless, A has the length unit of semiMajorAxis, and gammaO, lambdaO, gammaC, lambda and
	// phi are in radians.
	[[nodiscard]] auto GetHotineObliqueMercatorPointScaleFactorAndConvergence(double semiMajorAxis, double eccentricity, double constantB, double constantA,
		double constantH, double initialLineAzimuthOnAposphere, double longitudeOfNaturalOrigin, double rectifiedGridAngle, double lambda, double phi) -> PointScaleFactorAndConvergence;

	// Hotine Oblique Mercator variant A (9812).
	// Formulas: IOGP 373-7-2 (Guidance Note 7-2), July 2026 revision, section 3.5.4.1.
	class HotineObliqueMercator final
	: public MapProjectionBase
	{

#pragma region Parameters
		double _semiMinorAxis;
		double _semiMajorAxis;
		double _projectionCenterLatitude;
		double _projectionCenterLongitude;
		double _initialLineAzimuth;
		double _rectifiedGridAngle;
		double _scaleAtCenter;
		double _falseEasting;
		double _falseNorthing;
#pragma endregion
#pragma region Constants to speed up the computation
		double _e;
		double _b;
		double _a;
		double _t0;
		double _d;
		double _f;
		double _h;
		double _g;
		double _gamma0;
		double _longitude0;
		double _vc;
		double _uc;
#pragma endregion

#pragma region Constructor

	public:
		HotineObliqueMercator(std::shared_ptr<CoordinateSystems::IProjection> const& parameters, bool inverse);
#pragma endregion
#pragma region MapProjectionBase members
		auto Geo2Proj(double lambda, double phi, double& x, double& y) const -> void override;
		auto Proj2Geo(double x, double y, double& lambda, double& phi) const -> void override;
		[[nodiscard]] auto GetPointScaleFactorAndConvergence(double lambda, double phi) const -> PointScaleFactorAndConvergence override;
#pragma endregion
#pragma region IMathTransform members
		// Conformal: IOGP 373-7-2 (Guidance Note 7-2), July 2026 revision, section 3.1 (Oblique Mercator group, Hotine Oblique Mercator).
		[[nodiscard]] auto IsConformal() const -> bool override { return true; }
		auto GetInverse() -> std::shared_ptr<IMathTransform> override;
#pragma endregion
	};
}
