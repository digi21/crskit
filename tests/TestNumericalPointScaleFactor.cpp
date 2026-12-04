// Point scale factor k and meridian convergence gamma computed numerically (MapProjectionBase::GetNumericalPointScaleFactorAndConvergence)
// for the conformal methods without a formula: Krovak (9819, 1041), Laborde Oblique Mercator (9813) and New Zealand Map
// Grid (9811). Not part of the GIGS suite (no "Test5xxx" prefix). TestPointScaleFactorFormulas.cpp compares the other
// formulas with the numerical computation.
//
//   1. Against the formulas of Transverse Mercator, Lambert Conformal Conic 1SP and 2SP and Mercator 1SP and 2SP, on the
//      points of tests/data/PointScaleFactorReference.inc and on a grid for Mercator.
//   2. Against PROJ 9.8.1 (pyproj 3.8.0, Proj(CRS.from_epsg(code)).get_factors(longitude, latitude): meridional_scale and
//      meridian_convergence) for catalogue CRSs of methods without a formula.
//   3. South- and west-orientated outputs give the k and gamma of the same projection with axes east and north.
//   4. Points at and near the poles, and methods that are not conformal.
//   5. Selected non-deprecated projected CRSs with supported methods and area-of-use bounds: every CRS of a method other than
//      9807, 9801, 9802, 9804 and 9805 and, by default, the first CRS and one in every 100 of the following CRSs of each of
//      Transverse Mercator, Lambert Conformal Conic 1SP and 2SP and Mercator 1SP and 2SP.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <map>
#include <numbers>
#include <string>
#include <vector>

#include "TestBase.h"
#include "../crskit/CoordinateSystems/PointScaleFactor.h"
#include "../crskit/SqliteProvider.h"

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::CoordinateTransformations;

namespace
{
	constexpr double kDegreesPerRadian = 180.0 / std::numbers::pi;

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
		int lambertCrsIndex;
		double latitude;
		double longitudeFromCentralMeridian;
		double scaleFactor;
		double convergenceDegrees;
	};

#include "data/PointScaleFactorReference.inc"

	auto CreateProjectedCrs(EllipsoidDefinition const& definition, std::string const& method, std::vector<Parameter> parameters) -> std::shared_ptr<ProjectedCoordinateSystem>
	{
		auto const factory = GetCoordinateSystemFactory();
		auto const metre = LinearUnit{ "metre", 1.0 };
		auto const degree = AngularUnit{ "degree", std::numbers::pi / 180.0 };
		auto const ellipsoid = factory->CreateFlattenedSphere(definition.name, definition.semiMajorAxis, definition.inverseFlattening, metre);
		auto const datum = factory->CreateHorizontalDatum(definition.name, DatumType::HD_Geocentric, ellipsoid, nullptr);
		auto const geographic = factory->CreateGeographicCoordinateSystem(definition.name, degree, datum, factory->CreatePrimeMeridian("Greenwich", degree, 0.0),
			AxisInfo{ "Lat", AxisOrientationEnum::North }, AxisInfo{ "Lon", AxisOrientationEnum::East });
		return factory->CreateProjectedCoordinateSystem("Test projected CRS", geographic, std::make_shared<Projection>(method, std::move(parameters)), metre,
			AxisInfo{ "E", AxisOrientationEnum::East }, AxisInfo{ "N", AxisOrientationEnum::North });
	}

	auto CreateCatalogueProjectedCrs(int code) -> std::shared_ptr<ProjectedCoordinateSystem>
	{
		return std::dynamic_pointer_cast<ProjectedCoordinateSystem>(GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(code));
	}

	struct MaximumDifferences
	{
		double maximumAbsoluteScaleFactorDifference{};
		double maximumAbsoluteConvergenceDifferenceRadians{};

		auto Update(PointScaleFactorAndConvergence const& actual, PointScaleFactorAndConvergence const& expected) -> void
		{
			maximumAbsoluteScaleFactorDifference = std::max(maximumAbsoluteScaleFactorDifference, std::abs(actual.ScaleFactor - expected.ScaleFactor));
			maximumAbsoluteConvergenceDifferenceRadians = std::max(maximumAbsoluteConvergenceDifferenceRadians, std::abs(actual.ConvergenceRadians - expected.ConvergenceRadians));
		}
	};

	// |dk| and |dgamma| (radians) allowed between the numerical computation and the formulas.
	constexpr double kFormulaTolerance = 1e-9;
}

