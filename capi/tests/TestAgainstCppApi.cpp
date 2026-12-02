// The C API against the crskit C++ library, which main() initialises with the same EPSG database: the projection, k and
// gamma, the geodesic problems and a datum transformation give the same doubles bit for bit on Linux; on Windows only the
// geodesic problems do, and the other comparisons use the tolerances below.

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <memory>
#include <numbers>
#include <vector>

#include "TestSupport.h"

#include "CrsKit.h"
#include "CoordinateTransformations/Algorithms/Geodesic.h"
#include "Mathematics/Angles.h"

using namespace CrsKitCTests;

namespace
{
	auto CreateCppCrs(int code) -> std::shared_ptr<CrsKit::CoordinateSystems::CoordinateSystem>
	{
		return CrsKit::GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(code);
	}

	// 10 000 (latitude, longitude) points around the given centre, in degrees.
	auto CreateGrid(double centreLatitude, double centreLongitude) -> std::vector<double>
	{
		std::vector<double> points;
		for (auto row = 0; row < 100; ++row)
			for (auto column = 0; column < 100; ++column)
			{
				points.push_back(centreLatitude - 4.0 + row * 0.0817);
				points.push_back(centreLongitude - 4.0 + column * 0.0793);
			}
		return points;
	}

	// Checks numerical equality when tolerance is 0; otherwise checks that the maximum absolute difference does not exceed
	// tolerance. Prints the number of values that differ.
	auto ExpectDoublesEqualWithinTolerance(std::vector<double> const& expected, std::vector<double> const& actual, double tolerance = 0.0) -> void
	{
		ASSERT_EQ(expected.size(), actual.size());
		std::size_t differentCount{};
		double maximumDifference{};
		for (std::size_t i = 0; i < expected.size(); ++i)
			if (expected[i] != actual[i])
			{
				++differentCount;
				maximumDifference = std::max(maximumDifference, std::abs(expected[i] - actual[i]));
			}
		if (0 != differentCount)
			std::cout << "[ INFO ] " << differentCount << " of " << expected.size() << " values differ, by up to " << std::setprecision(3) << maximumDifference << "\n";
		if (0.0 == tolerance)
			EXPECT_EQ(0u, differentCount);
		else
			EXPECT_LE(maximumDifference, tolerance);
	}

	// On Windows, crskit_c uses the static C runtime (/MT) and the crskit DLL the dynamic one (/MD). Their mathematical
	// functions can return different double values, so the projection, scale factor, convergence and datum transformation
	// comparisons use these tolerances. On Linux, these comparisons require equal values.
#ifdef _WIN32
	constexpr double kProjectedCoordinateToleranceMetres = 1e-8;
	constexpr double kInverseToleranceDegrees = 1e-12;
	constexpr double kScaleFactorTolerance = 1e-14;
	constexpr double kConvergenceToleranceDegrees = 1e-12;
#else
	constexpr double kProjectedCoordinateToleranceMetres = 0.0;
	constexpr double kInverseToleranceDegrees = 0.0;
	constexpr double kScaleFactorTolerance = 0.0;
	constexpr double kConvergenceToleranceDegrees = 0.0;
#endif
}

// ED50 / UTM 30N, ETRS89 / UTM 30N, JAD69 / Jamaica National Grid (Lambert Conformal Conic 1SP) and RGF93 v1 / Lambert-93
// (Lambert Conformal Conic 2SP): crskit_projection_forward and inverse against IMathTransform::TransformPoints.
TEST(CApiAgainstCppApi, ProjectionEqualsTransformPoints)
{
	struct Case { int projectedCode; double centreLatitude; double centreLongitude; };
	for (auto const& [projectedCode, centreLatitude, centreLongitude] : { Case{ 23030, 40.0, -3.0 }, Case{ 25830, 40.0, -3.0 }, Case{ 24200, 18.0, -77.0 }, Case{ 2154, 46.5, 3.0 } })
	{
		auto const projected = std::dynamic_pointer_cast<CrsKit::CoordinateSystems::ProjectedCoordinateSystem>(CreateCppCrs(projectedCode));
		ASSERT_NE(nullptr, projected) << projectedCode;
		SCOPED_TRACE(projectedCode);
		auto const base = std::dynamic_pointer_cast<CrsKit::CoordinateSystems::CoordinateSystem>(projected->GetGeographicCoordinateSystem());
		auto const cppTransform = CrsKit::GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(base, projected)->GetMathTransform();

		auto const crs = CreateFromEpsg(projectedCode);
		ASSERT_NE(nullptr, crs);
		auto const points = CreateGrid(centreLatitude, centreLongitude);
		auto const pointCount = points.size() / 2;

		std::vector<double> forward(points.size());
		ASSERT_EQ(CRSKIT_OK, crskit_projection_forward(crs.get(), points.data(), forward.data(), pointCount, nullptr)) << LastErrorMessage();
		ExpectDoublesEqualWithinTolerance(cppTransform->TransformPoints(points), forward, kProjectedCoordinateToleranceMetres);

		std::vector<double> inverse(points.size());
		ASSERT_EQ(CRSKIT_OK, crskit_projection_inverse(crs.get(), forward.data(), inverse.data(), pointCount, nullptr)) << LastErrorMessage();
		ExpectDoublesEqualWithinTolerance(cppTransform->GetInverse()->TransformPoints(forward), inverse, kInverseToleranceDegrees);
	}
}

