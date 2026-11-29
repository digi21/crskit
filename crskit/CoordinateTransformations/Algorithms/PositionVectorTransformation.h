#pragma once

#include <array>
#include <memory>
#include <string>

#include "../../CoordinateSystems/IProjection.h"
#include "Afine.h"

namespace CrsKit::CoordinateTransformations::Algorithms
{
	// Position Vector transformation (1033), geocentric domain. Translations in metres, rotations in degrees, scale difference in parts per million.
	// Formulas: IOGP 373-7-2 (Guidance Note 7-2), July 2026 revision, section 4.3.3.1.
	// GetInverse applies the same formula with the signs of the translations, rotations and scale difference changed (section 4.3.3.2, Reverse), not the exact matrix inverse.
	class PositionVectorTransformation
	: public Affine
	{
		// X, Y and Z translations, X, Y and Z rotations and scale difference.
		std::array<double, 7> _parameters;
		std::shared_ptr<IMathTransform> _reverseTransformation;

		explicit PositionVectorTransformation(std::array<double, 7> const& parameters);

	public:
		PositionVectorTransformation(double translationXInMetres, double translationYInMetres, double translationZInMetres, double rotationXInDegrees, double rotationYInDegrees, double rotationZInDegrees, double scaleDifferenceInPartsPerMillion);
		explicit PositionVectorTransformation(std::shared_ptr<CoordinateSystems::IProjection> const& parameters);
		// When inverse is true, the constructor builds the reverse transformation by negating the translations, rotations and scale difference read from parameters.
		PositionVectorTransformation(std::shared_ptr<CoordinateSystems::IProjection> const& parameters, bool inverse);

		auto GetWkt() const -> std::string override;
		auto GetInverse() -> std::shared_ptr<IMathTransform> override;
	};
}