// The numerical computation against the formulas of the five methods that have one, on the points of the GeographicLib
// tables (Transverse Mercator: latitudes -80 to 80 degrees, up to 6 degrees from the central meridian; Lambert Conformal
// Conic: the six cases of the table) and, for Mercator, on latitudes -80 to 80 degrees every 4 degrees.
TEST(NumericalPointScaleFactor, MatchesTheFormulas)
{
	MaximumDifferences transverseMercatorDifferences;
	std::vector<std::shared_ptr<ProjectedCoordinateSystem>> crsByEllipsoid;
	for (auto const& ellipsoid : kEllipsoids)
		crsByEllipsoid.push_back(CreateProjectedCrs(ellipsoid, "Transverse_Mercator", { { "latitude_of_origin", 0.0 }, { "central_meridian", 0.0 }, { "scale_factor", 0.9996 }, { "false_easting", 500000.0 }, { "false_northing", 0.0 } }));
	for (auto const& row : kTransverseMercatorReferences)
	{
		auto const& crs = *crsByEllipsoid[row.ellipsoidIndex];
		transverseMercatorDifferences.Update(GetNumericalPointScaleFactorAndConvergence(crs, row.longitudeFromCentralMeridian, row.latitude), GetPointScaleFactorAndConvergence(crs, row.longitudeFromCentralMeridian, row.latitude));
	}

	auto const createLambert1SpCrs = [](EllipsoidDefinition const& ellipsoid, double latitudeOfOrigin, double centralMeridian, double scaleFactor)
	{
		return CreateProjectedCrs(ellipsoid, "Lambert_Conformal_Conic_1SP", { { "latitude_of_origin", latitudeOfOrigin }, { "central_meridian", centralMeridian }, { "scale_factor", scaleFactor }, { "false_easting", 600000.0 }, { "false_northing", 200000.0 } });
	};
	auto const createLambert2SpCrs = [](EllipsoidDefinition const& ellipsoid, double latitudeOfFalseOrigin, double centralMeridian, double firstParallel, double secondParallel)
	{
		return CreateProjectedCrs(ellipsoid, "Lambert_Conformal_Conic_2SP", { { "latitude_of_origin", latitudeOfFalseOrigin }, { "central_meridian", centralMeridian }, { "standard_parallel1", firstParallel }, { "standard_parallel2", secondParallel }, { "false_easting", 700000.0 }, { "false_northing", 6600000.0 } });
	};
	std::vector<std::shared_ptr<ProjectedCoordinateSystem>> const crsByCase{
		createLambert1SpCrs(kClarke1880, 18.0, -77.0, 1.0),
		createLambert1SpCrs(kStruve1860, 40.0, 0.0, 0.9988085293),
		createLambert1SpCrs(kEllipsoids[0], -25.0, -60.0, 0.9996),
		createLambert2SpCrs(kClarke1866, 27.0 + 50.0 / 60.0, -99.0, 28.0 + 23.0 / 60.0, 30.0 + 17.0 / 60.0),
		createLambert2SpCrs(kEllipsoids[0], 46.5, 3.0, 49.0, 44.0),
		createLambert2SpCrs(kEllipsoids[0], -39.0, -71.0, -33.0, -45.0),
	};
	constexpr double centralMeridians[] = { -77.0, 0.0, -60.0, -99.0, 3.0, -71.0 };
	MaximumDifferences lambertDifferences;
	for (auto const& row : kConicReferences)
	{
		auto const& crs = *crsByCase[row.lambertCrsIndex];
		auto const longitude = centralMeridians[row.lambertCrsIndex] + row.longitudeFromCentralMeridian;
		lambertDifferences.Update(GetNumericalPointScaleFactorAndConvergence(crs, longitude, row.latitude), GetPointScaleFactorAndConvergence(crs, longitude, row.latitude));
	}

	auto const mercator1Sp = CreateProjectedCrs(kEllipsoids[2], "Mercator_1SP", { { "latitude_of_origin", 0.0 }, { "central_meridian", 5.0 }, { "scale_factor", 0.997 }, { "false_easting", 0.0 }, { "false_northing", 0.0 } });
	auto const mercator2Sp = CreateProjectedCrs(kEllipsoids[2], "Mercator_2SP", { { "standard_parallel_1", 47.0 }, { "central_meridian", 5.0 }, { "false_easting", 0.0 }, { "false_northing", 0.0 } });
	MaximumDifferences mercatorDifferences;
	for (auto latitude = -80.0; latitude <= 80.0; latitude += 4.0)
		for (auto const longitude : { -1.0, 5.0, 11.0, 95.0 })
			for (auto const& crs : { mercator1Sp, mercator2Sp })
				mercatorDifferences.Update(GetNumericalPointScaleFactorAndConvergence(*crs, longitude, latitude), GetPointScaleFactorAndConvergence(*crs, longitude, latitude));

	std::cout << "[ INFO ] numerical - formula: Transverse Mercator max |dk| = " << transverseMercatorDifferences.maximumAbsoluteScaleFactorDifference << ", max |dgamma| = " << transverseMercatorDifferences.maximumAbsoluteConvergenceDifferenceRadians << " rad\n"
		<< "[ INFO ] numerical - formula: Lambert Conformal Conic max |dk| = " << lambertDifferences.maximumAbsoluteScaleFactorDifference << ", max |dgamma| = " << lambertDifferences.maximumAbsoluteConvergenceDifferenceRadians << " rad\n"
		<< "[ INFO ] numerical - formula: Mercator max |dk| = " << mercatorDifferences.maximumAbsoluteScaleFactorDifference << ", max |dgamma| = " << mercatorDifferences.maximumAbsoluteConvergenceDifferenceRadians << " rad\n";
	for (auto const& maximum : { transverseMercatorDifferences, lambertDifferences, mercatorDifferences })
	{
		EXPECT_LE(maximum.maximumAbsoluteScaleFactorDifference, kFormulaTolerance);
		EXPECT_LE(maximum.maximumAbsoluteConvergenceDifferenceRadians, kFormulaTolerance);
	}
}

