// Point scale factor k and meridian convergence gamma of Transverse Mercator, Lambert Conformal Conic 1SP and 2SP and
// Mercator 1SP and 2SP (GetPointScaleFactorAndConvergence). Not part of the GIGS suite (no "Test5xxx" prefix).
//
// Three independent checks:
//   1. Tables generated with GeographicLib 2.7 (tests/data/PointScaleFactorReference.inc).
//   2. The numerical Jacobian of the forward projection (crskit alone, no external library).
//   3. Identities that follow from the definition of each projection (k = k0 on the central meridian of a TM, k = k0 on the
//      parallel of a 1SP LCC, k = 1 on the standard parallels of a 2SP LCC, gamma = 0 on the central meridian).
//
// Sign of gamma: bearing of grid north measured clockwise from true north, as GeographicLib. For Transverse Mercator and
// Lambert Conformal Conic, gamma is positive east of the central meridian in the northern hemisphere and negative east of
// the central meridian in the southern hemisphere.

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
#include <string>
#include <vector>

#include "TestBase.h"
#include "../crskit/CoordinateSystems/PointScaleFactor.h"

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::CoordinateTransformations;

namespace
{
	constexpr double kDegreesPerRadian = 180.0 / std::numbers::pi;
	constexpr double kArcSecondsPerRadian = 3600.0 * kDegreesPerRadian;

	struct EllipsoidDefinition
	{
		char const* name;
		double semiMajorAxis;
		double inverseFlattening;
	};

	// Same order as the ellipsoids of generate_point_scale_factor_reference.cpp.
	constexpr EllipsoidDefinition kEllipsoids[] = {
		{ "GRS 1980", 6378137.0, 298.257222101 },
		{ "International 1924", 6378388.0, 297.0 },
		{ "WGS 84", 6378137.0, 298.257223563 },
	};
	constexpr EllipsoidDefinition kStruve1860{ "Struve 1860", 6378298.3, 294.73 };
	constexpr EllipsoidDefinition kClarke1866{ "Clarke 1866", 6378206.4, 294.9786982138982 };
	constexpr EllipsoidDefinition kClarke1880{ "Clarke 1880 (RGS)", 6378249.145, 293.465 };

	// Rows of tests/data/PointScaleFactorReference.inc.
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

#include "data/PointScaleFactorReference.inc"

	// Builds a projected CRS with a geographic base CRS (latitude, longitude in degrees, prime meridian at
	// primeMeridianDegrees east of Greenwich) and the given projection method and parameters, in metres.
	auto CreateProjectedCrs(EllipsoidDefinition const& definition, std::string const& method, std::vector<Parameter> parameters, double primeMeridianDegrees = 0.0) -> std::shared_ptr<ProjectedCoordinateSystem>
	{
		auto const factory = GetCoordinateSystemFactory();
		auto const metre = LinearUnit{ "metre", 1.0 };
		auto const degree = AngularUnit{ "degree", std::numbers::pi / 180.0 };
		auto const ellipsoid = factory->CreateFlattenedSphere(definition.name, definition.semiMajorAxis, definition.inverseFlattening, metre);
		auto const datum = factory->CreateHorizontalDatum(definition.name, DatumType::HD_Geocentric, ellipsoid, nullptr);
		auto const geographic = factory->CreateGeographicCoordinateSystem(definition.name, degree, datum, factory->CreatePrimeMeridian("Test prime meridian", degree, primeMeridianDegrees),
			AxisInfo{ "Lat", AxisOrientationEnum::North }, AxisInfo{ "Lon", AxisOrientationEnum::East });
		return factory->CreateProjectedCoordinateSystem("Test projected CRS", geographic, std::make_shared<Projection>(method, std::move(parameters)), metre,
			AxisInfo{ "E", AxisOrientationEnum::East }, AxisInfo{ "N", AxisOrientationEnum::North });
	}

	auto CreateTransverseMercator(EllipsoidDefinition const& ellipsoid, double latitudeOfOrigin, double centralMeridian, double scaleFactor) -> std::shared_ptr<ProjectedCoordinateSystem>
	{
		return CreateProjectedCrs(ellipsoid, "Transverse_Mercator", { { "latitude_of_origin", latitudeOfOrigin }, { "central_meridian", centralMeridian }, { "scale_factor", scaleFactor }, { "false_easting", 500000.0 }, { "false_northing", 0.0 } });
	}

