// Map projection of projected CRSs (forward, inverse, k and gamma) and the geocentric conversion.

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

#include "TestSupport.h"

using namespace CrsKitCTests;

namespace
{
	struct TransverseMercatorReference
	{
		int ellipsoidIndex;
		double latitude;
		double longitudeFromCentralMeridian;
		double scaleFactor;
		double convergenceDegrees;
	};

	struct ConicReference
	{
		int caseIndex;
		double latitude;
		double longitudeFromCentralMeridian;
		double scaleFactor;
		double convergenceDegrees;
	};

#include "../../tests/data/PointScaleFactorReference.inc"

	struct EllipsoidDefinition
	{
		char const* name;
		double semiMajorAxis;
		double inverseFlattening;
	};

	// Same ellipsoids and conic cases as tests/TestPointScaleFactor.cpp.
	constexpr EllipsoidDefinition kEllipsoids[] = {
		{ "GRS 1980", 6378137.0, 298.257222101 },
		{ "International 1924", 6378388.0, 297.0 },
		{ "WGS 84", 6378137.0, 298.257223563 },
	};
	constexpr EllipsoidDefinition kStruve1860{ "Struve 1860", 6378298.3, 294.73 };
	constexpr EllipsoidDefinition kClarke1866{ "Clarke 1866", 6378206.4, 294.9786982138982 };
	constexpr EllipsoidDefinition kClarke1880{ "Clarke 1880 (RGS)", 6378249.145, 293.465 };

	auto CreateGeographic(EllipsoidDefinition const& ellipsoid) -> Crs
	{
		return CreateGeographicFromEllipsoid(ellipsoid.name, ellipsoid.semiMajorAxis, ellipsoid.inverseFlattening);
	}

	auto TransverseMercatorParameters(double latitudeOfOrigin, double centralMeridian, double scaleFactor) -> crskit_projection_parameters
	{
		crskit_projection_parameters parameters{};
		parameters.method_epsg_code = CRSKIT_METHOD_TRANSVERSE_MERCATOR;
		parameters.latitude_of_origin = latitudeOfOrigin;
		parameters.central_meridian = centralMeridian;
		parameters.scale_factor = scaleFactor;
		parameters.false_easting = 500000.0;
		return parameters;
	}

	auto Lambert1SpParameters(double latitudeOfOrigin, double centralMeridian, double scaleFactor) -> crskit_projection_parameters
	{
		crskit_projection_parameters parameters{};
		parameters.method_epsg_code = CRSKIT_METHOD_LCC_1SP;
		parameters.latitude_of_origin = latitudeOfOrigin;
		parameters.central_meridian = centralMeridian;
		parameters.scale_factor = scaleFactor;
		parameters.false_easting = 600000.0;
		parameters.false_northing = 200000.0;
		return parameters;
	}

	auto Lambert2SpParameters(double latitudeOfFalseOrigin, double centralMeridian, double firstParallel, double secondParallel) -> crskit_projection_parameters
	{
		crskit_projection_parameters parameters{};
		parameters.method_epsg_code = CRSKIT_METHOD_LCC_2SP;
		parameters.latitude_of_origin = latitudeOfFalseOrigin;
		parameters.central_meridian = centralMeridian;
		parameters.standard_parallel_1 = firstParallel;
		parameters.standard_parallel_2 = secondParallel;
		parameters.false_easting = 700000.0;
		parameters.false_northing = 6600000.0;
		return parameters;
	}

	struct ScaleFactorAndConvergence
	{
		double scaleFactor;
		double convergenceDegrees;
	};

	auto ComputeScaleFactorAndConvergence(crskit_crs const* crs, double latitude, double longitude) -> ScaleFactorAndConvergence
	{
		double const point[]{ latitude, longitude };
		ScaleFactorAndConvergence result{};
		EXPECT_EQ(CRSKIT_OK, crskit_projection_get_point_scale_factor_and_convergence(crs, point, &result.scaleFactor, &result.convergenceDegrees, 1, nullptr)) << LastErrorMessage();
		return result;
	}
}