// Catalogue CRSs of conformal methods without a formula against PROJ 9.8.1 (see the first lines of this file). PROJ computes
// these factors with its own numerical derivatives: its scales along the meridian and the parallel differ by up to 3e-10.
// TestPointScaleFactorFormulas.cpp compares the methods with a formula with PROJ.
TEST(NumericalPointScaleFactor, ConformalMethodsWithoutFormulaMatchProj)
{
	struct Case
	{
		int code;
		double latitude;
		double longitude;
		double scaleFactor;
		double convergenceDegrees;
	};
	constexpr Case cases[] = {
		{ 5514, 49.5, 15.0, 0.999906225983386, -7.391005654724033 },			// S-JTSK / Krovak East North, 1041
		{ 5514, 48.5, 21.0, 0.9999001646144686, -2.863116423813033 },
		{ 5514, 50.5, 13.0, 0.9999006635186316, -8.924587871008335 },
		{ 27200, -41.0, 174.0, 0.9998876902920494, -0.6568369779966963 },		// NZGD49 / New Zealand Map Grid, 9811
		{ 27200, -36.0, 175.0, 1.0000982600497035, -1.3157065193125475 },
		{ 27200, -46.0, 168.0, 0.9998979700015778, 3.493844423759967 },
		{ 8441, -19.0, 47.0, 0.9995439852161145, -0.18239250858074774 },		// Tananarive / Laborde Grid, 9813
		{ 8441, -13.0, 49.0, 0.999535751153779, -0.6792766768643093 },
		{ 8441, -25.0, 45.0, 0.9995825656675806, 0.49833520645921847 },
	};

	MaximumDifferences maximum;
	for (auto const& projReference : cases)
	{
		auto const crs = CreateCatalogueProjectedCrs(projReference.code);
		ASSERT_NE(nullptr, crs) << projReference.code;
		ASSERT_TRUE(SupportsPointScaleFactorAndConvergence(*crs)) << projReference.code;
		auto const actual = GetPointScaleFactorAndConvergence(*crs, projReference.longitude, projReference.latitude);
		EXPECT_NEAR(projReference.scaleFactor, actual.ScaleFactor, 5e-10) << projReference.code << " " << projReference.latitude << " " << projReference.longitude;
		EXPECT_NEAR(projReference.convergenceDegrees, actual.ConvergenceRadians * kDegreesPerRadian, 1e-8) << projReference.code << " " << projReference.latitude << " " << projReference.longitude;
		maximum.Update(actual, { projReference.scaleFactor, projReference.convergenceDegrees / kDegreesPerRadian });
		std::cout << std::setprecision(16) << "[ INFO ] " << projReference.code << " (" << projReference.latitude << ", " << projReference.longitude << "): k = " << actual.ScaleFactor << ", gamma = " << actual.ConvergenceRadians * kDegreesPerRadian
			<< " degrees; - PROJ: " << std::setprecision(3) << actual.ScaleFactor - projReference.scaleFactor << ", " << actual.ConvergenceRadians * kDegreesPerRadian - projReference.convergenceDegrees << " degrees\n";
	}
	std::cout << std::setprecision(6) << "[ INFO ] numerical - PROJ: max |dk| = " << maximum.maximumAbsoluteScaleFactorDifference << ", max |dgamma| = " << maximum.maximumAbsoluteConvergenceDifferenceRadians << " rad\n";
}

