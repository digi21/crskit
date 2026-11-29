#pragma once

#include <memory>
#include <string>
#include <vector>

#include "../../CoordinateSystems/IProjection.h"
#include "../IMathTransform.h"

namespace CrsKit::CoordinateTransformations::Algorithms
{
	// European Petroleum Survey Group (EPSG) coordinate operation method 9617, Madrid to European Datum 1950 (ED50)
	// polynomial, as defined in document 373-7-2 of the International Association of Oil & Gas Producers (IOGP) (EPSG Guidance
	// Note 7-2, July 2026 revision), section 4.7.4:
	//   dLatitude  (arc-seconds) = A0 + A1 * latitude + A2 * longitude + A3 * H
	//   dLongitude (arc-seconds) = B00 + B0 + B1 * latitude + B2 * longitude + B3 * H
	// with latitude and longitude in decimal degrees, the longitude measured from the Madrid meridian, and H the
	// third coordinate in metres: the gravity-related height in a compound CRS, the ellipsoidal height between geographic 3D CRSs.
	// B00 is the longitude of the Madrid meridian from Greenwich in arc-seconds, so the
	// transformed longitude is measured from Greenwich.
	//
	// Two variants, selected at construction:
	//  - Two-dimensional (WKT name Madrid_to_ED50_polynomial): takes (longitude, latitude) in degrees and evaluates the
	//    polynomial with H = 0.
	//  - Three-dimensional (WKT name Madrid_to_ED50_polynomial_3D): takes (longitude, latitude, H) with H in metres and
	//    evaluates the polynomial with that H; H is returned unchanged.
	// The inverse is the fixed-point iteration of the forward polynomial with the same H: EPSG defines no reverse formula.
	class MadridToEd50Polynomial final
	: public IMathTransform
	{
	public:
		struct Coefficients
		{
			double a0{};
			double a1{};
			double a2{};
			double a3{};
			double b00ArcSeconds{};
			double b0{};
			double b1{};
			double b2{};
			double b3{};
		};

	private:
		Coefficients _coefficients;
		bool _inverse;
		bool _isThreeDimensional;

	public:
		MadridToEd50Polynomial(Coefficients const& coefficients, bool inverse, bool isThreeDimensional = false);
		explicit MadridToEd50Polynomial(std::shared_ptr<CoordinateSystems::IProjection> const& parameters);
		// The class name of parameters (Madrid_to_ED50_polynomial or Madrid_to_ED50_polynomial_3D) selects the variant.
		MadridToEd50Polynomial(std::shared_ptr<CoordinateSystems::IProjection> const& parameters, bool inverse);

		auto GetCoefficients() const -> Coefficients const& { return _coefficients; }
		auto GetIsInverse() const -> bool { return _inverse; }
		auto GetIsThreeDimensional() const -> bool { return _isThreeDimensional; }

#pragma region IMathTransform members

	public:
		auto GetWkt() const -> std::string override;

		auto GetSourceDimension() const -> int override;

		auto GetTargetDimension() const -> int override;

		auto GetIsIdentity() const -> bool override;

		auto Transform(std::vector<double> const& point) const -> std::vector<double> override;

		auto GetInverse() -> std::shared_ptr<IMathTransform> override;
#pragma endregion
	};
}
