// Formulas of the point scale factor k and the meridian convergence gamma of Transverse Mercator South Orientated (9808),
// the Lambert Conic Conformal variants (1102, 9826, 1051, 9803), Oblique Stereographic (9809), Polar Stereographic
// (9810, 9829, 9830) and Hotine Oblique Mercator (9812, 9815). Not part of the GIGS suite (no "Test5xxx" prefix).
//
//   1. Against MapProjectionBase::GetNumericalPointScaleFactorAndConvergence on the centres of the 7 x 7 cells of the
//      area-of-use rectangle of catalogue CRSs of each method.
//   2. Against PROJ 9.8.1 (pyproj 3.8.0, Proj(CRS.from_epsg(code)).get_factors(longitude, latitude): meridional_scale and
//      meridian_convergence).
//   3. Polar Stereographic at a pole and Hotine Oblique Mercator at the projection centre.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <map>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "TestBase.h"
#include "../crskit/CoordinateSystems/PointScaleFactor.h"
#include "../crskit/SqliteProvider.h"

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;

namespace
{
	constexpr double kDegreesPerRadian = 180.0 / std::numbers::pi;

	// |dk| and |dgamma| (radians) allowed between a formula and the numerical computation.
	constexpr double kFormulaTolerance = 1e-9;

	auto CreateCatalogueProjectedCrs(int code) -> std::shared_ptr<ProjectedCoordinateSystem>
	{
		return std::dynamic_pointer_cast<ProjectedCoordinateSystem>(GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(code));
	}

	struct MaximumDifferences
	{
		double maximumAbsoluteScaleFactorDifference{};
		double maximumAbsoluteConvergenceDifferenceRadians{};
		int pointCount{};

		auto Update(PointScaleFactorAndConvergence const& actual, PointScaleFactorAndConvergence const& expected) -> void
		{
			maximumAbsoluteScaleFactorDifference = std::max(maximumAbsoluteScaleFactorDifference, std::abs(actual.ScaleFactor - expected.ScaleFactor));
			maximumAbsoluteConvergenceDifferenceRadians = std::max(maximumAbsoluteConvergenceDifferenceRadians, std::abs(actual.ConvergenceRadians - expected.ConvergenceRadians));
			++pointCount;
		}
	};
}