// A south- or west-orientated method gives the k and gamma of the same projection with axes east and north:
// 2048 Hartebeesthoek94 / Lo19 (9808) as Transverse Mercator with central meridian 19 and k0 = 1 on WGS 84; 2218
// Scoresbysund 1952 / Greenland zone 5 east (9826) as the Lambert Conformal Conic 1SP of its parameters; 2065 S-JTSK (Ferro) /
// Krovak (9819) as 5514 S-JTSK / Krovak East North (1041), whose longitude of origin is the same meridian measured from
// Greenwich.
TEST(NumericalPointScaleFactor, SouthAndWestOrientatedMethods)
{
	auto const southOrientated = CreateCatalogueProjectedCrs(2048);
	ASSERT_NE(nullptr, southOrientated);
	auto const northOrientated = CreateProjectedCrs(kEllipsoids[2], "Transverse_Mercator", { { "latitude_of_origin", 0.0 }, { "central_meridian", 19.0 }, { "scale_factor", 1.0 }, { "false_easting", 0.0 }, { "false_northing", 0.0 } });
	for (auto const& [latitude, longitude] : { std::pair{ -30.0, 20.0 }, std::pair{ -25.0, 18.0 }, std::pair{ -33.0, 19.0 } })
	{
		auto const actual = GetPointScaleFactorAndConvergence(*southOrientated, longitude, latitude);
		auto const expected = GetPointScaleFactorAndConvergence(*northOrientated, longitude, latitude);
		EXPECT_NEAR(expected.ScaleFactor, actual.ScaleFactor, kFormulaTolerance) << latitude << " " << longitude;
		EXPECT_NEAR(expected.ConvergenceRadians, actual.ConvergenceRadians, kFormulaTolerance) << latitude << " " << longitude;
	}

	auto const westOrientated = CreateCatalogueProjectedCrs(2218);
	ASSERT_NE(nullptr, westOrientated);
	auto const projection = westOrientated->GetProjection();
	auto const getProjectionParameterValue = [&](char const* name) { return std::get<double>(projection->GetParameter(name).GetValue()); };
	auto const geographicCrs = westOrientated->GetGeographicCoordinateSystem();
	auto const ellipsoid = geographicCrs->GetHorizontalDatum()->GetEllipsoid();
	auto const eastOrientated = CreateProjectedCrs({ "Ellipsoid of 2218", ellipsoid.GetSemiMajorAxis(), ellipsoid.GetInverseFlattening() }, "Lambert_Conformal_Conic_1SP",
		{ { "latitude_of_origin", getProjectionParameterValue("latitude_of_origin") }, { "central_meridian", getProjectionParameterValue("central_meridian") }, { "scale_factor", getProjectionParameterValue("scale_factor") }, { "false_easting", 0.0 }, { "false_northing", 0.0 } });
	for (auto const& [latitude, longitude] : { std::pair{ 70.0, -24.0 }, std::pair{ 72.0, -20.0 } })
	{
		auto const actual = GetPointScaleFactorAndConvergence(*westOrientated, longitude, latitude);
		auto const expected = GetPointScaleFactorAndConvergence(*eastOrientated, longitude, latitude);
		EXPECT_NEAR(expected.ScaleFactor, actual.ScaleFactor, kFormulaTolerance) << latitude << " " << longitude;
		EXPECT_NEAR(expected.ConvergenceRadians, actual.ConvergenceRadians, kFormulaTolerance) << latitude << " " << longitude;
	}

	auto const krovakFerro = CreateCatalogueProjectedCrs(2065);
	auto const krovakEastNorth = CreateCatalogueProjectedCrs(5514);
	ASSERT_NE(nullptr, krovakFerro);
	ASSERT_NE(nullptr, krovakEastNorth);
	for (auto const& [latitude, longitude] : { std::pair{ 49.5, 15.0 }, std::pair{ 48.5, 21.0 } })
	{
		auto const actual = GetPointScaleFactorAndConvergence(*krovakFerro, longitude, latitude);
		auto const expected = GetPointScaleFactorAndConvergence(*krovakEastNorth, longitude, latitude);
		EXPECT_NEAR(expected.ScaleFactor, actual.ScaleFactor, kFormulaTolerance) << latitude << " " << longitude;
		EXPECT_NEAR(expected.ConvergenceRadians, actual.ConvergenceRadians, kFormulaTolerance) << latitude << " " << longitude;
	}
}