	auto CreateLambert1Sp(EllipsoidDefinition const& ellipsoid, double latitudeOfOrigin, double centralMeridian, double scaleFactor, double primeMeridianDegrees = 0.0) -> std::shared_ptr<ProjectedCoordinateSystem>
	{
		return CreateProjectedCrs(ellipsoid, "Lambert_Conformal_Conic_1SP", { { "latitude_of_origin", latitudeOfOrigin }, { "central_meridian", centralMeridian }, { "scale_factor", scaleFactor }, { "false_easting", 600000.0 }, { "false_northing", 200000.0 } }, primeMeridianDegrees);
	}

	auto CreateLambert2Sp(EllipsoidDefinition const& ellipsoid, double latitudeOfFalseOrigin, double centralMeridian, double firstParallel, double secondParallel) -> std::shared_ptr<ProjectedCoordinateSystem>
	{
		return CreateProjectedCrs(ellipsoid, "Lambert_Conformal_Conic_2SP", { { "latitude_of_origin", latitudeOfFalseOrigin }, { "central_meridian", centralMeridian }, { "standard_parallel1", firstParallel }, { "standard_parallel2", secondParallel }, { "false_easting", 700000.0 }, { "false_northing", 6600000.0 } });
	}

	auto CreateMercator1Sp(EllipsoidDefinition const& ellipsoid, double centralMeridian, double scaleFactor) -> std::shared_ptr<ProjectedCoordinateSystem>
	{
		return CreateProjectedCrs(ellipsoid, "Mercator_1SP", { { "latitude_of_origin", 0.0 }, { "central_meridian", centralMeridian }, { "scale_factor", scaleFactor }, { "false_easting", 0.0 }, { "false_northing", 0.0 } });
	}

	auto CreateMercator2Sp(EllipsoidDefinition const& ellipsoid, double centralMeridian, double firstParallel) -> std::shared_ptr<ProjectedCoordinateSystem>
	{
		return CreateProjectedCrs(ellipsoid, "Mercator_2SP", { { "standard_parallel_1", firstParallel }, { "central_meridian", centralMeridian }, { "false_easting", 0.0 }, { "false_northing", 0.0 } });
	}

	auto CreateCatalogueProjectedCrs(int code) -> std::shared_ptr<ProjectedCoordinateSystem>
	{
		auto const crs = std::dynamic_pointer_cast<ProjectedCoordinateSystem>(GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(code));
		EXPECT_NE(nullptr, crs) << code;
		return crs;
	}

	// Longitude of the prime meridian of the base CRS of crs from Greenwich, in degrees.
	auto PrimeMeridianDegrees(ProjectedCoordinateSystem const& crs) -> double
	{
		auto const primeMeridian = crs.GetGeographicCoordinateSystem()->GetPrimeMeridian();
		return primeMeridian.GetLongitude() * primeMeridian.GetAngularUnit().GetRadiansPerUnit() * kDegreesPerRadian;
	}

	// Largest differences found against a reference table.
	struct MaximumDifferences
	{
		double maximumAbsoluteScaleFactorDifference{};
		double maximumAbsoluteConvergenceDifferenceArcSeconds{};

		auto UpdateMaximumDifferences(PointScaleFactorAndConvergence const& actual, double expectedScaleFactor, double expectedConvergenceDegrees) -> void
		{
			maximumAbsoluteScaleFactorDifference = std::max(maximumAbsoluteScaleFactorDifference, std::abs(actual.ScaleFactor - expectedScaleFactor));
			maximumAbsoluteConvergenceDifferenceArcSeconds = std::max(maximumAbsoluteConvergenceDifferenceArcSeconds, std::abs(actual.ConvergenceRadians * kArcSecondsPerRadian - expectedConvergenceDegrees * 3600.0));
		}
	};

