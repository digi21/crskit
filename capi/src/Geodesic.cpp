#include "CApiInternal.h"

#include <cmath>
#include <format>

#include "CoordinateTransformations/Algorithms/Geodesic.h"
#include "Mathematics/Angles.h"

using namespace CrsKit;
using namespace CrsKit::Math;
using namespace CrsKitC;

namespace
{
	auto CreateGeodesic(double semiMajorAxis, double flattening) -> CoordinateTransformations::Algorithms::Geodesic
	{
		if (!std::isfinite(semiMajorAxis) || !(semiMajorAxis > 0.0))
			ThrowInvalidArgument(std::format("semi_major_axis is {}; it must be finite and greater than 0.", semiMajorAxis));
		if (!std::isfinite(flattening) || flattening < 0.0 || !(flattening < 1.0))
			ThrowInvalidArgument(std::format("flattening is {}; it must be at least 0 and less than 1.", flattening));
		return { semiMajorAxis, flattening };
	}

	auto RequireLatitude(double latitude) -> void
	{
		if (!std::isfinite(latitude) || std::fabs(latitude) > 90.0)
			throw CoordinateOutsideDomainException{ std::format("Latitude {} must be finite, at least -90 degrees and at most 90 degrees.", latitude) };
	}

	auto RequireFinite(double value) -> void
	{
		if (!std::isfinite(value))
			throw CoordinateOutsideDomainException{ "The point has a non-finite value." };
	}
}

extern "C"
{
	CRSKIT_C_API crskit_status crskit_geodesic_inverse(double semi_major_axis, double flattening, const double* latitude1_longitude1_latitude2_longitude2,
		double* distances, double* azimuths1, size_t point_count, int32_t* point_status) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&]
		{
			auto const geodesic = CreateGeodesic(semi_major_axis, flattening);
			RequireBatch(point_count, 4, latitude1_longitude1_latitude2_longitude2, distances);
			RequireBatch(point_count, 4, latitude1_longitude1_latitude2_longitude2, azimuths1);
			auto const* input = latitude1_longitude1_latitude2_longitude2;
			return RunBatch(point_count, point_status,
				[&](std::size_t pointIndex)
				{
					auto const latitude1 = input[4 * pointIndex], longitude1 = input[4 * pointIndex + 1], latitude2 = input[4 * pointIndex + 2], longitude2 = input[4 * pointIndex + 3];
					RequireLatitude(latitude1);
					RequireLatitude(latitude2);
					RequireFinite(longitude1);
					RequireFinite(longitude2);
					double distance{}, azimuth{};
					geodesic.Inverse(DEGREES_TO_RADIANS(latitude1), DEGREES_TO_RADIANS(longitude1), DEGREES_TO_RADIANS(latitude2), DEGREES_TO_RADIANS(longitude2), distance, azimuth);
					auto const azimuthDegrees = RADIANS_TO_DEGREES(azimuth);
					if (!std::isfinite(distance) || !std::isfinite(azimuthDegrees))
						throw CoordinateOutsideDomainException{ "The inverse geodesic problem has no solution for the points." };
					distances[pointIndex] = distance;
					azimuths1[pointIndex] = azimuthDegrees;
				},
				[&](std::size_t pointIndex)
				{
					distances[pointIndex] = kNaN;
					azimuths1[pointIndex] = kNaN;
				});
		});
	}

	CRSKIT_C_API crskit_status crskit_geodesic_direct(double semi_major_axis, double flattening, const double* latitude1_longitude1_azimuth1,
		const double* distances, double* latitude2_longitude2, size_t point_count, int32_t* point_status) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&]
		{
			auto const geodesic = CreateGeodesic(semi_major_axis, flattening);
			RequireBatch(point_count, 3, latitude1_longitude1_azimuth1, latitude2_longitude2);
			RequireBatch(point_count, 3, distances, latitude2_longitude2);
			if (0 != point_count && static_cast<void const*>(latitude1_longitude1_azimuth1) == static_cast<void const*>(latitude2_longitude2))
				ThrowInvalidArgument("latitude1_longitude1_azimuth1 and latitude2_longitude2 are the same array, but they have 3 and 2 values per point.");
			auto const* input = latitude1_longitude1_azimuth1;
			return RunBatch(point_count, point_status,
				[&](std::size_t pointIndex)
				{
					auto const latitude1 = input[3 * pointIndex], longitude1 = input[3 * pointIndex + 1], azimuth1 = input[3 * pointIndex + 2], distance = distances[pointIndex];
					RequireLatitude(latitude1);
					RequireFinite(longitude1);
					RequireFinite(azimuth1);
					RequireFinite(distance);
					double latitude2{}, longitude2{};
					geodesic.Direct(DEGREES_TO_RADIANS(latitude1), DEGREES_TO_RADIANS(longitude1), DEGREES_TO_RADIANS(azimuth1), distance, latitude2, longitude2);
					auto const latitude2Degrees = RADIANS_TO_DEGREES(latitude2);
					auto const longitude2Degrees = RADIANS_TO_DEGREES(longitude2);
					if (!std::isfinite(latitude2Degrees) || !std::isfinite(longitude2Degrees))
						throw CoordinateOutsideDomainException{ "The direct geodesic problem has no solution for the point." };
					latitude2_longitude2[2 * pointIndex] = latitude2Degrees;
					latitude2_longitude2[2 * pointIndex + 1] = longitude2Degrees;
				},
				[&](std::size_t pointIndex)
				{
					latitude2_longitude2[2 * pointIndex] = kNaN;
					latitude2_longitude2[2 * pointIndex + 1] = kNaN;
				});
		});
	}
}