// For each method, catalogue CRSs of the method: formula - numerical computation on the centres of the 7 x 7 cells of the
// rectangle of the area of use of each CRS (SQliteProvider::GetCatalogueCrsAreaOfUseBoundingBoxes).
TEST(PointScaleFactorFormulas, MatchTheNumericalMethod)
{
	auto const* epsgSqliteFilePath = std::getenv("DIGI21_EPSG_SQLITE");
	ASSERT_NE(nullptr, epsgSqliteFilePath);
	Epsg::SQliteProvider provider{ epsgSqliteFilePath };
	auto const boxes = provider.GetCatalogueCrsAreaOfUseBoundingBoxes();

	std::vector<std::pair<int, std::vector<int>>> const crsCodesByMethodCode{
		{ 9808, { 2048, 2046 } },		// Hartebeesthoek94 / Lo19 and Lo15
		{ 1102, { 9549 } },				// LTF2004(C)
		{ 9826, { 2218 } },				// Scoresbysund 1952 / Greenland zone 5 east
		{ 1051, { 6201, 6202 } },		// NAD27 / Michigan Central and South
		{ 9803, { 31300 } },			// BD72 / Belge Lambert 72
		{ 9809, { 28992, 3844 } },		// Amersfoort / RD New, Pulkovo 1942(58) / Stereo70
		{ 9810, { 5041, 5042 } },		// WGS 84 / UPS North (E,N) and UPS South (E,N)
		{ 9829, { 3031, 3032 } },		// WGS 84 / Antarctic and Australian Antarctic Polar Stereographic
		{ 9830, { 2985 } },				// Petrels 1972 / Terre Adelie Polar Stereographic
		{ 9812, { 3375, 3078 } },		// GDM2000 / Peninsula RSO, NAD83 / Michigan Oblique Mercator
		{ 9815, { 2056, 29873 } },		// CH1903+ / LV95, Timbalai 1948 / RSO Borneo (m)
	};

	std::map<int, MaximumDifferences> differencesByMethodCode;
	for (auto const& [methodCode, crsCodes] : crsCodesByMethodCode)
		for (auto const crsCode : crsCodes)
		{
			auto const crs = CreateCatalogueProjectedCrs(crsCode);
			ASSERT_NE(nullptr, crs) << crsCode;
			ASSERT_TRUE(SupportsPointScaleFactorAndConvergence(*crs)) << crsCode;
			auto const box = boxes.find(crsCode);
			ASSERT_NE(boxes.end(), box) << crsCode;
			auto const& areaOfUseBounds = box->second;
			auto const adjustedEastBoundLongitudeDegrees = areaOfUseBounds.EastBoundLongitudeDegrees < areaOfUseBounds.WestBoundLongitudeDegrees ? areaOfUseBounds.EastBoundLongitudeDegrees + 360.0 : areaOfUseBounds.EastBoundLongitudeDegrees;
			constexpr int cellsPerSide = 7;
			for (auto latitudeCellIndex = 0; latitudeCellIndex < cellsPerSide; ++latitudeCellIndex)
				for (auto longitudeCellIndex = 0; longitudeCellIndex < cellsPerSide; ++longitudeCellIndex)
				{
					auto const latitude = areaOfUseBounds.SouthBoundLatitudeDegrees + (areaOfUseBounds.NorthBoundLatitudeDegrees - areaOfUseBounds.SouthBoundLatitudeDegrees) * (latitudeCellIndex + 0.5) / cellsPerSide;
					auto const longitude = areaOfUseBounds.WestBoundLongitudeDegrees + (adjustedEastBoundLongitudeDegrees - areaOfUseBounds.WestBoundLongitudeDegrees) * (longitudeCellIndex + 0.5) / cellsPerSide;
					auto const formula = GetPointScaleFactorAndConvergence(*crs, longitude, latitude);
					auto const numerical = GetNumericalPointScaleFactorAndConvergence(*crs, longitude, latitude);
					EXPECT_NEAR(numerical.ScaleFactor, formula.ScaleFactor, kFormulaTolerance) << crsCode << " " << latitude << " " << longitude;
					EXPECT_NEAR(numerical.ConvergenceRadians, formula.ConvergenceRadians, kFormulaTolerance) << crsCode << " " << latitude << " " << longitude;
					differencesByMethodCode[methodCode].Update(formula, numerical);
				}
		}

	for (auto const& [methodCode, differences] : differencesByMethodCode)
		std::cout << "[ INFO ] formula - numerical, method " << methodCode << ": " << differences.pointCount << " points, max |dk| = " << differences.maximumAbsoluteScaleFactorDifference
			<< ", max |dgamma| = " << differences.maximumAbsoluteConvergenceDifferenceRadians << " rad\n";
}