	// Compares k and gamma of crs at a point (latitude, longitude from Greenwich, both in degrees) with the central
	// differences of the forward projection of crskit: the length of the image of a meridian arc and of a parallel arc (a
	// conformal map has the same k in both) and the direction of the image of the meridian (grid north is at
	// -atan2(easting, northing) of that direction). The base CRS must list latitude first.
	auto ExpectMatchesNumericalJacobian(std::shared_ptr<ProjectedCoordinateSystem> const& crs, double latitudeDegrees, double longitudeDegrees, double tolerance) -> void
	{
		auto const base = crs->GetGeographicCoordinateSystem();
		ASSERT_EQ(AxisOrientationEnum::North, base->GetAxis(0).GetOrientation());
		auto const projection = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(std::dynamic_pointer_cast<CoordinateSystem>(base), crs)->GetMathTransform();

		// Input of the transformation: latitude and longitude from the prime meridian of the base CRS, in its angular unit.
		auto const unitDegrees = base->GetAngularUnit().GetRadiansPerUnit() * kDegreesPerRadian;
		auto const latitudeInUnits = latitudeDegrees / unitDegrees;
		auto const longitudeInUnits = (longitudeDegrees - PrimeMeridianDegrees(*crs)) / unitDegrees;
		constexpr double step = 1e-6;  // radians
		auto const stepInUnits = step * kDegreesPerRadian / unitDegrees;
		auto const south = projection->Transform({ latitudeInUnits - stepInUnits, longitudeInUnits });
		auto const north = projection->Transform({ latitudeInUnits + stepInUnits, longitudeInUnits });
		auto const west = projection->Transform({ latitudeInUnits, longitudeInUnits - stepInUnits });
		auto const east = projection->Transform({ latitudeInUnits, longitudeInUnits + stepInUnits });
		auto const metersPerProjectedUnit = crs->GetLinearUnit().GetMetersPerUnit();
		auto const eastingPerLatitude = (north[0] - south[0]) * metersPerProjectedUnit / (2 * step);
		auto const northingPerLatitude = (north[1] - south[1]) * metersPerProjectedUnit / (2 * step);
		auto const eastingPerLongitude = (east[0] - west[0]) * metersPerProjectedUnit / (2 * step);
		auto const northingPerLongitude = (east[1] - west[1]) * metersPerProjectedUnit / (2 * step);

		auto const ellipsoid = base->GetHorizontalDatum()->GetEllipsoid();
		auto const meridianRadius = ellipsoid.GetRadiusOfCurvatureInTheMeridian(latitudeDegrees) * ellipsoid.GetLinearUnit().GetMetersPerUnit();
		auto const parallelRadius = ellipsoid.GetRadiusOfCurvatureInThePrimeVertical(latitudeDegrees) * ellipsoid.GetLinearUnit().GetMetersPerUnit() * std::cos(latitudeDegrees / kDegreesPerRadian);

		auto const actual = GetPointScaleFactorAndConvergence(*crs, longitudeDegrees, latitudeDegrees);
		EXPECT_NEAR(std::hypot(eastingPerLatitude, northingPerLatitude) / meridianRadius, actual.ScaleFactor, tolerance) << latitudeDegrees << " " << longitudeDegrees;
		EXPECT_NEAR(std::hypot(eastingPerLongitude, northingPerLongitude) / parallelRadius, actual.ScaleFactor, tolerance) << latitudeDegrees << " " << longitudeDegrees;
		EXPECT_NEAR(-std::atan2(eastingPerLatitude, northingPerLatitude), actual.ConvergenceRadians, tolerance) << latitudeDegrees << " " << longitudeDegrees;
	}

	constexpr double kTransverseMercatorScaleFactorTolerance = 1e-12;
	constexpr double kTransverseMercatorConvergenceToleranceArcSeconds = 1e-7;
	constexpr double kConicScaleFactorTolerance = 1e-13;
	constexpr double kConicConvergenceToleranceArcSeconds = 1e-9;
	constexpr double kJacobianTolerance = 1e-7;
}

