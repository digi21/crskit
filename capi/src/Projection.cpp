#include "CApiInternal.h"

#include <cmath>
#include <format>
#include <vector>

#include "Mathematics/Angles.h"
using namespace CrsKit;
using namespace CrsKit::Math;
using namespace CrsKitC;

namespace
{
	auto RequireProjectedHandle(crskit_crs const* projected) -> crskit_crs const&
	{
		RequireNotNull(projected, "projected");
		if (CRSKIT_CRS_KIND_PROJECTED != projected->info.kind)
			ThrowInvalidArgument("projected is not a projected CRS.");
		return *projected;
	}

	auto RequireEastingNorthingProjection(crskit_crs const* projected) -> crskit_crs const&
	{
		auto const& handle = RequireProjectedHandle(projected);
		if (!handle.projectionReturnsEastingNorthing)
			throw ApiError{ CRSKIT_E_NOT_SUPPORTED, std::format("The projection of '{}' does not convert to easting and northing.", handle.crs->GetName()) };
		return handle;
	}

	auto RequireEllipsoidHandle(crskit_crs const* geographic) -> crskit_crs const&
	{
		RequireNotNull(geographic, "geographic");
		if (nullptr == geographic->geodeticToGeocentric)
			ThrowInvalidArgument(std::format("'{}' has no ellipsoid.", geographic->crs->GetName()));
		return *geographic;
	}

	auto RequireFiniteCoordinates(double first, double second) -> void
	{
		if (!std::isfinite(first) || !std::isfinite(second))
			throw CoordinateOutsideDomainException{ "The point has a non-finite coordinate." };
	}

	auto RequireFiniteResult(double first, double second) -> void
	{
		if (!std::isfinite(first) || !std::isfinite(second))
			throw CoordinateOutsideDomainException{ "The point is outside the domain of the projection: the result is not finite." };
	}

	// Longitude in radians from the base prime meridian, reduced to [-pi, pi] as MapProjectionBase::Transform does.
	auto ConvertGreenwichLongitudeDegreesToPrimeMeridianRadians(crskit_crs const& handle, double longitudeDegrees) -> double
	{
		return std::remainder(DEGREES_TO_RADIANS(longitudeDegrees - handle.primeMeridianLongitudeDegrees), 2 * M_PI);
	}

	auto FillPairWithNaN(double* values, std::size_t pointIndex) -> void
	{
		values[2 * pointIndex] = kNaN;
		values[2 * pointIndex + 1] = kNaN;
	}

	auto FillTripleWithNaN(double* values, std::size_t pointIndex) -> void
	{
		values[3 * pointIndex] = kNaN;
		values[3 * pointIndex + 1] = kNaN;
		values[3 * pointIndex + 2] = kNaN;
	}

	// Applies a 3-to-3 transform to every point; input and output are in the order (first, second, third) of the C API
	// and toTransform/fromTransform reorder them for the transform.
	template <typename ToTransform, typename FromTransform>
	auto ConvertTriples(CoordinateTransformations::IMathTransform const& transform, double const* input, double* output, std::size_t pointCount, std::int32_t* pointStatus,
		ToTransform&& toTransform, FromTransform&& fromTransform) -> crskit_status
	{
		return RunBatch(pointCount, pointStatus,
			[&](std::size_t pointIndex)
			{
				auto const a = input[3 * pointIndex], b = input[3 * pointIndex + 1], c = input[3 * pointIndex + 2];
				if (!std::isfinite(a) || !std::isfinite(b) || !std::isfinite(c))
					throw CoordinateOutsideDomainException{ "The point has a non-finite coordinate." };
				auto const result = transform.Transform(toTransform(a, b, c));
				auto const ordered = fromTransform(result);
				if (!std::isfinite(ordered[0]) || !std::isfinite(ordered[1]) || !std::isfinite(ordered[2]))
					throw CoordinateOutsideDomainException{ "The coordinate conversion produced a non-finite output coordinate." };
				output[3 * pointIndex] = ordered[0];
				output[3 * pointIndex + 1] = ordered[1];
				output[3 * pointIndex + 2] = ordered[2];
			},
			[&](std::size_t pointIndex) { FillTripleWithNaN(output, pointIndex); });
	}
}