// The numerical method rejects points at a pole or less than kMinimumDistanceToPoleRadians from either pole
// by throwing CoordinateOutsideDomainException. 0.001 degrees from the north pole of 5041 WGS 84 / UPS North (k0 = 0.994), k is k0
// to 1e-9; beyond a pole, the latitude is rejected.
TEST(NumericalPointScaleFactor, Poles)
{
	auto const crs = CreateCatalogueProjectedCrs(5041);
	ASSERT_NE(nullptr, crs);
	constexpr double minimumDistanceDegrees = Algorithms::MapProjections::MapProjectionBase::kMinimumDistanceToPoleRadians * kDegreesPerRadian;
	for (auto const latitude : { 90.0, 90.0 - minimumDistanceDegrees / 2, 90.5, -90.0 })
		EXPECT_THROW((void)GetNumericalPointScaleFactorAndConvergence(*crs, 10.0, latitude), CoordinateOutsideDomainException) << latitude;

	auto const nearPole = GetNumericalPointScaleFactorAndConvergence(*crs, 10.0, 89.999);
	EXPECT_NEAR(0.994, nearPole.ScaleFactor, 1e-9);
	EXPECT_NEAR(10.0 / kDegreesPerRadian, nearPole.ConvergenceRadians, 1e-9);
	auto const atTwiceMinimumPoleDistance = GetNumericalPointScaleFactorAndConvergence(*crs, 10.0, 90.0 - 2 * minimumDistanceDegrees);
	EXPECT_NEAR(0.994, atTwiceMinimumPoleDistance.ScaleFactor, 1e-9);

	// Transverse Mercator near the north pole: the numerical computation matches the formula. Closer to the pole the rounding of
	// Geo2Proj of Transverse Mercator, about 2e-6 m at 0.001 degrees from the pole, exceeds the conformality tolerance.
	auto const utm = CreateCatalogueProjectedCrs(25830);
	ASSERT_NE(nullptr, utm);
	for (auto const latitude : { 89.0, 89.9 })
	{
		auto const numerical = GetNumericalPointScaleFactorAndConvergence(*utm, 0.0, latitude);

		auto const formula = GetPointScaleFactorAndConvergence(*utm, 0.0, latitude);
		EXPECT_NEAR(formula.ScaleFactor, numerical.ScaleFactor, 1e-9) << latitude;
		EXPECT_NEAR(formula.ConvergenceRadians, numerical.ConvergenceRadians, 1e-8) << latitude;
	}
}