TEST(CApiProjection, ForwardOnTheCentralMeridianOfUtm30N)
{
	auto const crs = CreateFromEpsg(25830);
	double const point[]{ 40.0, -3.0 };
	double result[2]{};
	ASSERT_EQ(CRSKIT_OK, crskit_projection_forward(crs.get(), point, result, 1, nullptr)) << LastErrorMessage();
	EXPECT_NEAR(500000.0, result[0], 1e-9);
	// 0.9996 times the meridian arc of GRS 1980 from the equator to 40 degrees (4 429 529.030 m).
	EXPECT_NEAR(4427757.219, result[1], 2e-3);
}

TEST(CApiProjection, ForwardEqualsTheTransformationFromTheBaseCrsBitForBit)
{
	for (auto const [geographicCode, projectedCode] : { std::pair{ 4258, 25830 }, std::pair{ 4230, 23030 }, std::pair{ 4171, 2154 } })
	{
		auto const geographic = CreateFromEpsg(geographicCode);
		auto const projected = CreateFromEpsg(projectedCode);
		auto const transformation = CreateTransformation(geographic.get(), projected.get(), 0);
		ASSERT_NE(nullptr, transformation);

		std::vector<double> points;
		for (auto latitude = 36.0; latitude <= 44.0; latitude += 0.37)
			for (auto longitude = -9.0; longitude <= 3.5; longitude += 0.41)
			{
				points.push_back(latitude);
				points.push_back(longitude);
			}
		auto const pointCount = points.size() / 2;
		std::vector<double> projectedPoints(points.size()), transformedPoints(points.size());
		ASSERT_EQ(CRSKIT_OK, crskit_projection_forward(projected.get(), points.data(), projectedPoints.data(), pointCount, nullptr)) << LastErrorMessage();
		ASSERT_EQ(CRSKIT_OK, crskit_transformation_transform(transformation.get(), points.data(), transformedPoints.data(), pointCount, nullptr)) << LastErrorMessage();
		for (std::size_t i = 0; i < points.size(); ++i)
			ASSERT_EQ(transformedPoints[i], projectedPoints[i]) << projectedCode << " " << i;
	}
}

TEST(CApiProjection, InverseRoundTrip)
{
	auto const crs = CreateFromEpsg(23030);
	std::vector<double> points{ 40.4, -3.7, 36.0, -6.0, 43.5, 0.5, 28.1, -15.4 };
	std::vector<double> projected(points.size()), geographic(points.size());
	ASSERT_EQ(CRSKIT_OK, crskit_projection_forward(crs.get(), points.data(), projected.data(), 4, nullptr));
	ASSERT_EQ(CRSKIT_OK, crskit_projection_inverse(crs.get(), projected.data(), geographic.data(), 4, nullptr));
	for (std::size_t i = 0; i < points.size(); ++i)
		EXPECT_NEAR(points[i], geographic[i], 1e-9) << i;
}

TEST(CApiProjection, MadridPrimeMeridianTakesLongitudesFromGreenwich)
{
	// EPSG 2062 Madrid 1870 (Madrid) / Spain: the central meridian is the Madrid prime meridian, 3 41' 14.55" W of Greenwich.
	auto const crs = CreateFromEpsg(2062);
	auto const madrid = -(3.0 + 41.0 / 60.0 + 14.55 / 3600.0);
	double const point[]{ 40.0, madrid };
	double result[2]{};
	ASSERT_EQ(CRSKIT_OK, crskit_projection_forward(crs.get(), point, result, 1, nullptr)) << LastErrorMessage();
	EXPECT_NEAR(600000.0, result[0], 1e-6);
	double back[2]{};
	ASSERT_EQ(CRSKIT_OK, crskit_projection_inverse(crs.get(), result, back, 1, nullptr));
	EXPECT_NEAR(40.0, back[0], 1e-9);
	EXPECT_NEAR(madrid, back[1], 1e-9);

	auto const onCentralMeridian = ComputeScaleFactorAndConvergence(crs.get(), 40.0, madrid);
	EXPECT_NEAR(0.9988085293, onCentralMeridian.scaleFactor, 1e-12);
	EXPECT_NEAR(0.0, onCentralMeridian.convergenceDegrees, 1e-12);
}