extern "C"
{
	CRSKIT_C_API crskit_status crskit_projection_forward(const crskit_crs* projected, const double* latitude_longitude,
		double* easting_northing, size_t point_count, int32_t* point_status) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&]
		{
			auto const& handle = RequireEastingNorthingProjection(projected);
			RequireBatch(point_count, 2, latitude_longitude, easting_northing);
			auto const& projection = *handle.projection;
			return RunBatch(point_count, point_status,
				[&](std::size_t pointIndex)
				{
					auto const latitude = latitude_longitude[2 * pointIndex];
					auto const longitude = latitude_longitude[2 * pointIndex + 1];
					RequireFiniteCoordinates(latitude, longitude);
					double easting{}, northing{};
					projection.Geo2Proj(ConvertGreenwichLongitudeDegreesToPrimeMeridianRadians(handle, longitude), DEGREES_TO_RADIANS(latitude), easting, northing);
					RequireFiniteResult(easting, northing);
					easting_northing[2 * pointIndex] = easting;
					easting_northing[2 * pointIndex + 1] = northing;
				},
				[&](std::size_t pointIndex) { FillPairWithNaN(easting_northing, pointIndex); });
		});
	}

	CRSKIT_C_API crskit_status crskit_projection_inverse(const crskit_crs* projected, const double* easting_northing,
		double* latitude_longitude, size_t point_count, int32_t* point_status) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&]
		{
			auto const& handle = RequireEastingNorthingProjection(projected);
			RequireBatch(point_count, 2, easting_northing, latitude_longitude);
			auto const& projection = *handle.projection;
			return RunBatch(point_count, point_status,
				[&](std::size_t pointIndex)
				{
					auto const easting = easting_northing[2 * pointIndex];
					auto const northing = easting_northing[2 * pointIndex + 1];
					RequireFiniteCoordinates(easting, northing);
					double lambda{}, phi{};
					projection.Proj2Geo(easting, northing, lambda, phi);
					RequireFiniteResult(lambda, phi);
					// As MapProjectionBase::Transform: the longitude from the base prime meridian in [-180, 180] degrees.
					auto const longitudeFromPrimeMeridian = RADIANS_TO_DEGREES(std::remainder(lambda, 2 * M_PI));
					latitude_longitude[2 * pointIndex] = RADIANS_TO_DEGREES(phi);
					latitude_longitude[2 * pointIndex + 1] = 0.0 == handle.primeMeridianLongitudeDegrees ? longitudeFromPrimeMeridian : longitudeFromPrimeMeridian + handle.primeMeridianLongitudeDegrees;
				},
				[&](std::size_t pointIndex) { FillPairWithNaN(latitude_longitude, pointIndex); });
		});
	}

	CRSKIT_C_API crskit_status crskit_projection_get_point_scale_factor_and_convergence_support(const crskit_crs* projected, int32_t* supported) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&]
		{
			auto const& handle = RequireProjectedHandle(projected);
			RequireNotNull(supported, "supported");
			*supported = nullptr != handle.projection && handle.projection->SupportsPointScaleFactorAndConvergence() ? 1 : 0;
			return CRSKIT_OK;
		});
	}

	CRSKIT_C_API crskit_status crskit_projection_get_point_scale_factor_and_convergence(const crskit_crs* projected, const double* latitude_longitude,
		double* scale_factors, double* convergences, size_t point_count, int32_t* point_status) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&]
		{
			auto const& handle = RequireProjectedHandle(projected);
			if (nullptr == handle.projection || !handle.projection->SupportsPointScaleFactorAndConvergence())
				throw OperationNotSupportedException{ std::format("The projection of '{}' does not implement the point scale factor and the meridian convergence.", handle.crs->GetName()) };
			RequireBatch(point_count, 2, latitude_longitude, scale_factors);
			RequireBatch(point_count, 1, latitude_longitude, convergences);
			auto const& projection = *handle.projection;
			return RunBatch(point_count, point_status,
				[&](std::size_t pointIndex)
				{
					auto const latitude = latitude_longitude[2 * pointIndex];
					auto const longitude = latitude_longitude[2 * pointIndex + 1];
					RequireFiniteCoordinates(latitude, longitude);
					// The same expression as CrsKit::CoordinateSystems::GetPointScaleFactorAndConvergence.
					auto const result = projection.GetPointScaleFactorAndConvergence(DEGREES_TO_RADIANS(longitude - handle.primeMeridianLongitudeDegrees), DEGREES_TO_RADIANS(latitude));
					auto const convergenceDegrees = RADIANS_TO_DEGREES(result.ConvergenceRadians);
					RequireFiniteResult(result.ScaleFactor, convergenceDegrees);
					if (!(result.ScaleFactor > 0.0))
						throw CoordinateOutsideDomainException{ "The point scale factor or the meridian convergence is not finite or the scale factor is not positive at this point." };
					scale_factors[pointIndex] = result.ScaleFactor;
					convergences[pointIndex] = convergenceDegrees;
				},
				[&](std::size_t pointIndex)
				{
					scale_factors[pointIndex] = kNaN;
					convergences[pointIndex] = kNaN;
				});
		});
	}

	CRSKIT_C_API crskit_status crskit_geodetic_to_geocentric(const crskit_crs* geographic, const double* latitude_longitude_height,
		double* xyz, size_t point_count, int32_t* point_status) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&]
		{
			auto const& handle = RequireEllipsoidHandle(geographic);
			RequireBatch(point_count, 3, latitude_longitude_height, xyz);
			return ConvertTriples(*handle.geodeticToGeocentric, latitude_longitude_height, xyz, point_count, point_status,
				[](double latitude, double longitude, double height) { return std::vector<double>{ longitude, latitude, height }; },
				[](std::vector<double> const& geocentric) { return geocentric; });
		});
	}

	CRSKIT_C_API crskit_status crskit_geocentric_to_geodetic(const crskit_crs* geographic, const double* xyz,
		double* latitude_longitude_height, size_t point_count, int32_t* point_status) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&]
		{
			auto const& handle = RequireEllipsoidHandle(geographic);
			RequireBatch(point_count, 3, xyz, latitude_longitude_height);
			return ConvertTriples(*handle.geocentricToGeodetic, xyz, latitude_longitude_height, point_count, point_status,
				[](double x, double y, double z) { return std::vector<double>{ x, y, z }; },
				[](std::vector<double> const& geodetic) { return std::vector<double>{ geodetic[1], geodetic[0], geodetic[2] }; });
		});
	}
}