// Methods that are not conformal: SupportsPointScaleFactorAndConvergence is false and GetPointScaleFactorAndConvergence throws
// OperationNotSupportedException. GetNumericalPointScaleFactorAndConvergence throws OperationNotSupportedException for CRSs 3857 and 3035
// at longitude 10 degrees east of Greenwich and latitude 45 degrees north.
TEST(NumericalPointScaleFactor, NonConformalMethodsThrow)
{
	// 3857 Pseudo-Mercator, 3035 LAEA Europe, 3005 NAD83 / BC Albers, 2314 Trinidad 1903 / Trinidad Grid (ftCla) (Cassini),
	// 5880 SIRGAS 2000 / Brazil Polyconic, 8857 WGS 84 / Equal Earth Greenwich, 2963 Lisbon 1890 (Lisbon) / Portugal Bonne,
	// 22700 Deir ez Zor / Levant Zone (Lambert Conic Near-Conformal), 5515 S-JTSK/05 / Modified Krovak and 5516 S-JTSK/05 /
	// Modified Krovak East North.
	for (auto const code : { 3857, 3035, 3005, 2314, 5880, 8857, 2963, 22700, 5515, 5516 })
	{
		auto const crs = CreateCatalogueProjectedCrs(code);
		ASSERT_NE(nullptr, crs) << code;
		EXPECT_FALSE(SupportsPointScaleFactorAndConvergence(*crs)) << code;
		EXPECT_THROW((void)GetPointScaleFactorAndConvergence(*crs, 10.0, 45.0), OperationNotSupportedException) << code;
	}
	for (auto const code : { 3857, 3035 })
		EXPECT_THROW((void)GetNumericalPointScaleFactorAndConvergence(*CreateCatalogueProjectedCrs(code), 10.0, 45.0), OperationNotSupportedException) << code;
}