TEST(CApiProjection, NaNInputFailsOnlyThatPoint)
{
	auto const crs = CreateFromEpsg(25830);
	double const points[]{ 40.0, -3.0, std::nan(""), -3.0, 41.0, -2.0 };
	double result[6]{};
	int32_t status[3]{ 99, 99, 99 };
	ASSERT_EQ(CRSKIT_SOME_POINTS_FAILED, crskit_projection_forward(crs.get(), points, result, 3, status));
	EXPECT_EQ(CRSKIT_OK, status[0]);
	EXPECT_EQ(CRSKIT_E_COORDINATE_OUTSIDE_DOMAIN, status[1]);
	EXPECT_EQ(CRSKIT_OK, status[2]);
	EXPECT_TRUE(std::isnan(result[2]));
	EXPECT_TRUE(std::isnan(result[3]));
	EXPECT_NE(std::string::npos, LastErrorMessage().find("Point 1")) << LastErrorMessage();

	double single[2]{};
	ASSERT_EQ(CRSKIT_OK, crskit_projection_forward(crs.get(), points + 4, single, 1, nullptr));
	EXPECT_EQ(single[0], result[4]);
	EXPECT_EQ(single[1], result[5]);

	// Without point_status the batch still reports the failure.
	EXPECT_EQ(CRSKIT_SOME_POINTS_FAILED, crskit_projection_forward(crs.get(), points, result, 3, nullptr));
	EXPECT_EQ(CRSKIT_SOME_POINTS_FAILED, crskit_projection_inverse(crs.get(), points, result, 3, status));
	EXPECT_EQ(CRSKIT_E_COORDINATE_OUTSIDE_DOMAIN, status[1]);
}

TEST(CApiProjection, InputAndOutputCanBeTheSameArray)
{
	auto const crs = CreateFromEpsg(25830);
	double const original[]{ 40.0, -3.5, 42.0, -1.0 };
	double separate[4]{};
	ASSERT_EQ(CRSKIT_OK, crskit_projection_forward(crs.get(), original, separate, 2, nullptr));
	double inPlace[]{ 40.0, -3.5, 42.0, -1.0 };
	ASSERT_EQ(CRSKIT_OK, crskit_projection_forward(crs.get(), inPlace, inPlace, 2, nullptr));
	for (auto i = 0; i < 4; ++i)
		EXPECT_EQ(separate[i], inPlace[i]) << i;
	ASSERT_EQ(CRSKIT_OK, crskit_projection_inverse(crs.get(), inPlace, inPlace, 2, nullptr));
	for (auto i = 0; i < 4; ++i)
		EXPECT_NEAR(original[i], inPlace[i], 1e-9) << i;
}

TEST(CApiProjection, ProjectionFunctionsRejectCrsThatAreNotProjected)
{
	auto const geographic = CreateFromEpsg(4258);
	double point[]{ 40.0, -3.0 };
	int32_t supported{};
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_projection_forward(geographic.get(), point, point, 1, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_projection_get_point_scale_factor_and_convergence_support(geographic.get(), &supported));
}

