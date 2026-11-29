#pragma once

#include <array>
#include <memory>
#include <string>

#include "../../CoordinateSystems/IProjection.h"
#include "Afine.h"

namespace CrsKit::CoordinateTransformations::Algorithms
{
	// Molodensky-Badekas transformation of 10 parameters, Coordinate Frame rotation convention, on geocentric coordinates (X, Y, Z).
	// EPSG coordinate operation method 9636.
	// Translations in metres, rotations in degrees, scale difference in parts per million, evaluation point in metres.
	// Formulas: IOGP 373-7-2 (Guidance Note 7-2), July 2026 revision, section 4.3.2.2.
	// With respect to a 7-parameter frame rotation the matrix adds an evaluation point P: Xt = M*(Xs - P) + P + t = M*Xs + (t + (I - M)*P).
	// GetInverse applies the same formula with the signs of the translations, rotations and scale difference changed and the evaluation point unchanged
	// (section 4.3.2, Reverse), not the exact matrix inverse.
	class MolodenskyBadekas
	: public Affine
	{
		// X, Y and Z translations, X, Y and Z rotations, scale difference and X, Y and Z of the evaluation point.
		std::array<double, 10> _parameters;
		std::shared_ptr<IMathTransform> _reverseTransformation;

		explicit MolodenskyBadekas(std::array<double, 10> const& parameters);

	public:
		MolodenskyBadekas(double dx, double dy, double dz, double rx, double ry, double rz, double ds, double px, double py, double pz);
		explicit MolodenskyBadekas(std::shared_ptr<CoordinateSystems::IProjection> const& parameters);
		// When inverse is true, the constructor builds the reverse transformation by negating the translations, rotations and scale difference read from parameters and preserving the evaluation point.
		MolodenskyBadekas(std::shared_ptr<CoordinateSystems::IProjection> const& parameters, bool inverse);

		auto GetWkt() const -> std::string override;
		auto GetInverse() -> std::shared_ptr<IMathTransform> override;
	};
}