// k and gamma against CrsKit::CoordinateSystems::GetPointScaleFactorAndConvergence, including the Madrid and Paris prime
// meridians and the grads of EPSG 27572.
TEST(CApiAgainstCppApi, ScaleFactorAndConvergenceMatchTheCppApiWithinTolerance)
{
	struct Case { int projectedCode; double centreLatitude; double centreLongitude; };
	for (auto const& [projectedCode, centreLatitude, centreLongitude] : { Case{ 23030, 40.0, -3.0 }, Case{ 25830, 40.0, -3.0 }, Case{ 24200, 18.0, -77.0 },
		Case{ 2154, 46.5, 3.0 }, Case{ 2062, 40.0, -3.7 }, Case{ 27572, 46.8, 2.3 } })
	{
		auto const projected = std::dynamic_pointer_cast<CrsKit::CoordinateSystems::ProjectedCoordinateSystem>(CreateCppCrs(projectedCode));
		ASSERT_NE(nullptr, projected) << projectedCode;
		SCOPED_TRACE(projectedCode);
		auto const crs = CreateFromEpsg(projectedCode);
		auto const points = CreateGrid(centreLatitude, centreLongitude);
		auto const pointCount = points.size() / 2;

		std::vector<double> scaleFactors(pointCount), convergences(pointCount);
		ASSERT_EQ(CRSKIT_OK, crskit_projection_get_point_scale_factor_and_convergence(crs.get(), points.data(), scaleFactors.data(), convergences.data(), pointCount, nullptr)) << LastErrorMessage();

		std::vector<double> expectedScaleFactors(pointCount), expectedConvergences(pointCount);
		for (std::size_t i = 0; i < pointCount; ++i)
		{
			auto const expected = CrsKit::CoordinateSystems::GetPointScaleFactorAndConvergence(*projected, points[2 * i + 1], points[2 * i]);
			expectedScaleFactors[i] = expected.ScaleFactor;
			expectedConvergences[i] = CrsKit::Math::RADIANS_TO_DEGREES(expected.ConvergenceRadians);
		}
		ExpectDoublesEqualWithinTolerance(expectedScaleFactors, scaleFactors, kScaleFactorTolerance);
		ExpectDoublesEqualWithinTolerance(expectedConvergences, convergences, kConvergenceToleranceDegrees);
	}
}

TEST(CApiAgainstCppApi, GeodesicEqualsTheCppAlgorithmBitForBit)
{
	constexpr double semiMajorAxisMetres = 6378388.0, flattening = 1.0 / 297.0;
	CrsKit::CoordinateTransformations::Algorithms::Geodesic const geodesic{ semiMajorAxisMetres, flattening };
	auto const grid = CreateGrid(40.0, -3.0);
	std::vector<double> pairs;
	for (std::size_t i = 0; i + 3 < grid.size(); i += 4)
		pairs.insert(pairs.end(), { grid[i], grid[i + 1], grid[i + 2] * -1.0, grid[i + 3] + 100.0 });
	auto const pointCount = pairs.size() / 4;

	std::vector<double> distances(pointCount), azimuths(pointCount);
	ASSERT_EQ(CRSKIT_OK, crskit_geodesic_inverse(semiMajorAxisMetres, flattening, pairs.data(), distances.data(), azimuths.data(), pointCount, nullptr)) << LastErrorMessage();

	std::vector<double> expectedDistances(pointCount), expectedAzimuths(pointCount);
	for (std::size_t i = 0; i < pointCount; ++i)
	{
		double distance{}, azimuth{};
		geodesic.Inverse(CrsKit::Math::DEGREES_TO_RADIANS(pairs[4 * i]), CrsKit::Math::DEGREES_TO_RADIANS(pairs[4 * i + 1]),
			CrsKit::Math::DEGREES_TO_RADIANS(pairs[4 * i + 2]), CrsKit::Math::DEGREES_TO_RADIANS(pairs[4 * i + 3]), distance, azimuth);
		expectedDistances[i] = distance;
		expectedAzimuths[i] = CrsKit::Math::RADIANS_TO_DEGREES(azimuth);
	}
	ExpectDoublesEqualWithinTolerance(expectedDistances, distances);
	ExpectDoublesEqualWithinTolerance(expectedAzimuths, azimuths);
}

TEST(CApiAgainstCppApi, DatumTransformationMatchesTheCppApiWithinTolerance)
{
	auto const source = CreateCppCrs(23030);
	auto const target = CreateCppCrs(25830);
	CrsKit::CoordinateTransformationOptions options;
	options.selectOperation = [](std::string const&, std::string const&, std::vector<CrsKit::CoordinateTransformations::CoordinateOperation> const&) { return 1588; };
	auto const cppTransform = CrsKit::GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(source, target, options)->GetMathTransform();

	auto const ed50Utm = CreateFromEpsg(23030);
	auto const etrs89Utm = CreateFromEpsg(25830);
	auto const transformation = CreateTransformation(ed50Utm.get(), etrs89Utm.get(), 1588);
	ASSERT_NE(nullptr, transformation);

	std::vector<double> points;
	for (auto row = 0; row < 100; ++row)
		for (auto column = 0; column < 100; ++column)
		{
			points.push_back(200000.0 + column * 6000.0);
			points.push_back(4000000.0 + row * 8000.0);
		}
	std::vector<double> transformed(points.size());
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_transform(transformation.get(), points.data(), transformed.data(), points.size() / 2, nullptr)) << LastErrorMessage();
	ExpectDoublesEqualWithinTolerance(cppTransform->TransformPoints(points), transformed, kProjectedCoordinateToleranceMetres);
}