// Catalogue CRSs against PROJ 9.8.1 (see the first lines of this file). PROJ computes these factors with its own numerical
// derivatives: its scales along the meridian and the parallel differ by up to 3e-10. 31300 BD72 / Belge Lambert 72 (9803)
// is not compared, because the PROJ string of pyproj.Proj drops its rotation of 29.2985"; 2218 (9826) and 2985 (9830)
// have no PROJ string.
TEST(PointScaleFactorFormulas, MatchProj)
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
		{ 28992, 52.1, 5.4, 0.9999081439673918, 0.009757677481096247 },		// Amersfoort / RD New, 9809
		{ 28992, 53.4, 7.2, 1.000117175721069, 1.443310970543195 },
		{ 28992, 50.8, 3.4, 1.0001645757832798, -1.5552401393961215 },
		{ 3844, 46.0, 25.0, 0.9997499999793734, 0.0 },						// Pulkovo 1942(58) / Stereo70, 9809
		{ 3844, 47.5, 22.0, 1.0002435636541558, -2.185538859296908 },
		{ 3844, 44.0, 28.0, 1.000397324406351, 2.12189294784327 },
		{ 5041, 73.0, 44.0, 1.0161950526841192, 44.00000000001025 },			// WGS 84 / UPS North (E,N), 9810
		{ 5041, 84.0, -120.0, 0.9967299950428984, -120.00000000000342 },
		{ 5041, 89.99, 10.0, 0.9940000075234668, 9.999999999999995 },
		{ 5042, -85.0, 30.0, 0.9958947916291587, -30.000000000006455 },		// WGS 84 / UPS South (E,N), 9810
		{ 3031, -80.0, 0.0, 0.9802140836085883, 0.0 },						// WGS 84 / Antarctic Polar Stereographic, 9829
		{ 3031, -65.0, -60.0, 1.0205490092580745, 60.00000000000475 },
		{ 3032, -75.0, 120.0, 0.9896255444560033, -50.00000000001814 },		// WGS 84 / Australian Antarctic Polar Stereographic, 9829
		{ 3032, -60.0, 40.0, 1.0425476980450783, 30.000000000010207 },
		{ 3078, 44.0, -86.0, 0.9996388877869022, 0.005313972128422647 },		// NAD83 / Michigan Oblique Mercator, 9812
		{ 3078, 46.5, -88.0, 0.999698736291511, -1.4480809135287702 },
		{ 3375, 3.0, 101.5, 1.0000591970245518, -0.14649305951513705 },		// GDM2000 / Peninsula RSO, 9812
		{ 3375, 6.0, 100.5, 0.9998457809319694, -0.26136774716485633 },
		{ 2056, 46.9, 7.4, 1.0000004168658312, -0.02892699351534752 },		// CH1903+ / LV95, 9815
		{ 2056, 47.6, 9.5, 1.0000673358105687, 1.5056752444168562 },
		{ 2056, 46.0, 6.0, 1.000135076283685, -1.052119039644376 },
		{ 29873, 4.0, 114.0, 0.9998945320647432, 0.12014961001102677 },		// Timbalai 1948 / RSO Borneo (m), 9815
		{ 2048, -30.0, 20.0, 1.0001148169752807, -0.5000386595702193 },		// Hartebeesthoek94 / Lo19, 9808
		{ 2048, -25.0, 18.0, 1.0001258089075475, 0.4226541004969128 },
		{ 2046, -29.0, 15.5, 1.0000292782331366, -0.24240959039716728 },		// Hartebeesthoek94 / Lo15, 9808
		{ 6201, 44.5, -84.0, 0.9999806650811077, 0.2354691366530401 },		// NAD27 / Michigan Central, 1051
		{ 6202, 42.5, -84.5, 0.9999675259912689, -0.11342154388658836 },		// NAD27 / Michigan South, 1051
		{ 9549, 45.5, 6.5, 1.0001919661462002, -0.2214777764779388 },			// LTF2004(C), 1102
	};

	MaximumDifferences maximum;
	for (auto const& projReference : cases)
	{
		auto const crs = CreateCatalogueProjectedCrs(projReference.code);
		ASSERT_NE(nullptr, crs) << projReference.code;
		auto const actual = GetPointScaleFactorAndConvergence(*crs, projReference.longitude, projReference.latitude);
		EXPECT_NEAR(projReference.scaleFactor, actual.ScaleFactor, 5e-10) << projReference.code << " " << projReference.latitude << " " << projReference.longitude;
		EXPECT_NEAR(projReference.convergenceDegrees, actual.ConvergenceRadians * kDegreesPerRadian, 1e-8) << projReference.code << " " << projReference.latitude << " " << projReference.longitude;
		maximum.Update(actual, { projReference.scaleFactor, projReference.convergenceDegrees / kDegreesPerRadian });
		std::cout << std::setprecision(16) << "[ INFO ] " << projReference.code << " (" << projReference.latitude << ", " << projReference.longitude << "): k = " << actual.ScaleFactor << ", gamma = " << actual.ConvergenceRadians * kDegreesPerRadian
			<< " degrees; - PROJ: " << std::setprecision(3) << actual.ScaleFactor - projReference.scaleFactor << ", " << actual.ConvergenceRadians * kDegreesPerRadian - projReference.convergenceDegrees << " degrees\n";
	}
	std::cout << std::setprecision(6) << "[ INFO ] formula - PROJ: max |dk| = " << maximum.maximumAbsoluteScaleFactorDifference << ", max |dgamma| = " << maximum.maximumAbsoluteConvergenceDifferenceRadians << " rad\n";
}