// Transverse Mercator against TransverseMercatorExact of GeographicLib: GRS 1980, International 1924 and WGS 84, latitudes
// from -80 to 84 degrees and up to 6 degrees from the central meridian, k0 = 0.9996. The central meridian is 0, so the
// longitude of the point is also its longitude from the central meridian.
TEST(PointScaleFactor, TransverseMercatorMatchesGeographicLib)
{
	std::vector<std::shared_ptr<ProjectedCoordinateSystem>> crsByEllipsoid;
	for (auto const& ellipsoid : kEllipsoids)
		crsByEllipsoid.push_back(CreateTransverseMercator(ellipsoid, 0.0, 0.0, 0.9996));

	MaximumDifferences maximum;
	for (auto const& row : kTransverseMercatorReferences)
		maximum.UpdateMaximumDifferences(GetPointScaleFactorAndConvergence(*crsByEllipsoid[row.ellipsoidIndex], row.longitudeFromCentralMeridian, row.latitude), row.scaleFactor, row.convergenceDegrees);
	std::cout << "[ INFO ] Transverse Mercator: max |dk| = " << maximum.maximumAbsoluteScaleFactorDifference << ", max |dgamma| = " << maximum.maximumAbsoluteConvergenceDifferenceArcSeconds << " arcsec\n";
	EXPECT_LE(maximum.maximumAbsoluteScaleFactorDifference, kTransverseMercatorScaleFactorTolerance);
	EXPECT_LE(maximum.maximumAbsoluteConvergenceDifferenceArcSeconds, kTransverseMercatorConvergenceToleranceArcSeconds);
}

// Lambert Conformal Conic 1SP and 2SP against LambertConformalConic of GeographicLib. Each case has the parameters that
// generate_point_scale_factor_reference.cpp gives to GeographicLib.
TEST(PointScaleFactor, LambertConformalConicMatchesGeographicLib)
{
	std::vector<std::shared_ptr<ProjectedCoordinateSystem>> crsByCase{
		CreateLambert1Sp(kClarke1880, 18.0, -77.0, 1.0),
		CreateLambert1Sp(kStruve1860, 40.0, 0.0, 0.9988085293),
		CreateLambert1Sp(kEllipsoids[0], -25.0, -60.0, 0.9996),
		CreateLambert2Sp(kClarke1866, 27.0 + 50.0 / 60.0, -99.0, 28.0 + 23.0 / 60.0, 30.0 + 17.0 / 60.0),
		CreateLambert2Sp(kEllipsoids[0], 46.5, 3.0, 49.0, 44.0),
		CreateLambert2Sp(kEllipsoids[0], -39.0, -71.0, -33.0, -45.0),
	};
	constexpr double centralMeridians[] = { -77.0, 0.0, -60.0, -99.0, 3.0, -71.0 };

	MaximumDifferences maximum;
	for (auto const& row : kConicReferences)
		maximum.UpdateMaximumDifferences(GetPointScaleFactorAndConvergence(*crsByCase[row.caseIndex], centralMeridians[row.caseIndex] + row.longitudeFromCentralMeridian, row.latitude), row.scaleFactor, row.convergenceDegrees);
	std::cout << "[ INFO ] Lambert Conformal Conic: max |dk| = " << maximum.maximumAbsoluteScaleFactorDifference << ", max |dgamma| = " << maximum.maximumAbsoluteConvergenceDifferenceArcSeconds << " arcsec\n";
	EXPECT_LE(maximum.maximumAbsoluteScaleFactorDifference, kConicScaleFactorTolerance);
	EXPECT_LE(maximum.maximumAbsoluteConvergenceDifferenceArcSeconds, kConicConvergenceToleranceArcSeconds);
}

// k and gamma against the central differences of the forward projection of crskit, with no external library.
TEST(PointScaleFactor, TransverseMercatorMatchesNumericalJacobian)
{
	auto const grs80 = CreateTransverseMercator(kEllipsoids[0], 0.0, 0.0, 0.9996);
	for (auto const& [latitude, longitude] : { std::pair{ 40.4, -3.1 }, std::pair{ 0.0, 2.5 }, std::pair{ 60.0, 5.5 }, std::pair{ -34.6, -1.25 }, std::pair{ -75.0, 4.0 }, std::pair{ 80.0, -5.0 } })
		ExpectMatchesNumericalJacobian(grs80, latitude, longitude, kJacobianTolerance);

	// International 1924: latitude of origin 38 degrees north; central meridian 9 degrees east of Greenwich.
	auto const hayford = CreateTransverseMercator(kEllipsoids[1], 38.0, 9.0, 0.9996);
	for (auto const& [latitude, longitude] : { std::pair{ 41.0, 11.0 }, std::pair{ 36.0, 6.5 } })
		ExpectMatchesNumericalJacobian(hayford, latitude, longitude, kJacobianTolerance);
}

