#pragma once

#include <memory>
#include <vector>

#include "../../CoordinateSystems/IProjection.h"
#include "MapProjectionBase.h"

namespace CrsKit::CoordinateTransformations::Algorithms::MapProjections
{
	// Oblique and Equatorial Stereographic (9809).
	// Formulas: IOGP 373-7-2 (Guidance Note 7-2), July 2026 revision, section 3.6.1.1.
	class ObliqueStereographic final
	: public MapProjectionBase
	{

#pragma region Parameters
		double _semiMinorAxis;
		double _semiMajorAxis;
		double _latitudeOfNaturalOrigin;
		double _longitudeOfNaturalOrigin;
		double _scaleFactorAtNaturalOrigin;
		double _falseEasting;
		double _falseNorthing;
#pragma endregion
#pragma region Constants to speed up the computation
		double _a;
		double _b;
		double _f;
		double _e;
		double _p0;
		double _v0;
		double _r;
		double _n;
		double _s1;
		double _s2;
		double _w1;
		double _c;
		double _w2;
		double _x0;
		double _l0;
		double _g;
		double _h;
#pragma endregion

#pragma region Constructor

	public:
		ObliqueStereographic(double semiMajorAxis, double semiMinorAxis, double latitudeOfOrigin, double centralMeridian, double scaleFactor, double falseEasting, double falseNorthing, bool inverse);
		ObliqueStereographic(std::shared_ptr<CoordinateSystems::IProjection> const& parameters, bool inverse);
#pragma endregion
#pragma region MapProjectionBase members
		auto Geo2Proj(double lambda, double phi, double& x, double& y) const -> void override;
		auto Proj2Geo(double x, double y, double& lambda, double& phi) const -> void override;
		[[nodiscard]] auto GetPointScaleFactorAndConvergence(double lambda, double phi) const -> PointScaleFactorAndConvergence override;
#pragma endregion
#pragma region IMathTransform members
		// Conformal: IOGP 373-7-2 (Guidance Note 7-2), July 2026 revision, section 3.1 (Stereographic, oblique and equatorial).
		[[nodiscard]] auto IsConformal() const -> bool override { return true; }
		auto GetInverse() -> std::shared_ptr<IMathTransform> override;
#pragma endregion
#pragma region Implementation

	private:
		auto ComputeConstants() -> void;
#pragma endregion
	};
}