// Polar Stereographic at the pole of the projection: k is the scale factor at the natural origin (0.994 for 5041 WGS 84 /
// UPS North (E,N) and 5042 WGS 84 / UPS South (E,N)) and gamma is lambda - lambdaO for the north polar projection and -(lambda - lambdaO) for the south one. A latitude beyond a pole or a
// non-finite coordinate throws CoordinateOutsideDomainException.
TEST(PointScaleFactorFormulas, PolarStereographicAtThePole)
{
	auto const north = CreateCatalogueProjectedCrs(5041);
	auto const south = CreateCatalogueProjectedCrs(5042);
	ASSERT_NE(nullptr, north);
	ASSERT_NE(nullptr, south);

	auto const atNorthPole = GetPointScaleFactorAndConvergence(*north, 10.0, 90.0);
	EXPECT_NEAR(0.994, atNorthPole.ScaleFactor, 1e-15);
	EXPECT_NEAR(10.0 / kDegreesPerRadian, atNorthPole.ConvergenceRadians, 1e-15);
	auto const atSouthPole = GetPointScaleFactorAndConvergence(*south, 10.0, -90.0);
	EXPECT_NEAR(0.994, atSouthPole.ScaleFactor, 1e-15);
	EXPECT_NEAR(-10.0 / kDegreesPerRadian, atSouthPole.ConvergenceRadians, 1e-15);

	EXPECT_THROW((void)GetPointScaleFactorAndConvergence(*north, 10.0, 90.5), CoordinateOutsideDomainException);
	EXPECT_THROW((void)GetPointScaleFactorAndConvergence(*north, 10.0, std::nan("")), CoordinateOutsideDomainException);
}