TEST(CApiProjection, TransverseMercatorScaleFactorAndConvergenceMatchGeographicLib)
{
	std::vector<Crs> geographic, projected;
	for (auto const& ellipsoid : kEllipsoids)
	{
		geographic.push_back(CreateGeographic(ellipsoid));
		projected.push_back(CreateProjected(geographic.back().get(), TransverseMercatorParameters(0.0, 0.0, 0.9996)));
	}

	double maximumScaleFactorDifference{}, maximumConvergenceDifferenceArcSeconds{};
	for (auto const& row : kTransverseMercatorReferences)
	{
		auto const actual = ComputeScaleFactorAndConvergence(projected[row.ellipsoidIndex].get(), row.latitude, row.longitudeFromCentralMeridian);
		maximumScaleFactorDifference = std::max(maximumScaleFactorDifference, std::abs(actual.scaleFactor - row.scaleFactor));
		maximumConvergenceDifferenceArcSeconds = std::max(maximumConvergenceDifferenceArcSeconds, std::abs(actual.convergenceDegrees - row.convergenceDegrees) * 3600.0);
	}
	EXPECT_LE(maximumScaleFactorDifference, 1e-12);
	EXPECT_LE(maximumConvergenceDifferenceArcSeconds, 1e-7);
}

TEST(CApiProjection, LambertScaleFactorAndConvergenceMatchGeographicLib)
{
	std::vector<Crs> geographic;
	for (auto const& ellipsoid : { kClarke1880, kStruve1860, kEllipsoids[0], kClarke1866 })
		geographic.push_back(CreateGeographic(ellipsoid));
	std::vector<Crs> projected;
	projected.push_back(CreateProjected(geographic[0].get(), Lambert1SpParameters(18.0, -77.0, 1.0)));
	projected.push_back(CreateProjected(geographic[1].get(), Lambert1SpParameters(40.0, 0.0, 0.9988085293)));
	projected.push_back(CreateProjected(geographic[2].get(), Lambert1SpParameters(-25.0, -60.0, 0.9996)));
	projected.push_back(CreateProjected(geographic[3].get(), Lambert2SpParameters(27.0 + 50.0 / 60.0, -99.0, 28.0 + 23.0 / 60.0, 30.0 + 17.0 / 60.0)));
	projected.push_back(CreateProjected(geographic[2].get(), Lambert2SpParameters(46.5, 3.0, 49.0, 44.0)));
	projected.push_back(CreateProjected(geographic[2].get(), Lambert2SpParameters(-39.0, -71.0, -33.0, -45.0)));
	constexpr double centralMeridians[] = { -77.0, 0.0, -60.0, -99.0, 3.0, -71.0 };

	double maximumScaleFactorDifference{}, maximumConvergenceDifferenceArcSeconds{};
	for (auto const& row : kConicReferences)
	{
		auto const actual = ComputeScaleFactorAndConvergence(projected[row.caseIndex].get(), row.latitude, centralMeridians[row.caseIndex] + row.longitudeFromCentralMeridian);
		maximumScaleFactorDifference = std::max(maximumScaleFactorDifference, std::abs(actual.scaleFactor - row.scaleFactor));
		maximumConvergenceDifferenceArcSeconds = std::max(maximumConvergenceDifferenceArcSeconds, std::abs(actual.convergenceDegrees - row.convergenceDegrees) * 3600.0);
	}
	EXPECT_LE(maximumScaleFactorDifference, 1e-13);
	EXPECT_LE(maximumConvergenceDifferenceArcSeconds, 1e-9);
}

TEST(CApiProjection, ScaleFactorBatchAndNotSupportedProjection)
{
	auto const utm = CreateFromEpsg(25830);
	int32_t supported{};
	ASSERT_EQ(CRSKIT_OK, crskit_projection_get_point_scale_factor_and_convergence_support(utm.get(), &supported));
	EXPECT_EQ(1, supported);
	double const points[]{ 40.0, -3.0, std::nan(""), 0.0 };
	double k[2]{}, gamma[2]{};
	int32_t status[2]{};
	ASSERT_EQ(CRSKIT_SOME_POINTS_FAILED, crskit_projection_get_point_scale_factor_and_convergence(utm.get(), points, k, gamma, 2, status));
	EXPECT_NEAR(0.9996, k[0], 1e-12);
	EXPECT_NEAR(0.0, gamma[0], 1e-12);
	EXPECT_EQ(CRSKIT_E_COORDINATE_OUTSIDE_DOMAIN, status[1]);
	EXPECT_TRUE(std::isnan(k[1]));
	EXPECT_TRUE(std::isnan(gamma[1]));

	// EPSG 3857 WGS 84 / Pseudo-Mercator does not implement k and gamma.
	auto const pseudoMercator = CreateFromEpsg(3857);
	ASSERT_EQ(CRSKIT_OK, crskit_projection_get_point_scale_factor_and_convergence_support(pseudoMercator.get(), &supported));
	EXPECT_EQ(0, supported);
	EXPECT_EQ(CRSKIT_E_NOT_SUPPORTED, crskit_projection_get_point_scale_factor_and_convergence(pseudoMercator.get(), points, k, gamma, 1, nullptr));
	EXPECT_FALSE(LastErrorMessage().empty());
	double projected[2]{};
	EXPECT_EQ(CRSKIT_OK, crskit_projection_forward(pseudoMercator.get(), points, projected, 1, nullptr)) << LastErrorMessage();
}

