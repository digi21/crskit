#include "pch.h"
#include "../../CoordinateSystems/Projection.h"
#include "Afine.h"
#include "CoordinateFrameRotation.h"

using namespace CrsKit::CoordinateSystems;

namespace CrsKit::CoordinateTransformations::Algorithms
{
	namespace
	{
		// sign is 1 to read the parameters and -1 to read the parameters of the reverse.
		auto ReadParameters(std::shared_ptr<IProjection> const& parameters, double sign) -> std::array<double, 7>
		{
			return {
				sign * std::get<double>(parameters->GetParameter("x_axis_translation").GetValue()),
				sign * std::get<double>(parameters->GetParameter("y_axis_translation").GetValue()),
				sign * std::get<double>(parameters->GetParameter("z_axis_translation").GetValue()),
				sign * std::get<double>(parameters->GetParameter("x_axis_rotation").GetValue()),
				sign * std::get<double>(parameters->GetParameter("y_axis_rotation").GetValue()),
				sign * std::get<double>(parameters->GetParameter("z_axis_rotation").GetValue()),
				sign * std::get<double>(parameters->GetParameter("scale_difference").GetValue()) };
		}
	}

	CoordinateFrameRotation::CoordinateFrameRotation(std::array<double, 7> const& parameters)
		: Affine{CreateCoordinateFrameRotationParameters(parameters[0], parameters[1], parameters[2], parameters[3], parameters[4], parameters[5], parameters[6]), false}
		, _parameters{parameters}
	{
	}

	CoordinateFrameRotation::CoordinateFrameRotation(double translationXInMetres, double translationYInMetres, double translationZInMetres, double rotationXInDegrees, double rotationYInDegrees, double rotationZInDegrees, double scaleDifferenceInPartsPerMillion)
		: CoordinateFrameRotation(std::array<double, 7>{ translationXInMetres, translationYInMetres, translationZInMetres, rotationXInDegrees, rotationYInDegrees, rotationZInDegrees, scaleDifferenceInPartsPerMillion })
	{
	}

	CoordinateFrameRotation::CoordinateFrameRotation(std::shared_ptr<IProjection> const& parameters)
		: CoordinateFrameRotation(ReadParameters(parameters, 1.0))
	{
	}

	CoordinateFrameRotation::CoordinateFrameRotation(std::shared_ptr<IProjection> const& parameters, bool inverse)
		: CoordinateFrameRotation(ReadParameters(parameters, inverse ? -1.0 : 1.0))
	{
	}

	auto CoordinateFrameRotation::GetWkt() const -> std::string
	{
		return std::format(
			"PARAM_MT[\"coordinate_frame_rotation\", PARAMETER[\"x_axis_translation\", {:.17g}], PARAMETER[\"y_axis_translation\", {:.17g}], "
			"PARAMETER[\"z_axis_translation\", {:.17g}], PARAMETER[\"x_axis_rotation\", {:.17g}], PARAMETER[\"y_axis_rotation\", {:.17g}], "
			"PARAMETER[\"z_axis_rotation\", {:.17g}], PARAMETER[\"scale_difference\", {:.17g}]]",
			_parameters[0], _parameters[1], _parameters[2], _parameters[3], _parameters[4], _parameters[5], _parameters[6]);
	}

	auto CoordinateFrameRotation::GetInverse() -> std::shared_ptr<IMathTransform>
	{
		if (nullptr == _reverseTransformation)
			_reverseTransformation = std::make_shared<CoordinateFrameRotation>(
				-_parameters[0], -_parameters[1], -_parameters[2], -_parameters[3], -_parameters[4], -_parameters[5], -_parameters[6]);
		return _reverseTransformation;
	}
}