TEST(PointScaleFactor, LambertConformalConicMatchesNumericalJacobian)
{
	auto const spain1Sp = CreateLambert1Sp(kEllipsoids[1], 40.0, 0.0, 0.9988085293);
	auto const lambert93 = CreateLambert2Sp(kEllipsoids[0], 46.5, 3.0, 49.0, 44.0);
	for (auto const& [latitude, longitude] : { std::pair{ 40.0, -5.0 }, std::pair{ 28.0, 4.0 }, std::pair{ 60.0, -9.0 }, std::pair{ 0.0, 7.0 } })
	{
		ExpectMatchesNumericalJacobian(spain1Sp, latitude, longitude, kJacobianTolerance);
		ExpectMatchesNumericalJacobian(lambert93, latitude, 3.0 + longitude, kJacobianTolerance);
	}

	// Southern hemisphere: n < 0.
	auto const south1Sp = CreateLambert1Sp(kEllipsoids[0], -25.0, -70.0, 0.9996);
	auto const south2Sp = CreateLambert2Sp(kEllipsoids[0], -39.0, -71.0, -33.0, -45.0);
	for (auto const& [latitude, longitude] : { std::pair{ -33.0, -72.0 }, std::pair{ -50.0, -66.0 }, std::pair{ -20.0, -68.0 } })
	{
		ExpectMatchesNumericalJacobian(south1Sp, latitude, longitude, kJacobianTolerance);
		ExpectMatchesNumericalJacobian(south2Sp, latitude, longitude, kJacobianTolerance);
	}
}

TEST(PointScaleFactor, MercatorMatchesNumericalJacobian)
{
	auto const mercator1Sp = CreateMercator1Sp(kEllipsoids[2], 5.0, 0.997);
	auto const mercator2Sp = CreateMercator2Sp(kEllipsoids[2], 5.0, 47.0);
	for (auto const& [latitude, longitude] : { std::pair{ 0.0, 10.0 }, std::pair{ 45.0, -30.0 }, std::pair{ -60.0, 80.0 } })
	{
		ExpectMatchesNumericalJacobian(mercator1Sp, latitude, longitude, kJacobianTolerance);
		ExpectMatchesNumericalJacobian(mercator2Sp, latitude, longitude, kJacobianTolerance);
	}
}

// Catalogue CRS, with the datum, the prime meridian and the angular unit that the catalogue gives: 25830 ETRS89 / UTM zone
// 30N, 32730 WGS 84 / UTM zone 30S, 2154 RGF93 / Lambert-93 (2SP), 2062 Madrid 1870 (Madrid) / Spain (1SP, prime meridian
// Madrid) and 27572 NTF (Paris) / Lambert zone II (1SP, prime meridian Paris, grads). Longitudes are from Greenwich.
TEST(PointScaleFactor, CatalogueCrsMatchNumericalJacobian)
{
	struct Case { int code; std::vector<std::pair<double, double>> points; };
	for (auto const& [code, points] : { Case{ 25830, { { 40.5, -1.5 }, { 43.0, -4.5 }, { 28.0, -3.0 } } },
		Case{ 32730, { { -30.0, -1.5 }, { -10.0, -4.5 }, { -55.0, -3.0 } } },
		Case{ 2154, { { 46.5, 3.0 }, { 49.0, 5.0 }, { 43.0, -1.0 } } },
		Case{ 2062, { { 40.4, -3.7 }, { 37.0, -6.0 }, { 43.0, 0.0 } } },
		Case{ 27572, { { 46.8, 2.33722917 }, { 44.0, 0.0 }, { 50.0, 5.0 } } } })
	{
		auto const crs = CreateCatalogueProjectedCrs(code);
		ASSERT_NE(nullptr, crs) << code;
		ASSERT_TRUE(SupportsPointScaleFactorAndConvergence(*crs)) << code;
		for (auto const& [latitude, longitude] : points)
			ExpectMatchesNumericalJacobian(crs, latitude, longitude, kJacobianTolerance);
	}
}

