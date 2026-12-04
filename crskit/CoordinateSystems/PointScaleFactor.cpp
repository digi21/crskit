#include "pch.h"
#include "PointScaleFactor.h"
#include "../ExtensionManager.h"

using namespace CrsKit::CoordinateTransformations::Algorithms::MapProjections;
using namespace CrsKit::Math;

namespace CrsKit::CoordinateSystems
{
	namespace
	{
		auto CreateMapProjection(ProjectedCoordinateSystem const& crs) -> std::shared_ptr<MapProjectionBase>
		{
			return std::dynamic_pointer_cast<MapProjectionBase>(ExtensionManager::CreateMathTransform(crs.GetProjection(), false));
		}

		// Longitude of the prime meridian of the base CRS from Greenwich, in degrees (-3.6879 for Madrid): the projection
		// measures longitudes, and its central meridian, from that prime meridian.
		auto GetPrimeMeridianLongitudeDegrees(ProjectedCoordinateSystem const& crs) -> double
		{
			auto const primeMeridian = crs.GetGeographicCoordinateSystem()->GetPrimeMeridian();
			return RADIANS_TO_DEGREES(primeMeridian.GetLongitude() * primeMeridian.GetAngularUnit().GetRadiansPerUnit());
		}
	}

	auto SupportsPointScaleFactorAndConvergence(ProjectedCoordinateSystem const& crs) -> bool
	{
		auto const projection = CreateMapProjection(crs);
		return nullptr != projection && projection->SupportsPointScaleFactorAndConvergence();
	}

	auto GetPointScaleFactorAndConvergence(ProjectedCoordinateSystem const& crs, double longitudeDegrees, double latitudeDegrees) -> PointScaleFactorAndConvergence
	{
		auto const projection = CreateMapProjection(crs);
		if (nullptr == projection || !projection->SupportsPointScaleFactorAndConvergence())
			throw OperationNotSupportedException(std::format("The projection '{}' does not implement the point scale factor and the meridian convergence.", crs.GetProjection()->GetClassName()));

		return projection->GetPointScaleFactorAndConvergence(DEGREES_TO_RADIANS(longitudeDegrees - GetPrimeMeridianLongitudeDegrees(crs)), DEGREES_TO_RADIANS(latitudeDegrees));
	}

	auto GetNumericalPointScaleFactorAndConvergence(ProjectedCoordinateSystem const& crs, double longitudeDegrees, double latitudeDegrees) -> PointScaleFactorAndConvergence
	{
		auto const projection = CreateMapProjection(crs);
		if (nullptr == projection)
			throw OperationNotSupportedException(std::format("The projection '{}' is not a map projection.", crs.GetProjection()->GetClassName()));

		return projection->GetNumericalPointScaleFactorAndConvergence(DEGREES_TO_RADIANS(longitudeDegrees - GetPrimeMeridianLongitudeDegrees(crs)), DEGREES_TO_RADIANS(latitudeDegrees));
	}
}