// For the CRSs in this test, the scale-factor calculations throw CoordinateOutsideDomainException at either pole and at 1e-7
// degrees from either pole, because these latitudes are within the excluded angular distance of 2e-6 radians
// (kMinimumDistanceToPoleRadians). Any returned formula result must have a finite positive scale factor and finite convergence.
// When the numerical method also returns a result, the test compares the scale factors and convergences within the tolerances below.
TEST(PointScaleFactorFormulas, NearThePoles)
{
	// 9809: 2171; 9812: 3375; 9815: 2056; 9803: 31300; 9826: 2218; 9802: 2154; 9801: 27572; 9804: 3395.
	for (auto const crsCode : { 2171, 3375, 2056, 31300, 2218, 2154, 27572, 3395 })
	{
		auto const crs = CreateCatalogueProjectedCrs(crsCode);
		ASSERT_NE(nullptr, crs) << crsCode;
		ASSERT_TRUE(SupportsPointScaleFactorAndConvergence(*crs)) << crsCode;
		for (auto const longitude : { 0.0, 20.0 })
			for (auto const pole : { 90.0, -90.0 })
			{
				EXPECT_THROW((void)GetPointScaleFactorAndConvergence(*crs, longitude, pole), CoordinateOutsideDomainException) << crsCode << " " << pole;
				EXPECT_THROW((void)GetPointScaleFactorAndConvergence(*crs, longitude, pole - 1e-7 * (pole > 0 ? 1 : -1)), CoordinateOutsideDomainException) << crsCode << " " << pole << " - 1e-7";
				EXPECT_THROW((void)GetPointScaleFactorAndConvergence(*crs, longitude, pole * 1.001), CoordinateOutsideDomainException) << crsCode << " beyond " << pole;

				// The numerical computation throws at 1e-3 degrees from a pole (coordinate rounding in Geo2Proj), so the
				// formulas are also compared with it at 1e-2 and 0.1 degrees.
				for (auto const distanceDegrees : { 1e-3, 1e-2, 0.1 })
				{
					auto const latitude = pole - distanceDegrees * (pole > 0 ? 1 : -1);
					std::optional<PointScaleFactorAndConvergence> numericalScaleFactorAndConvergence;
					try
					{
						numericalScaleFactorAndConvergence = GetNumericalPointScaleFactorAndConvergence(*crs, longitude, latitude);
					}
					catch (OpenGisException const&)
					{
					}
					std::optional<PointScaleFactorAndConvergence> formulaScaleFactorAndConvergence;
					try
					{
						formulaScaleFactorAndConvergence = GetPointScaleFactorAndConvergence(*crs, longitude, latitude);
					}
					catch (OpenGisException const&)
					{
					}
					if (formulaScaleFactorAndConvergence.has_value())
					{
						EXPECT_TRUE(std::isfinite(formulaScaleFactorAndConvergence->ScaleFactor) && formulaScaleFactorAndConvergence->ScaleFactor > 0.0 && std::isfinite(formulaScaleFactorAndConvergence->ConvergenceRadians)) << crsCode << " " << latitude;
						if (numericalScaleFactorAndConvergence.has_value())
						{
							// Scale-factor tolerance: 1e-8 * max(1.0, numerical scale factor); convergence tolerance: 1e-8 radians.
							EXPECT_NEAR(numericalScaleFactorAndConvergence->ScaleFactor, formulaScaleFactorAndConvergence->ScaleFactor, 1e-8 * std::max(1.0, numericalScaleFactorAndConvergence->ScaleFactor)) << crsCode << " " << longitude << " " << latitude;
							EXPECT_NEAR(numericalScaleFactorAndConvergence->ConvergenceRadians, formulaScaleFactorAndConvergence->ConvergenceRadians, 1e-8) << crsCode << " " << longitude << " " << latitude;
						}
					}
					else
						EXPECT_FALSE(numericalScaleFactorAndConvergence.has_value()) << crsCode << " " << longitude << " " << latitude << ": the formula throws and the numerical computation does not";
					std::cout << std::setprecision(10) << "[ INFO ] " << crsCode << " (" << latitude << ", " << longitude << "): formula "
						<< (formulaScaleFactorAndConvergence ? std::to_string(formulaScaleFactorAndConvergence->ScaleFactor) : "throws") << ", numerical " << (numericalScaleFactorAndConvergence ? std::to_string(numericalScaleFactorAndConvergence->ScaleFactor) : "throws") << "\n";
				}
			}
	}
}

// Hotine Oblique Mercator at the projection centre: k is the scale factor on the initial line kc and gamma is the azimuth of
// the initial line alphac minus the angle from the rectified grid to the skew grid gammac (3375 GDM2000 / Peninsula RSO,
// 9812: alphac = 323.025796466667 and gammac = 323.130102361111 degrees; 2056 CH1903+ / LV95, 9815: alphac = gammac = 90
// degrees).
TEST(PointScaleFactorFormulas, HotineObliqueMercatorAtTheProjectionCentre)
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
		{ 3375, 4.0, 102.25, 0.99984, 323.025796466667 - 323.130102361111 },
		{ 2056, 46.9524055555556, 7.43958333333333, 1.0, 0.0 },
	};
	for (auto const& centre : cases)
	{
		auto const crs = CreateCatalogueProjectedCrs(centre.code);
		ASSERT_NE(nullptr, crs) << centre.code;
		auto const actual = GetPointScaleFactorAndConvergence(*crs, centre.longitude, centre.latitude);
		EXPECT_NEAR(centre.scaleFactor, actual.ScaleFactor, 1e-12) << centre.code;
		EXPECT_NEAR(centre.convergenceDegrees, actual.ConvergenceRadians * kDegreesPerRadian, 1e-10) << centre.code;
	}
}