// On the central meridian of a Transverse Mercator the scale factor is k0 and the convergence is 0, at any latitude.
TEST(PointScaleFactor, TransverseMercatorOnCentralMeridian)
{
	auto const crs = CreateTransverseMercator(kEllipsoids[0], 0.0, -3.0, 0.9996);
	for (auto const latitude : { 0.0, 30.0, -45.0, 80.0 })
	{
		auto const actual = GetPointScaleFactorAndConvergence(*crs, -3.0, latitude);
		EXPECT_NEAR(0.9996, actual.ScaleFactor, kTransverseMercatorScaleFactorTolerance) << latitude;
		EXPECT_EQ(0.0, actual.ConvergenceRadians) << latitude;
	}
}

// Sign of gamma: grid north is east of true north (positive) east of the central meridian in the northern hemisphere, and
// west of it (negative) in the southern hemisphere. gamma is close to dlon * sin(lat), the first term of its series.
TEST(PointScaleFactor, ConvergenceSign)
{
	auto const crs = CreateTransverseMercator(kEllipsoids[0], 0.0, 3.0, 0.9996);
	EXPECT_NEAR(2.0 / kDegreesPerRadian * std::sin(40.0 / kDegreesPerRadian), GetPointScaleFactorAndConvergence(*crs, 5.0, 40.0).ConvergenceRadians, 1e-4);
	EXPECT_NEAR(-2.0 / kDegreesPerRadian * std::sin(40.0 / kDegreesPerRadian), GetPointScaleFactorAndConvergence(*crs, 1.0, 40.0).ConvergenceRadians, 1e-4);
	EXPECT_NEAR(-2.0 / kDegreesPerRadian * std::sin(40.0 / kDegreesPerRadian), GetPointScaleFactorAndConvergence(*crs, 5.0, -40.0).ConvergenceRadians, 1e-4);
	EXPECT_GT(GetPointScaleFactorAndConvergence(*crs, 5.0, 40.0).ConvergenceRadians, 0.0);
	EXPECT_LT(GetPointScaleFactorAndConvergence(*crs, 5.0, -40.0).ConvergenceRadians, 0.0);
}

// A point 4 degrees west of the central meridian of UTM zone 1 (-177), across the antimeridian, has the same k and gamma
// whether its longitude is written as 179 or as -181.
TEST(PointScaleFactor, TransverseMercatorAcrossTheAntimeridian)
{
	auto const crs = CreateCatalogueProjectedCrs(32601);
	ASSERT_NE(nullptr, crs);
	auto const resultAt179Degrees = GetPointScaleFactorAndConvergence(*crs, 179.0, 30.0);
	auto const resultAtMinus181Degrees = GetPointScaleFactorAndConvergence(*crs, -181.0, 30.0);
	EXPECT_NEAR(resultAtMinus181Degrees.ScaleFactor, resultAt179Degrees.ScaleFactor, 1e-12);
	EXPECT_NEAR(resultAtMinus181Degrees.ConvergenceRadians, resultAt179Degrees.ConvergenceRadians, 1e-12);
	EXPECT_NEAR(-4.0 / kDegreesPerRadian * std::sin(30.0 / kDegreesPerRadian), resultAt179Degrees.ConvergenceRadians, 1e-3);
}