// Non-deprecated projected CRSs of the catalogue whose method is supported, on the centres of the 5 x 5 cells of the rectangle
// of its area of use (the edges of World Mercator, 3395, are the antimeridian of its central meridian, where the image of
// the parallel is cut) (SQliteProvider::GetCatalogueCrsAreaOfUseBoundingBoxes): no point fails the conformality check.
// CoordinateOutsideDomainException is counted separately; other computation exceptions cause a test failure. For each method with a
// formula, the test records and prints the maximum absolute differences from the numerical results, which must not exceed
// kFormulaTolerance, and prints the number of CRSs and points.
TEST(NumericalPointScaleFactor, CatalogueSweep)
{
	auto const* epsgSqliteFilePath = std::getenv("DIGI21_EPSG_SQLITE");
	ASSERT_NE(nullptr, epsgSqliteFilePath);
	Epsg::SQliteProvider provider{ epsgSqliteFilePath };
	auto const boxes = provider.GetCatalogueCrsAreaOfUseBoundingBoxes();

	// Methods whose GetPointScaleFactorAndConvergence uses a formula, compared with the numerical computation. 9824 (Transverse
	// Mercator Zoned Grid System) also uses the Transverse Mercator formula but is not compared: its easting jumps at the zone
	// boundaries, and the numerical computation fails there.
	constexpr int formulaMethodCodes[] = { 9807, 9801, 9802, 9804, 9805, 9808, 1102, 9826, 1051, 9803, 9809, 9810, 9829, 9830, 9812, 9815 };
	// Every eligible CRS of a method not in sampledMethodCodes; for each method in sampledMethodCodes, which have up to
	// thousands of CRSs, its first CRS and one in formulaCrsSamplingInterval of the following ones: building the projection on every call of GetPointScaleFactorAndConvergence
	// makes the whole catalogue take about 100 s on Windows. The environment variable CRSKIT_FULL_SCALE_FACTOR_SWEEP selects every CRS.
	constexpr int sampledMethodCodes[] = { 9807, 9801, 9802, 9804, 9805 };
	auto const formulaCrsSamplingInterval = std::getenv("CRSKIT_FULL_SCALE_FACTOR_SWEEP") ? 1 : 100;
	auto crsCount = 0, numericalCrsCount = 0, pointCount = 0, outsideDomainCount = 0;
	std::map<int, int> candidateCrsIndexByMethodCode;
	std::map<int, MaximumDifferences> formulaDifferencesByMethodCode;
	for (auto const& row : provider.GetCatalogueCrss())
	{
		if (row.deprecated || 0 != compareNoCase(row.kind.c_str(), "projected"))
			continue;
		auto const box = boxes.find(row.code);
		if (box == boxes.end())
			continue;
		auto const hasFormula = std::ranges::contains(formulaMethodCodes, row.projectionConversionMethodCode);
		if (std::ranges::contains(sampledMethodCodes, row.projectionConversionMethodCode) && 0 != candidateCrsIndexByMethodCode[row.projectionConversionMethodCode]++ % formulaCrsSamplingInterval)
			continue;
		std::shared_ptr<ProjectedCoordinateSystem> crs;
		try
		{
			crs = CreateCatalogueProjectedCrs(row.code);
		}
		catch (std::exception const&)
		{
			continue;	// Skip the CRS when CreateCatalogueProjectedCrs throws std::exception.
		}
		if (nullptr == crs || !SupportsPointScaleFactorAndConvergence(*crs))
			continue;

		++crsCount;
		numericalCrsCount += hasFormula || 9824 == row.projectionConversionMethodCode ? 0 : 1;
		auto const& areaOfUseBounds = box->second;
		auto const adjustedEastBoundLongitudeDegrees = areaOfUseBounds.EastBoundLongitudeDegrees < areaOfUseBounds.WestBoundLongitudeDegrees ? areaOfUseBounds.EastBoundLongitudeDegrees + 360.0 : areaOfUseBounds.EastBoundLongitudeDegrees;
		for (auto latitudeCellIndex = 0; latitudeCellIndex < 5; ++latitudeCellIndex)
			for (auto longitudeCellIndex = 0; longitudeCellIndex < 5; ++longitudeCellIndex)
			{
				auto const latitude = areaOfUseBounds.SouthBoundLatitudeDegrees + (areaOfUseBounds.NorthBoundLatitudeDegrees - areaOfUseBounds.SouthBoundLatitudeDegrees) * (latitudeCellIndex + 0.5) / 5.0;
				auto const longitude = areaOfUseBounds.WestBoundLongitudeDegrees + (adjustedEastBoundLongitudeDegrees - areaOfUseBounds.WestBoundLongitudeDegrees) * (longitudeCellIndex + 0.5) / 5.0;
				++pointCount;
				try
				{
					auto const result = GetPointScaleFactorAndConvergence(*crs, longitude, latitude);
					if (hasFormula)
						formulaDifferencesByMethodCode[row.projectionConversionMethodCode].Update(GetNumericalPointScaleFactorAndConvergence(*crs, longitude, latitude), result);
				}
				catch (CoordinateOutsideDomainException const&)
				{
					++outsideDomainCount;
				}
				catch (std::exception const& e)
				{
					ADD_FAILURE() << row.code << " " << latitude << " " << longitude << ": " << e.what();
				}
			}
	}
	std::cout << "[ INFO ] catalogue sweep: " << crsCount << " CRSs (" << numericalCrsCount << " of methods without a formula), " << pointCount << " points, "
		<< outsideDomainCount << " outside the domain\n";
	for (auto const methodCode : formulaMethodCodes)
	{
		auto const differences = formulaDifferencesByMethodCode.find(methodCode);
		ASSERT_NE(formulaDifferencesByMethodCode.end(), differences) << methodCode;
		std::cout << "[ INFO ] catalogue sweep, method " << methodCode << ": numerical - formula max |dk| = " << differences->second.maximumAbsoluteScaleFactorDifference
			<< ", max |dgamma| = " << differences->second.maximumAbsoluteConvergenceDifferenceRadians << " rad\n";
		EXPECT_LE(differences->second.maximumAbsoluteScaleFactorDifference, kFormulaTolerance) << methodCode;
		EXPECT_LE(differences->second.maximumAbsoluteConvergenceDifferenceRadians, kFormulaTolerance) << methodCode;
	}
	EXPECT_GT(numericalCrsCount, 5);
}