TEST(CApiProjection, SouthOrientatedProjectionIsNotSupportedForEastingNorthing)
{
	// EPSG 2053 Hartebeesthoek94 / Lo29: Transverse Mercator (South Orientated).
	auto const crs = CreateFromEpsg(2053);
	ASSERT_NE(nullptr, crs);
	double point[]{ -30.0, 29.0 };
	double result[2]{};
	EXPECT_EQ(CRSKIT_E_NOT_SUPPORTED, crskit_projection_forward(crs.get(), point, result, 1, nullptr)) << LastErrorMessage();
}

TEST(CApiProjection, GeodeticToGeocentricAndBack)
{
	auto const etrs89 = CreateFromEpsg(4258);
	double const latitude = 40.4, longitude = -3.7, height = 657.0;
	double const geodetic[]{ latitude, longitude, height };
	double xyz[3]{};
	ASSERT_EQ(CRSKIT_OK, crskit_geodetic_to_geocentric(etrs89.get(), geodetic, xyz, 1, nullptr)) << LastErrorMessage();

	constexpr double a = 6378137.0, f = 1.0 / 298.257222101, e2 = 2 * f - f * f;
	auto const phi = latitude * std::numbers::pi / 180.0, lambda = longitude * std::numbers::pi / 180.0;
	auto const nu = a / std::sqrt(1 - e2 * std::sin(phi) * std::sin(phi));
	EXPECT_NEAR((nu + height) * std::cos(phi) * std::cos(lambda), xyz[0], 1e-6);
	EXPECT_NEAR((nu + height) * std::cos(phi) * std::sin(lambda), xyz[1], 1e-6);
	EXPECT_NEAR(((1 - e2) * nu + height) * std::sin(phi), xyz[2], 1e-6);

	double back[3]{};
	ASSERT_EQ(CRSKIT_OK, crskit_geocentric_to_geodetic(etrs89.get(), xyz, back, 1, nullptr));
	EXPECT_NEAR(latitude, back[0], 1e-9);
	EXPECT_NEAR(longitude, back[1], 1e-9);
	EXPECT_NEAR(height, back[2], 1e-4);

	// A projected CRS uses the ellipsoid of its datum; a vertical CRS has none.
	auto const utm = CreateFromEpsg(25830);
	double fromProjected[3]{};
	ASSERT_EQ(CRSKIT_OK, crskit_geodetic_to_geocentric(utm.get(), geodetic, fromProjected, 1, nullptr));
	EXPECT_EQ(xyz[0], fromProjected[0]);
	auto const vertical = CreateFromEpsg(5782);
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_geodetic_to_geocentric(vertical.get(), geodetic, fromProjected, 1, nullptr));

	double const invalid[]{ 40.0, std::nan(""), 0.0 };
	int32_t status{};
	EXPECT_EQ(CRSKIT_SOME_POINTS_FAILED, crskit_geodetic_to_geocentric(etrs89.get(), invalid, fromProjected, 1, &status));
	EXPECT_EQ(CRSKIT_E_COORDINATE_OUTSIDE_DOMAIN, status);
	EXPECT_TRUE(std::isnan(fromProjected[0]));
}