// 1SP: the parameter scale_factor (k0) appears once in k. The scale factor is k0 on the latitude of origin, and k with
// k0 = 0.9988085293 is k with k0 = 1 multiplied by 0.9988085293 at every point. gamma = sin(latitude of origin) * dlon.
TEST(PointScaleFactor, Lambert1SpAppliesTheScaleFactorOnce)
{
	constexpr double k0 = 0.9988085293;
	auto const scaled = CreateLambert1Sp(kEllipsoids[1], 40.0, 0.0, k0);
	auto const unscaled = CreateLambert1Sp(kEllipsoids[1], 40.0, 0.0, 1.0);
	for (auto const& [latitude, longitude] : { std::pair{ 40.0, 0.0 }, std::pair{ 40.0, 3.0 }, std::pair{ 43.0, -2.0 }, std::pair{ 36.0, 7.0 } })
	{
		auto const withK0 = GetPointScaleFactorAndConvergence(*scaled, longitude, latitude);
		auto const withoutK0 = GetPointScaleFactorAndConvergence(*unscaled, longitude, latitude);
		EXPECT_NEAR(k0 * withoutK0.ScaleFactor, withK0.ScaleFactor, 1e-14) << latitude << " " << longitude;
		EXPECT_EQ(withoutK0.ConvergenceRadians, withK0.ConvergenceRadians) << latitude << " " << longitude;
		EXPECT_NEAR(std::sin(40.0 / kDegreesPerRadian) * longitude / kDegreesPerRadian, withK0.ConvergenceRadians, 1e-15) << latitude << " " << longitude;
	}
	EXPECT_NEAR(k0, GetPointScaleFactorAndConvergence(*scaled, 2.0, 40.0).ScaleFactor, 1e-13);
	EXPECT_NEAR(1.0, GetPointScaleFactorAndConvergence(*unscaled, 2.0, 40.0).ScaleFactor, 1e-13);
}

// 2SP: the scale factor is 1 on both standard parallels, whatever the longitude, and gamma is 0 on the central meridian.
TEST(PointScaleFactor, Lambert2SpIsTrueScaleOnTheStandardParallels)
{
	auto const crs = CreateLambert2Sp(kEllipsoids[0], 46.5, 3.0, 49.0, 44.0);
	for (auto const latitude : { 49.0, 44.0 })
		for (auto const longitude : { -2.0, 3.0, 8.0 })
			EXPECT_NEAR(1.0, GetPointScaleFactorAndConvergence(*crs, longitude, latitude).ScaleFactor, 1e-13) << latitude << " " << longitude;
	EXPECT_EQ(0.0, GetPointScaleFactorAndConvergence(*crs, 3.0, 46.5).ConvergenceRadians);
	EXPECT_LT(GetPointScaleFactorAndConvergence(*crs, 3.0, 46.5).ScaleFactor, 1.0);
	EXPECT_GT(GetPointScaleFactorAndConvergence(*crs, 3.0, 55.0).ScaleFactor, 1.0);
}

// Mercator 1SP: k = k0 on the equator. Mercator 2SP: k = 1 on the standard parallel and its opposite. gamma is 0 everywhere.
TEST(PointScaleFactor, MercatorScaleFactorOnEquatorAndStandardParallels)
{
	auto const mercator1Sp = CreateMercator1Sp(kEllipsoids[2], 5.0, 0.997);
	for (auto const longitude : { -170.0, 5.0, 90.0 })
	{
		EXPECT_NEAR(0.997, GetPointScaleFactorAndConvergence(*mercator1Sp, longitude, 0.0).ScaleFactor, 1e-15);
		EXPECT_EQ(0.0, GetPointScaleFactorAndConvergence(*mercator1Sp, longitude, 50.0).ConvergenceRadians);
	}
	auto const mercator2Sp = CreateMercator2Sp(kEllipsoids[2], 5.0, 47.0);
	for (auto const latitude : { 47.0, -47.0 })
		EXPECT_NEAR(1.0, GetPointScaleFactorAndConvergence(*mercator2Sp, 60.0, latitude).ScaleFactor, 1e-14) << latitude;
	EXPECT_EQ(0.0, GetPointScaleFactorAndConvergence(*mercator2Sp, 60.0, 20.0).ConvergenceRadians);
}