// The conformal methods other than 9807, 9801, 9802, 9804 and 9805 report SupportsPointScaleFactorAndConvergence: 9809, 9810,
// 9829, 9830, 9812, 9815, 9813, 9811, 9819, 1041, 9808, 9824, 9826, 1102, 1051 and 9803.
TEST(NumericalPointScaleFactor, ConformalMethodsAreSupported)
{
	for (auto const code : { 28992, 5041, 3032, 2985, 3078, 2056, 8441, 27200, 2065, 5514, 2048, 32600, 2218, 9549, 6201, 31300 })
	{
		auto const crs = CreateCatalogueProjectedCrs(code);
		ASSERT_NE(nullptr, crs) << code;
		EXPECT_TRUE(SupportsPointScaleFactorAndConvergence(*crs)) << code;
	}
}

// 31300 BD72 / Belge Lambert 72 (9803) is the Lambert Conformal Conic 2SP of its parameters with the grid rotated by
// 29.2985 arc-seconds (GN7-2 section 3.4.1.5, theta' = theta - a): the same k and gamma smaller by that angle.
TEST(NumericalPointScaleFactor, BelgiumRotation)
{
	auto const belgium = CreateCatalogueProjectedCrs(31300);
	ASSERT_NE(nullptr, belgium);
	auto const projection = belgium->GetProjection();
	auto const getProjectionParameterValue = [&](char const* name) { return std::get<double>(projection->GetParameter(name).GetValue()); };
	auto const ellipsoid = belgium->GetGeographicCoordinateSystem()->GetHorizontalDatum()->GetEllipsoid();
	auto const lambert2Sp = CreateProjectedCrs({ "Ellipsoid of 31300", ellipsoid.GetSemiMajorAxis(), ellipsoid.GetInverseFlattening() }, "Lambert_Conformal_Conic_2SP",
		{ { "latitude_of_origin", getProjectionParameterValue("latitude_of_origin") }, { "central_meridian", getProjectionParameterValue("central_meridian") }, { "standard_parallel1", getProjectionParameterValue("standard_parallel1") },
			{ "standard_parallel2", getProjectionParameterValue("standard_parallel2") }, { "false_easting", 0.0 }, { "false_northing", 0.0 } });
	constexpr double rotationRadians = 29.2985 / 3600.0 / kDegreesPerRadian;
	for (auto const& [latitude, longitude] : { std::pair{ 50.8, 4.4 }, std::pair{ 49.6, 6.0 }, std::pair{ 51.3, 2.6 } })
	{
		auto const actual = GetPointScaleFactorAndConvergence(*belgium, longitude, latitude);
		auto const expected = GetPointScaleFactorAndConvergence(*lambert2Sp, longitude, latitude);
		EXPECT_NEAR(expected.ScaleFactor, actual.ScaleFactor, kFormulaTolerance) << latitude << " " << longitude;
		EXPECT_NEAR(expected.ConvergenceRadians - rotationRadians, actual.ConvergenceRadians, kFormulaTolerance) << latitude << " " << longitude;
	}
}