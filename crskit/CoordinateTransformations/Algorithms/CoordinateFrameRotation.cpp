#include "pch.h"
#include "../../CoordinateSystems/Projection.h"
#include "Afine.h"
#include "CoordinateFrameRotation.h"

using namespace CrsKit::CoordinateSystems;
using namespace std;

namespace CrsKit::CoordinateTransformations::Algorithms
{
	namespace
	{
		// Translations in metres, rotations in degrees, scale difference in parts per million.
		auto CreateCoordinateFrameRotationParametersFromProjection(std::shared_ptr<IProjection> const& parameters) -> std::shared_ptr<IProjection>
		{
			return Affine::CreateCoordinateFrameRotationParameters(
				get<double>(parameters->GetParameter("x_axis_translation").GetValue()),
				get<double>(parameters->GetParameter("y_axis_translation").GetValue()),
				get<double>(parameters->GetParameter("z_axis_translation").GetValue()),
				get<double>(parameters->GetParameter("x_axis_rotation").GetValue()),
				get<double>(parameters->GetParameter("y_axis_rotation").GetValue()),
				get<double>(parameters->GetParameter("z_axis_rotation").GetValue()),
				get<double>(parameters->GetParameter("scale_difference").GetValue()));
		}
	}

	CoordinateFrameRotation::CoordinateFrameRotation(double dx, double dy, double dz, double rX, double rY, double rZ, double dS)
		: Affine{CreateCoordinateFrameRotationParameters(dx, dy, dz, rX, rY, rZ, dS), false}
	{
	}

	CoordinateFrameRotation::CoordinateFrameRotation(std::shared_ptr<IProjection> const& parameters)
		: Affine(CreateCoordinateFrameRotationParametersFromProjection(parameters), false)
	{
	}

	CoordinateFrameRotation::CoordinateFrameRotation(std::shared_ptr<IProjection> const& parameters, bool inverse)
		: Affine(CreateCoordinateFrameRotationParametersFromProjection(parameters), inverse)
	{
	}
}