// EPSG 2062 (Madrid 1870 (Madrid) / Spain) has the Madrid prime meridian (3 deg 41' 14.55" west of Greenwich) and a
// central meridian of 0 from it. The longitude of the function is from Greenwich: gamma is 0 and k is k0 at the longitude of
// the prime meridian, gamma = sin(40 deg) * (longitude from Madrid), and the GeographicLib table of the same parameters holds
// for longitudes from Madrid.
TEST(PointScaleFactor, MadridPrimeMeridianIsTheCentralMeridianOfEpsg2062)
{
	auto const crs = CreateCatalogueProjectedCrs(2062);
	ASSERT_NE(nullptr, crs);
	auto const madrid = PrimeMeridianDegrees(*crs);
	EXPECT_NEAR(-(3.0 + 41.0 / 60.0 + 14.55 / 3600.0), madrid, 1e-9);

	auto const onCentralMeridian = GetPointScaleFactorAndConvergence(*crs, madrid, 40.0);
	EXPECT_NEAR(0.9988085293, onCentralMeridian.ScaleFactor, 1e-12);
	EXPECT_NEAR(0.0, onCentralMeridian.ConvergenceRadians, 1e-15);
	// Greenwich is 3.69 degrees east of the central meridian: a longitude taken as measured from Madrid would give gamma 0.
	EXPECT_NEAR(std::sin(40.0 / kDegreesPerRadian) * -madrid / kDegreesPerRadian, GetPointScaleFactorAndConvergence(*crs, 0.0, 40.0).ConvergenceRadians, 1e-12);

	MaximumDifferences maximum;
	for (auto const& row : kConicReferences)
		if (1 == row.caseIndex)
			maximum.UpdateMaximumDifferences(GetPointScaleFactorAndConvergence(*crs, madrid + row.longitudeFromCentralMeridian, row.latitude), row.scaleFactor, row.convergenceDegrees);
	EXPECT_LE(maximum.maximumAbsoluteScaleFactorDifference, kConicScaleFactorTolerance);
	EXPECT_LE(maximum.maximumAbsoluteConvergenceDifferenceArcSeconds, kConicConvergenceToleranceArcSeconds);
}

// EPSG 27572 (NTF (Paris) / Lambert zone II) has angles in grads and the Paris prime meridian (2.5969213 grads east of
// Greenwich). The function takes degrees from Greenwich, so the Greenwich meridian is -2.33722917 degrees from the central
// meridian and gamma = sin(46.8 deg) * that angle.
TEST(PointScaleFactor, ParisPrimeMeridianAndGradsOfEpsg27572)
{
	auto const crs = CreateCatalogueProjectedCrs(27572);
	ASSERT_NE(nullptr, crs);
	auto const paris = PrimeMeridianDegrees(*crs);
	EXPECT_NEAR(2.33722917, paris, 1e-7);

	EXPECT_EQ(0.0, GetPointScaleFactorAndConvergence(*crs, paris, 46.8).ConvergenceRadians);
	EXPECT_NEAR(0.99987742, GetPointScaleFactorAndConvergence(*crs, paris, 46.8).ScaleFactor, 1e-12);
	EXPECT_NEAR(std::sin(46.8 / kDegreesPerRadian) * -paris / kDegreesPerRadian, GetPointScaleFactorAndConvergence(*crs, 0.0, 44.0).ConvergenceRadians, 1e-9);
}

// Projections without point scale factor and meridian convergence implementations: SupportsPointScaleFactorAndConvergence is false and GetPointScaleFactorAndConvergence throws
// OperationNotSupportedException, which is also an OpenGisException.
TEST(PointScaleFactor, UnsupportedProjectionThrows)
{
	// EPSG 3857 WGS 84 / Pseudo-Mercator, 3035 ETRS89 / LAEA Europe, 2314 Trinidad 1903 / Trinidad Grid (ftCla) (Cassini-Soldner).
	for (auto const code : { 3857, 3035, 2314 })
	{
		auto const crs = CreateCatalogueProjectedCrs(code);
		ASSERT_NE(nullptr, crs) << code;
		EXPECT_FALSE(SupportsPointScaleFactorAndConvergence(*crs)) << code;
		EXPECT_THROW((void)GetPointScaleFactorAndConvergence(*crs, 10.0, 45.0), OperationNotSupportedException) << code;
		EXPECT_THROW((void)GetPointScaleFactorAndConvergence(*crs, 10.0, 45.0), OpenGisException) << code;
	}
	for (auto const& crs : { CreateTransverseMercator(kEllipsoids[0], 0.0, 0.0, 0.9996), CreateLambert1Sp(kEllipsoids[0], 40.0, 0.0, 1.0), CreateLambert2Sp(kEllipsoids[0], 46.5, 3.0, 49.0, 44.0), CreateMercator1Sp(kEllipsoids[0], 0.0, 1.0), CreateMercator2Sp(kEllipsoids[0], 0.0, 40.0) })
		EXPECT_TRUE(SupportsPointScaleFactorAndConvergence(*crs)) << crs->GetProjection()->GetClassName();
}
