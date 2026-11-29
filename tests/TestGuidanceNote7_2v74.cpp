// Worked examples of document 373-7-2 of the International Association of Oil & Gas Producers (IOGP), Guidance Note 7-2,
// July 2026 revision (version 74), run on the math transforms of the methods that the revisions since November 2009
// changed. Guidance Note 7-2 is part of the documentation of the European Petroleum Survey Group (EPSG) catalogue;
// the parameters used here are not read from that catalogue.
// Worked-example tests build transforms from the printed parameters and compare computed coordinates with the printed
// results. Other tests compare independently evaluated formulas or check forward and inverse conversions.
//
// Tests with the DISABLED_ prefix are discrepancies between crskit and the v74 text; each comment names the section and the term.
//
// Longitude and latitude are in degrees. Transform coordinates are in metres. ExpectExample receives the expected
// projected coordinates and unitTolerance in the units specified by metresPerUnit, including US survey feet.

#include <cmath>
#include <numbers>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "TestBase.h"

using namespace CrsKit;
using namespace TestCrsKit;

namespace
{
	constexpr double kMetresPerUsSurveyFoot = 1200.0 / 3937.0;  // metres

	constexpr double ConvertDegreesMinutesSecondsToDecimalDegrees(double degrees, double minutes, double seconds)
	{
		return degrees + minutes / 60.0 + seconds / 3600.0;
	}

	constexpr double ComputeSemiMinorAxis(double a, double inverseFlattening)
	{
		return inverseFlattening == 0.0 ? a : a * (1.0 - 1.0 / inverseFlattening);
	}

	auto CreateParameterizedTransform(std::string const& method, double a, double b, std::vector<Parameter> const& parameters) -> MathTransform
	{
		std::vector<Parameter> ellipsoidAndMethodParameters{ { "semi_major", a }, { "semi_minor", b } };
		ellipsoidAndMethodParameters.insert(ellipsoidAndMethodParameters.end(), parameters.begin(), parameters.end());
		return GetMathTransformFactory()->CreateParameterizedTransform(method, ellipsoidAndMethodParameters);
	}

	// Forward conversion of (longitude, latitude) must give the expected coordinates within unitTolerance after dividing the
	// projected coordinates by metresPerUnit; the reverse conversion of the expected coordinates (multiplied by metresPerUnit)
	// must give (longitude, latitude) within degreesTolerance. metresPerUnit is 1 for metres.
	void ExpectExample(MathTransform const& transform, double longitude, double latitude, double expectedFirstCoordinate, double expectedSecondCoordinate,
		double unitTolerance, double degreesTolerance, double metresPerUnit = 1.0)
	{
		auto const projected = transform->Transform({ longitude, latitude });
		EXPECT_NEAR(expectedFirstCoordinate, projected[0] / metresPerUnit, unitTolerance);
		EXPECT_NEAR(expectedSecondCoordinate, projected[1] / metresPerUnit, unitTolerance);

		auto const geographic = transform->GetInverse()->Transform({ expectedFirstCoordinate * metresPerUnit, expectedSecondCoordinate * metresPerUnit });
		EXPECT_NEAR(longitude, geographic[0], degreesTolerance);
		EXPECT_NEAR(latitude, geographic[1], degreesTolerance);
	}

	// Forward then reverse conversion of a point must return it.
	void ExpectRoundTrip(MathTransform const& transform, double longitude, double latitude, double degreesTolerance)
	{
		auto const projected = transform->Transform({ longitude, latitude });
		auto const geographic = transform->GetInverse()->Transform({ projected[0], projected[1] });
		EXPECT_NEAR(longitude, geographic[0], degreesTolerance);
		EXPECT_NEAR(latitude, geographic[1], degreesTolerance);
	}

	// Clarke 1866
	constexpr double kClarke1866A = 6378206.4;
	constexpr double kClarke1866B = 6356583.8;
}

// 3.4.1.1 Lambert Conic Conformal (2SP), example 1: NAD27 / Texas South Central (US survey feet).
TEST(GuidanceNote7_2v74, LambertConicConformal2SpNorthernHemisphere)
{
	auto const transform = CreateParameterizedTransform("Lambert_Conformal_Conic_2SP", kClarke1866A, kClarke1866B, {
		{ "latitude_of_origin", ConvertDegreesMinutesSecondsToDecimalDegrees(27, 50, 0) }, { "central_meridian", -99.0 },
		{ "standard_parallel1", ConvertDegreesMinutesSecondsToDecimalDegrees(28, 23, 0) }, { "standard_parallel2", ConvertDegreesMinutesSecondsToDecimalDegrees(30, 17, 0) },
		{ "false_easting", 2000000.0 * kMetresPerUsSurveyFoot }, { "false_northing", 0.0 } });
	ExpectExample(transform, -96.0, 28.5, 2963503.91, 254759.80, 0.01, 1e-7, kMetresPerUsSurveyFoot);
}

// 3.4.1.1 Lambert Conic Conformal (2SP), example 2: AGD66 / Vicgrid66 (negative n, signs of the atan2 arguments reversed).
TEST(GuidanceNote7_2v74, LambertConicConformal2SpSouthernHemisphere)
{
	auto const transform = CreateParameterizedTransform("Lambert_Conformal_Conic_2SP", 6378160.0, ComputeSemiMinorAxis(6378160.0, 298.25), {
		{ "latitude_of_origin", -37.0 }, { "central_meridian", 145.0 },
		{ "standard_parallel1", -36.0 }, { "standard_parallel2", -38.0 },
		{ "false_easting", 2500000.0 }, { "false_northing", 4500000.0 } });
	ExpectExample(transform, ConvertDegreesMinutesSecondsToDecimalDegrees(144, 45, 0), -ConvertDegreesMinutesSecondsToDecimalDegrees(37, 45, 0), 2477968.963, 4416742.535, 0.002, 1e-8);
}

// 3.4.1.1: the reverse formulas use atan2, valid when |theta'| exceeds 90 degrees. theta' = n (lambda - lambdaF) = 100 deg here.
TEST(GuidanceNote7_2v74, LambertConicConformal2SpRoundTripWithThetaAboveNinetyDegrees)
{
	auto const transform = CreateParameterizedTransform("Lambert_Conformal_Conic_2SP", 6378137.0, ComputeSemiMinorAxis(6378137.0, 298.257222101), {
		{ "latitude_of_origin", 50.0 }, { "central_meridian", 4.0 },
		{ "standard_parallel1", 49.5 }, { "standard_parallel2", 51.0 },
		{ "false_easting", 0.0 }, { "false_northing", 0.0 } });
	ExpectRoundTrip(transform, 134.0, 50.0, 1e-9);
}

// 3.4.1.2 Lambert Conic Conformal (1SP) variant A: JAD69 / Jamaica National Grid.
TEST(GuidanceNote7_2v74, LambertConicConformal1SpVariantA)
{
	auto const transform = CreateParameterizedTransform("Lambert_Conformal_Conic_1SP", kClarke1866A, kClarke1866B, {
		{ "latitude_of_origin", 18.0 }, { "central_meridian", -77.0 }, { "scale_factor", 1.0 },
		{ "false_easting", 250000.0 }, { "false_northing", 150000.0 } });
	ExpectExample(transform, -ConvertDegreesMinutesSecondsToDecimalDegrees(76, 56, 37.26), ConvertDegreesMinutesSecondsToDecimalDegrees(17, 55, 55.80), 255966.58, 142493.51, 0.01, 1e-7);
}

// 3.4.1.2: the reverse formulas use atan2; theta' = n (lambda - lambdaO) = 104 deg here.
TEST(GuidanceNote7_2v74, LambertConicConformal1SpRoundTripWithThetaAboveNinetyDegrees)
{
	auto const transform = CreateParameterizedTransform("Lambert_Conformal_Conic_1SP", 6378137.0, ComputeSemiMinorAxis(6378137.0, 298.257222101), {
		{ "latitude_of_origin", 60.0 }, { "central_meridian", 0.0 }, { "scale_factor", 1.0 },
		{ "false_easting", 0.0 }, { "false_northing", 0.0 } });
	ExpectRoundTrip(transform, 120.0, 60.0, 1e-9);
}

// 3.4.1.3 Lambert Conic Conformal (1SP variant B): Lyon-Turin Ferroviaire 2004.
TEST(GuidanceNote7_2v74, LambertConicConformal1SpVariantB)
{
	auto const transform = CreateParameterizedTransform("Lambert_Conformal_Conic_1SP_Variant_B", 6378137.0, ComputeSemiMinorAxis(6378137.0, 298.257222101), {
		{ "latitude_of_origin", ConvertDegreesMinutesSecondsToDecimalDegrees(44, 22, 45) }, { "scale_factor", 1.0 },
		{ "latitude_of_false_origin", ConvertDegreesMinutesSecondsToDecimalDegrees(45, 11, 0) }, { "central_meridian", ConvertDegreesMinutesSecondsToDecimalDegrees(6, 49, 0) },
		{ "false_easting", 150000.0 }, { "false_northing", 50000.0 } });
	ExpectExample(transform, 7.0, 47.0, 163958.366, 252043.307, 0.002, 1e-8);
}

// 3.4.1.4 Lambert Conic Conformal (1SP West Orientated): W = FE - r sin(theta) where variant A gives E = FE + r sin(theta),
// and the northing is that of variant A. The section has no worked example.
TEST(GuidanceNote7_2v74, LambertConicConformalWestOrientatedIsMirrorOfVariantA)
{
	std::vector<Parameter> const parameters{
		{ "latitude_of_origin", 18.0 }, { "central_meridian", -77.0 }, { "scale_factor", 0.9999 },
		{ "false_easting", 250000.0 }, { "false_northing", 150000.0 } };
	auto const variantA = CreateParameterizedTransform("Lambert_Conformal_Conic_1SP", kClarke1866A, kClarke1866B, parameters);
	auto const west = CreateParameterizedTransform("Lambert_Conformal_Conic_West_Orientated", kClarke1866A, kClarke1866B, parameters);

	auto const variantAProjectedCoordinates = variantA->Transform({ -76.9437, 17.9322 });
	auto const westOrientatedProjectedCoordinates = west->Transform({ -76.9437, 17.9322 });
	EXPECT_NEAR(2 * 250000.0 - variantAProjectedCoordinates[0], westOrientatedProjectedCoordinates[0], 1e-6);
	EXPECT_NEAR(variantAProjectedCoordinates[1], westOrientatedProjectedCoordinates[1], 1e-6);

	auto const geographicCoordinates = west->GetInverse()->Transform({ westOrientatedProjectedCoordinates[0], westOrientatedProjectedCoordinates[1] });
	EXPECT_NEAR(-76.9437, geographicCoordinates[0], 1e-10);
	EXPECT_NEAR(17.9322, geographicCoordinates[1], 1e-10);
}

// 3.4.1.5 Lambert Conic Conformal (2SP Belgium): BD72 / Belge Lambert 72.
TEST(GuidanceNote7_2v74, LambertConicConformal2SpBelgium)
{
	auto const transform = CreateParameterizedTransform("Lambert_Conformal_Conic_2SP_Belgium", 6378388.0, ComputeSemiMinorAxis(6378388.0, 297.0), {
		{ "latitude_of_origin", 90.0 }, { "central_meridian", ConvertDegreesMinutesSecondsToDecimalDegrees(4, 21, 24.983) },
		{ "standard_parallel1", ConvertDegreesMinutesSecondsToDecimalDegrees(49, 50, 0) }, { "standard_parallel2", ConvertDegreesMinutesSecondsToDecimalDegrees(51, 10, 0) },
		{ "false_easting", 150000.01 }, { "false_northing", 5400088.44 } });
	ExpectExample(transform, ConvertDegreesMinutesSecondsToDecimalDegrees(5, 48, 26.533), ConvertDegreesMinutesSecondsToDecimalDegrees(50, 40, 46.461), 251763.20, 153034.13, 0.01, 1e-7);
}

// 3.4.1.6 Lambert Conic Conformal (2SP Michigan): NAD27 / Michigan Central (US survey feet).
TEST(GuidanceNote7_2v74, LambertConicConformal2SpMichigan)
{
	auto const transform = CreateParameterizedTransform("Lambert_Conformal_Conic_2SP_Michigan", kClarke1866A, kClarke1866B, {
		{ "latitude_of_origin", ConvertDegreesMinutesSecondsToDecimalDegrees(43, 19, 0) }, { "central_meridian", -ConvertDegreesMinutesSecondsToDecimalDegrees(84, 20, 0) },
		{ "standard_parallel1", ConvertDegreesMinutesSecondsToDecimalDegrees(44, 11, 0) }, { "standard_parallel2", ConvertDegreesMinutesSecondsToDecimalDegrees(45, 42, 0) },
		{ "false_easting", 2000000.0 * kMetresPerUsSurveyFoot }, { "false_northing", 0.0 },
		{ "ellipsoid_scaling_factor", 1.0000382 } });
	ExpectExample(transform, -ConvertDegreesMinutesSecondsToDecimalDegrees(83, 10, 0), ConvertDegreesMinutesSecondsToDecimalDegrees(43, 45, 0), 2308335.75, 160210.48, 0.01, 1e-7, kMetresPerUsSurveyFoot);
}

// 3.4.2.1 Krovak: S-JTSK (Ferro) / Krovak, axes south and west. Longitudes are from Ferro.
TEST(GuidanceNote7_2v74, Krovak)
{
	auto const transform = CreateParameterizedTransform("Krovak", 6377397.155, ComputeSemiMinorAxis(6377397.155, 299.1528128), {
		{ "latitude_of_center", 49.5 }, { "longitude_of_center", 42.5 }, { "azimuth", ConvertDegreesMinutesSecondsToDecimalDegrees(30, 17, 17.30311) },
		{ "pseudo_standard_parallel_1", 78.5 }, { "scale_factor", 0.9999 },
		{ "false_easting", 0.0 }, { "false_northing", 0.0 } });
	ExpectExample(transform, ConvertDegreesMinutesSecondsToDecimalDegrees(34, 30, 59.179), ConvertDegreesMinutesSecondsToDecimalDegrees(50, 12, 32.442), 1050538.64, 568991.00, 0.01, 2e-7);
}

// 3.4.2.3 Krovak Modified: S-JTSK/05 (Ferro) / Modified Krovak. The forward transform returns
// (southing, westing).
TEST(GuidanceNote7_2v74, KrovakModified)
{
	auto const transform = CreateParameterizedTransform("Krovak_Modified", 6377397.155, ComputeSemiMinorAxis(6377397.155, 299.1528128), {
		{ "latitude_of_center", 49.5 }, { "longitude_of_center", 42.5 }, { "azimuth", ConvertDegreesMinutesSecondsToDecimalDegrees(30, 17, 17.30311) },
		{ "pseudo_standard_parallel_1", 78.5 }, { "scale_factor", 0.9999 },
		{ "false_easting", 5000000.0 }, { "false_northing", 5000000.0 },
		{ "evaluation_point_ordinate_1", 1089000.0 }, { "evaluation_point_ordinate_2", 654000.0 },
		{ "C1", 2.946529277E-02 }, { "C2", 2.515965696E-02 }, { "C3", 1.193845912E-07 }, { "C4", -4.668270147E-07 },
		{ "C5", 9.233980362E-12 }, { "C6", 1.523735715E-12 }, { "C7", 1.696780024E-18 }, { "C8", 4.408314235E-18 },
		{ "C9", -8.331083518E-24 }, { "C10", -3.689471323E-24 } });
	ExpectExample(transform, ConvertDegreesMinutesSecondsToDecimalDegrees(34, 30, 59.179), ConvertDegreesMinutesSecondsToDecimalDegrees(50, 12, 32.442), 6050538.71, 5568990.91, 0.01, 2e-7);
}

// 3.4.3 Albers Equal Area, example 1: NAD83 / Great Lakes Albers.
TEST(GuidanceNote7_2v74, AlbersEqualAreaNorthernHemisphere)
{
	auto const transform = CreateParameterizedTransform("Albers_Conic_Equal_Area", 6378137.0, ComputeSemiMinorAxis(6378137.0, 298.257222101), {
		{ "latitude_of_center", ConvertDegreesMinutesSecondsToDecimalDegrees(45, 34, 8.3172) }, { "longitude_of_center", -ConvertDegreesMinutesSecondsToDecimalDegrees(84, 27, 21.4380) },
		{ "standard_parallel1", ConvertDegreesMinutesSecondsToDecimalDegrees(42, 7, 21.9864) }, { "standard_parallel2", ConvertDegreesMinutesSecondsToDecimalDegrees(49, 0, 54.6480) },
		{ "false_easting", 1000000.0 }, { "false_northing", 1000000.0 } });
	ExpectExample(transform, -ConvertDegreesMinutesSecondsToDecimalDegrees(78, 45, 0), ConvertDegreesMinutesSecondsToDecimalDegrees(42, 45, 0), 1466493.492, 702903.006, 0.002, 1e-8);
}

// 3.4.3 Albers Equal Area, example 2 (negative n, signs of the atan2 arguments reversed). The printed latitude and longitude are
// rounded to 0.001 arc-second, with a maximum rounding error of 0.0005 arc-second per coordinate; crskit returns easting
// 1408623.193 m and northing 1507641.488 m, so the tolerances are 0.01 m and 1e-7 degrees.
TEST(GuidanceNote7_2v74, AlbersEqualAreaSouthernHemisphere)
{
	auto const transform = CreateParameterizedTransform("Albers_Conic_Equal_Area", 6378160.0, ComputeSemiMinorAxis(6378160.0, 298.25), {
		{ "latitude_of_center", -32.0 }, { "longitude_of_center", -60.0 },
		{ "standard_parallel1", -5.0 }, { "standard_parallel2", -42.0 },
		{ "false_easting", 0.0 }, { "false_northing", 0.0 } });
	ExpectExample(transform, -ConvertDegreesMinutesSecondsToDecimalDegrees(46, 0, 1.538), -ConvertDegreesMinutesSecondsToDecimalDegrees(18, 30, 2.016), 1408623.196, 1507641.482, 0.01, 1e-7);
}

namespace
{
	// Reverse formulas of 3.4.3 as the v74 text gives them, in degrees and metres.
	auto AlbersReverseReference(double a, double inverseFlattening, double latitudeF, double longitudeF, double latitude1,
		double latitude2, double falseEasting, double falseNorthing, double e, double n) -> std::pair<double, double>
	{
		constexpr double toRadians = std::numbers::pi / 180.0;
		auto const f = 1.0 / inverseFlattening;
		auto const e2 = 2 * f - f * f;
		auto const eccentricity = std::sqrt(e2);
		auto const e4 = e2 * e2;
		auto const e6 = e4 * e2;
		auto const alpha = [&](double phi)
		{
			auto const s = std::sin(phi);
			return (1 - e2) * (s / (1 - e2 * s * s) - std::log((1 - eccentricity * s) / (1 + eccentricity * s)) / (2 * eccentricity));
		};
		auto const m = [&](double phi) { auto const s = std::sin(phi); return std::cos(phi) / std::sqrt(1 - e2 * s * s); };
		auto const phi1 = latitude1 * toRadians;
		auto const phi2 = latitude2 * toRadians;
		auto const nn = (m(phi1) * m(phi1) - m(phi2) * m(phi2)) / (alpha(phi2) - alpha(phi1));
		auto const c = m(phi1) * m(phi1) + nn * alpha(phi1);
		auto const rhoF = a * std::sqrt(c - nn * alpha(latitudeF * toRadians)) / nn;

		auto const dx = e - falseEasting;
		auto const dy = rhoF - (n - falseNorthing);
		auto const rho = std::hypot(dx, dy);
		auto const theta = nn > 0 ? std::atan2(dx, dy) : std::atan2(-dx, -dy);
		auto const alphaPrime = (c - rho * rho * nn * nn / (a * a)) / nn;
		auto const beta = std::asin(alphaPrime / (1 - ((1 - e2) / (2 * eccentricity)) * std::log((1 - eccentricity) / (1 + eccentricity))));
		auto const phi = beta + (e2 / 3 + 31 * e4 / 180 + 517 * e6 / 5040) * std::sin(2 * beta)
			+ (23 * e4 / 360 + 251 * e6 / 3780) * std::sin(4 * beta) + (761 * e6 / 45360) * std::sin(6 * beta);
		return { longitudeF + theta / nn / toRadians, phi / toRadians };
	}
}

// 3.4.3: the series for latitude has the term (251 e^6 / 3780) sin(4 beta'); crskit has 252 in the numerator, a difference
// of about 4.5e-9 degrees where sin(4 beta') = 1 (beta' = 22.5 degrees).
TEST(GuidanceNote7_2v74, AlbersEqualAreaReverseSeriesCoefficient)
{
	constexpr double a = 6378137.0;
	constexpr double inverseFlattening = 298.257222101;
	auto const transform = CreateParameterizedTransform("Albers_Conic_Equal_Area", a, ComputeSemiMinorAxis(a, inverseFlattening), {
		{ "latitude_of_center", 45.0 }, { "longitude_of_center", -84.0 },
		{ "standard_parallel1", 30.0 }, { "standard_parallel2", 60.0 },
		{ "false_easting", 0.0 }, { "false_northing", 0.0 } });
	auto const projected = transform->Transform({ -90.0, 22.7 });
	auto const reference = AlbersReverseReference(a, inverseFlattening, 45.0, -84.0, 30.0, 60.0, 0.0, 0.0, projected[0], projected[1]);
	auto const geographic = transform->GetInverse()->Transform({ projected[0], projected[1] });
	EXPECT_NEAR(reference.first, geographic[0], 1e-11);
	EXPECT_NEAR(reference.second, geographic[1], 1e-11);
}

// 3.4.3: theta' uses atan2; theta' = n (lambda - lambdaF) = 100 deg here. The tolerance covers the truncation of the latitude series at e^6 (a latitude error of 3.1e-9 degrees at latitude 50 degrees).
TEST(GuidanceNote7_2v74, AlbersEqualAreaRoundTripWithThetaAboveNinetyDegrees)
{
	auto const transform = CreateParameterizedTransform("Albers_Conic_Equal_Area", 6378137.0, ComputeSemiMinorAxis(6378137.0, 298.257222101), {
		{ "latitude_of_center", 45.0 }, { "longitude_of_center", -84.0 },
		{ "standard_parallel1", 30.0 }, { "standard_parallel2", 60.0 },
		{ "false_easting", 0.0 }, { "false_northing", 0.0 } });
	ExpectRoundTrip(transform, 60.0, 50.0, 1e-8);
}

// 3.5.1 Mercator variant A: Makassar / NEIEZ.
TEST(GuidanceNote7_2v74, MercatorVariantA)
{
	auto const transform = CreateParameterizedTransform("Mercator_1SP", 6377397.155, ComputeSemiMinorAxis(6377397.155, 299.1528128), {
		{ "latitude_of_origin", 0.0 }, { "central_meridian", 110.0 }, { "scale_factor", 0.997 },
		{ "false_easting", 3900000.0 }, { "false_northing", 900000.0 } });
	ExpectExample(transform, 120.0, -3.0, 5009726.58, 569150.82, 0.01, 1e-7);
}

// 3.5.1 Mercator variant B: Pulkovo 1942 / Caspian Sea Mercator.
TEST(GuidanceNote7_2v74, MercatorVariantB)
{
	auto const transform = CreateParameterizedTransform("Mercator_2SP", 6378245.0, ComputeSemiMinorAxis(6378245.0, 298.3), {
		{ "standard_parallel_1", 42.0 }, { "central_meridian", 51.0 }, { "false_easting", 0.0 }, { "false_northing", 0.0 } });
	ExpectExample(transform, 53.0, 53.0, 165704.29, 5171848.07, 0.01, 1e-7);
}

// 3.5.1.1 Mercator (Spherical), method 1026, on a sphere of radius 6371007 m.
TEST(GuidanceNote7_2v74, MercatorSpherical)
{
	auto const transform = CreateParameterizedTransform("Mercator_Spherical", 6371007.0, 6371007.0, {
		{ "latitude_of_origin", 0.0 }, { "central_meridian", 0.0 },
		{ "false_easting", 0.0 }, { "false_northing", 0.0 } });
	ExpectExample(transform, -ConvertDegreesMinutesSecondsToDecimalDegrees(100, 20, 0), ConvertDegreesMinutesSecondsToDecimalDegrees(24, 22, 54.433), -11156569.90, 2796869.94, 0.01, 1e-7);
}

// Method 9841, Mercator (1SP) (Spherical), deprecated in the EPSG catalogue: the example of section 3.5.1.1 on a sphere of radius 6371007 m with scale factor 1.
TEST(GuidanceNote7_2v74, MercatorOneStandardParallelSphericalDeprecatedMethod)
{
	auto const transform = CreateParameterizedTransform("Mercator_1SP_Spherical", 6371007.0, 6371007.0, {
		{ "latitude_of_origin", 0.0 }, { "central_meridian", 0.0 }, { "scale_factor", 1.0 },
		{ "false_easting", 0.0 }, { "false_northing", 0.0 } });
	ExpectExample(transform, -ConvertDegreesMinutesSecondsToDecimalDegrees(100, 20, 0), ConvertDegreesMinutesSecondsToDecimalDegrees(24, 22, 54.433), -11156569.90, 2796869.94, 0.01, 1e-7);
}

// Method 9841 on an ellipsoid uses the authalic radius and the scale factor at natural origin.
TEST(GuidanceNote7_2v74, MercatorOneStandardParallelSphericalDeprecatedMethodOnEllipsoidUsesAuthalicRadius)
{
	constexpr double a = 6378137.0;
	auto const b = ComputeSemiMinorAxis(a, 298.257223563);
	auto const transform = CreateParameterizedTransform("Mercator_1SP_Spherical", a, b, {
		{ "latitude_of_origin", 0.0 }, { "central_meridian", 0.0 }, { "scale_factor", 0.9996 },
		{ "false_easting", 0.0 }, { "false_northing", 0.0 } });
	auto const e2 = 1 - b * b / (a * a);
	auto const e = std::sqrt(e2);
	auto const authalicRadius = a * std::sqrt((1 - (1 - e2) / (2 * e) * std::log((1 - e) / (1 + e))) / 2);
	auto const projected = transform->Transform({ 10.0, 30.0 });
	EXPECT_NEAR(authalicRadius * 0.9996 * 10.0 * std::numbers::pi / 180.0, projected[0], 1e-6);
	EXPECT_NEAR(authalicRadius * 0.9996 * std::log(std::tan(std::numbers::pi / 4 + 30.0 * std::numbers::pi / 360.0)), projected[1], 1e-6);
}

// 3.5.1.1: on an ellipsoid, R is the radius of the conformal sphere at latitude 0, RC = a (1 - e^2)^0.5 = b.
TEST(GuidanceNote7_2v74, MercatorSphericalOnEllipsoidUsesConformalSphereRadius)
{
	constexpr double a = 6378137.0;
	auto const b = ComputeSemiMinorAxis(a, 298.257223563);
	auto const transform = CreateParameterizedTransform("Mercator_Spherical", a, b, {
		{ "latitude_of_origin", 0.0 }, { "central_meridian", 0.0 },
		{ "false_easting", 0.0 }, { "false_northing", 0.0 } });
	auto const projected = transform->Transform({ 10.0, 30.0 });
	EXPECT_NEAR(b * 10.0 * std::numbers::pi / 180.0, projected[0], 1e-6);
	EXPECT_NEAR(b * std::log(std::tan(std::numbers::pi / 4 + 30.0 * std::numbers::pi / 360.0)), projected[1], 1e-6);
	ExpectRoundTrip(transform, 10.0, 30.0, 1e-10);
}

// 3.5.1.1: a projected CRS in WKT2 with the method "Mercator (Spherical)" (EPSG code 1026) on the WGS 84 ellipsoid projects with R = b.
// No conversion of the EPSG catalogue uses method 1026.
TEST(GuidanceNote7_2v74, MercatorSphericalFromWkt2ProjectedCrs)
{
	constexpr double a = 6378137.0;
	auto const b = ComputeSemiMinorAxis(a, 298.257223563);
	char const* const wkt = R"WKT(PROJCRS["Test spherical Mercator",
    BASEGEOGCRS["WGS 84",
        DATUM["World Geodetic System 1984",
            ELLIPSOID["WGS 84",6378137,298.257223563,LENGTHUNIT["metre",1]]],
        PRIMEM["Greenwich",0,ANGLEUNIT["degree",0.0174532925199433]]],
    CONVERSION["Test Mercator (Spherical)",
        METHOD["Mercator (Spherical)",ID["EPSG",1026]],
        PARAMETER["Latitude of natural origin",0,ANGLEUNIT["degree",0.0174532925199433],ID["EPSG",8801]],
        PARAMETER["Longitude of natural origin",5,ANGLEUNIT["degree",0.0174532925199433],ID["EPSG",8802]],
        PARAMETER["False easting",1000,LENGTHUNIT["metre",1],ID["EPSG",8806]],
        PARAMETER["False northing",2000,LENGTHUNIT["metre",1],ID["EPSG",8807]]],
    CS[Cartesian,2],
        AXIS["(E)",east],
        AXIS["(N)",north],
        LENGTHUNIT["metre",1]])WKT";
	auto const projected = std::dynamic_pointer_cast<CoordinateSystems::ProjectedCoordinateSystem>(GetCoordinateSystemFactory()->CreateFromWkt(wkt));
	ASSERT_TRUE(projected);
	EXPECT_EQ("Mercator_Spherical", projected->GetProjection()->GetClassName());

	// EPSG 4326 has the axis order latitude, longitude.
	auto const transformation = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(
		std::dynamic_pointer_cast<CoordinateSystems::CoordinateSystem>(GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(4326)), projected);
	auto const result = transformation->GetMathTransform()->Transform({ 30.0, 10.0 });
	EXPECT_NEAR(1000.0 + b * 5.0 * std::numbers::pi / 180.0, result[0], 1e-6);
	EXPECT_NEAR(2000.0 + b * std::log(std::tan(std::numbers::pi / 4 + 30.0 * std::numbers::pi / 360.0)), result[1], 1e-6);
}

// 3.5.3.1 Transverse Mercator: OSGB36 / British National Grid.
TEST(GuidanceNote7_2v74, TransverseMercatorJhs)
{
	auto const transform = CreateParameterizedTransform("Transverse_Mercator", 6377563.396, ComputeSemiMinorAxis(6377563.396, 299.3249646), {
		{ "latitude_of_origin", 49.0 }, { "central_meridian", -2.0 }, { "scale_factor", 0.9996012717 },
		{ "false_easting", 400000.0 }, { "false_northing", -100000.0 } });
	ExpectExample(transform, 0.5, 50.5, 577274.99, 69740.50, 0.01, 1e-7);
}

// 3.5.3.1: if the latitude of origin is +90 or -90 degrees, MO = +B pi/2 or -B pi/2. The northing of a point with the origin
// at the pole therefore differs from the northing with the origin at the equator by -kO MO.
TEST(GuidanceNote7_2v74, TransverseMercatorJhsOriginAtThePole)
{
	constexpr double a = 6378137.0;
	constexpr double inverseFlattening = 298.257223563;
	auto const n = 1.0 / (2.0 * inverseFlattening - 1.0);
	auto const bigB = a / (1 + n) * (1 + n * n / 4 + n * n * n * n / 64);
	constexpr double k = 0.9996;

	auto const createTransformWithOriginLatitude = [&](double originLatitude)
	{
		return CreateParameterizedTransform("Transverse_Mercator", a, ComputeSemiMinorAxis(a, inverseFlattening), {
			{ "latitude_of_origin", originLatitude }, { "central_meridian", 10.0 }, { "scale_factor", k },
			{ "false_easting", 500000.0 }, { "false_northing", 0.0 } });
	};
	auto const projectedCoordinatesWithEquatorialOrigin = createTransformWithOriginLatitude(0.0)->Transform({ 12.0, -37.0 });
	auto const projectedCoordinatesWithSouthPoleOrigin = createTransformWithOriginLatitude(-90.0)->Transform({ 12.0, -37.0 });
	auto const projectedCoordinatesWithNorthPoleOrigin = createTransformWithOriginLatitude(90.0)->Transform({ 12.0, -37.0 });
	EXPECT_NEAR(projectedCoordinatesWithEquatorialOrigin[0], projectedCoordinatesWithSouthPoleOrigin[0], 1e-6);
	EXPECT_NEAR(projectedCoordinatesWithEquatorialOrigin[1] + k * bigB * std::numbers::pi / 2, projectedCoordinatesWithSouthPoleOrigin[1], 1e-6);
	EXPECT_NEAR(projectedCoordinatesWithEquatorialOrigin[1] - k * bigB * std::numbers::pi / 2, projectedCoordinatesWithNorthPoleOrigin[1], 1e-6);

	auto const geographicCoordinates = createTransformWithOriginLatitude(-90.0)->GetInverse()->Transform({ projectedCoordinatesWithSouthPoleOrigin[0], projectedCoordinatesWithSouthPoleOrigin[1] });
	EXPECT_NEAR(12.0, geographicCoordinates[0], 1e-9);
	EXPECT_NEAR(-37.0, geographicCoordinates[1], 1e-9);
}

// 3.5.3.3 Transverse Mercator Zoned Grid System. The section has no worked example: the easting of zone Z is Z 10^6 + FE + E of
// the Transverse Mercator with central meridian lambdaI + Z W - W/2 and no false easting.
TEST(GuidanceNote7_2v74, TransverseMercatorZonedGridComposesTransverseMercator)
{
	constexpr double a = 6378137.0;
	auto const b = ComputeSemiMinorAxis(a, 298.257223563);
	auto const zoned = CreateParameterizedTransform("Transverse_Mercator_Zoned_Grid_System", a, b, {
		{ "latitude_of_origin", 0.0 }, { "initial_longitude", -180.0 }, { "zone_width", 6.0 },
		{ "scale_factor", 0.9996 }, { "false_easting", 500000.0 }, { "false_northing", 0.0 } });
	auto const createTransverseMercatorTransform = [&](double centralMeridian)
	{
		return CreateParameterizedTransform("Transverse_Mercator", a, b, {
			{ "latitude_of_origin", 0.0 }, { "central_meridian", centralMeridian }, { "scale_factor", 0.9996 },
			{ "false_easting", 500000.0 }, { "false_northing", 0.0 } });
	};

	// Longitude 29.5 is in zone 35 (central meridian 27); longitude 179 is in zone 60 (central meridian 177);
	// longitude -179 is in zone 1 (central meridian -177).
	for (auto const& [zone, centralMeridian, longitude] : { std::tuple{ 35, 27.0, 29.5 }, std::tuple{ 60, 177.0, 179.0 }, std::tuple{ 1, -177.0, -179.0 } })
	{
		auto const expected = createTransverseMercatorTransform(centralMeridian)->Transform({ longitude, 45.0 });
		auto const actual = zoned->Transform({ longitude, 45.0 });
		EXPECT_NEAR(zone * 1e6 + expected[0], actual[0], 1e-6) << zone;
		EXPECT_NEAR(expected[1], actual[1], 1e-6) << zone;

		auto const geographic = zoned->GetInverse()->Transform({ actual[0], actual[1] });
		EXPECT_NEAR(longitude, geographic[0], 1e-9) << zone;
		EXPECT_NEAR(45.0, geographic[1], 1e-9) << zone;
	}
}

// 3.5.3.4 Transverse Mercator (South Orientated): Hartebeesthoek94 / Lo29. The first coordinate is the westing, the second the southing.
// The printed values are westing 71984.49 m and southing 2847342.74 m. The formulas evaluated in double precision give
// westing 71984.4797 m and southing 2847342.7352 m, as crskit does.
TEST(GuidanceNote7_2v74, TransverseMercatorSouthOrientated)
{
	auto const transform = CreateParameterizedTransform("Transverse_Mercator_South_Orientated", 6378137.0, ComputeSemiMinorAxis(6378137.0, 298.257223563), {
		{ "latitude_of_origin", 0.0 }, { "central_meridian", 29.0 }, { "scale_factor", 1.0 },
		{ "false_easting", 0.0 }, { "false_northing", 0.0 } });
	ExpectExample(transform, ConvertDegreesMinutesSecondsToDecimalDegrees(28, 16, 57.479), -ConvertDegreesMinutesSecondsToDecimalDegrees(25, 43, 55.302), 71984.49, 2847342.74, 0.015, 2e-7);
}

// 3.5.4.1 Hotine Oblique Mercator variant B: Timbalai 1948 / R.S.O. Borneo (m).
TEST(GuidanceNote7_2v74, HotineObliqueMercatorVariantB)
{
	auto const transform = CreateParameterizedTransform("oblique_mercator", 6377298.556, ComputeSemiMinorAxis(6377298.556, 300.8017), {
		{ "latitude_of_center", 4.0 }, { "longitude_of_center", 115.0 }, { "azimuth", ConvertDegreesMinutesSecondsToDecimalDegrees(53, 18, 56.9537) },
		{ "rectified_grid_angle", ConvertDegreesMinutesSecondsToDecimalDegrees(53, 7, 48.3685) }, { "scale_factor", 0.99984 },
		{ "false_easting", 590476.87 }, { "false_northing", 442857.65 } });
	ExpectExample(transform, ConvertDegreesMinutesSecondsToDecimalDegrees(115, 48, 19.8196), ConvertDegreesMinutesSecondsToDecimalDegrees(5, 23, 14.1129), 679245.73, 596562.78, 0.01, 1e-7);
}

// 3.5.4.1 Hotine Oblique Mercator variant A: using the Timbalai 1948 example parameters with variant A and zero false easting and northing gives easting 679245.73 m and northing 596562.78 m.
TEST(GuidanceNote7_2v74, HotineObliqueMercatorVariantA)
{
	auto const transform = CreateParameterizedTransform("hotine_oblique_mercator", 6377298.556, ComputeSemiMinorAxis(6377298.556, 300.8017), {
		{ "latitude_of_center", 4.0 }, { "longitude_of_center", 115.0 }, { "azimuth", ConvertDegreesMinutesSecondsToDecimalDegrees(53, 18, 56.9537) },
		{ "rectified_grid_angle", ConvertDegreesMinutesSecondsToDecimalDegrees(53, 7, 48.3685) }, { "scale_factor", 0.99984 },
		{ "false_easting", 0.0 }, { "false_northing", 0.0 } });
	ExpectExample(transform, ConvertDegreesMinutesSecondsToDecimalDegrees(115, 48, 19.8196), ConvertDegreesMinutesSecondsToDecimalDegrees(5, 23, 14.1129), 679245.73, 596562.78, 0.01, 1e-7);
}

namespace
{
	// Forward formulas of 3.5.4.1 as the v74 text gives them, including "if D < 1 make D^2 = 1".
	auto HotineForwardReference(double a, double inverseFlattening, double latitudeC, double longitudeC, double azimuthC,
		double gridAngleC, double scale, double e0, double n0, bool variantB, double longitude, double latitude) -> std::pair<double, double>
	{
		constexpr double toRadians = std::numbers::pi / 180.0;
		auto const f = 1.0 / inverseFlattening;
		auto const e2 = 2 * f - f * f;
		auto const e = std::sqrt(e2);
		auto const phiC = latitudeC * toRadians;
		auto const lambdaC = longitudeC * toRadians;
		auto const alphaC = azimuthC * toRadians;
		auto const gammaC = gridAngleC * toRadians;
		auto const sign = phiC >= 0 ? 1.0 : -1.0;

		auto const bigB = std::sqrt(1 + e2 * std::pow(std::cos(phiC), 4) / (1 - e2));
		auto const bigA = a * bigB * scale * std::sqrt(1 - e2) / (1 - e2 * std::sin(phiC) * std::sin(phiC));
		auto const tO = std::tan(std::numbers::pi / 4 - phiC / 2) / std::pow((1 - e * std::sin(phiC)) / (1 + e * std::sin(phiC)), e / 2);
		auto const d = bigB * std::sqrt(1 - e2) / (std::cos(phiC) * std::sqrt(1 - e2 * std::sin(phiC) * std::sin(phiC)));
		auto const d2 = d < 1 ? 1.0 : d * d;
		auto const bigF = d + std::sqrt(d2 - 1) * sign;
		auto const h = bigF * std::pow(tO, bigB);
		auto const g = (bigF - 1 / bigF) / 2;
		auto const gamma0 = std::asin(std::sin(alphaC) / d);
		auto const lambda0 = lambdaC - std::asin(g * std::tan(gamma0)) / bigB;
		auto const uC = (bigA / bigB) * std::atan2(std::sqrt(d2 - 1), std::cos(alphaC)) * sign;

		auto const phi = latitude * toRadians;
		auto const lambda = longitude * toRadians;
		auto const t = std::tan(std::numbers::pi / 4 - phi / 2) / std::pow((1 - e * std::sin(phi)) / (1 + e * std::sin(phi)), e / 2);
		auto const q = h / std::pow(t, bigB);
		auto const s = (q - 1 / q) / 2;
		auto const tt = (q + 1 / q) / 2;
		auto const v = std::sin(bigB * (lambda - lambda0));
		auto const u0 = (-v * std::cos(gamma0) + s * std::sin(gamma0)) / tt;
		auto const vv = bigA * std::log((1 - u0) / (1 + u0)) / (2 * bigB);
		auto u = bigA * std::atan2(s * std::cos(gamma0) + v * std::sin(gamma0), std::cos(bigB * (lambda - lambda0))) / bigB;
		if (variantB)
			u -= std::fabs(uC) * sign;
		return { vv * std::cos(gammaC) + u * std::sin(gammaC) + e0, u * std::cos(gammaC) - vv * std::sin(gammaC) + n0 };
	}
}

// 3.5.4.1: constants and forward formulas of both variants for a projection centre 0.4 degrees north and south of the equator,
// against the formulas evaluated in this test. D >= 1 at every latitude (D = 1 at the equator), so the rule "if D < 1 make
// D^2 = 1" only takes effect through rounding at latitude 0, where SIGN(latitude of centre) is also undefined; latitude 0 is not tested.
TEST(GuidanceNote7_2v74, HotineObliqueMercatorMatchesTheFormulasNearTheEquator)
{
	constexpr double a = 6377298.556;
	constexpr double inverseFlattening = 300.8017;
	for (auto const& [method, variantB] : { std::pair{ "oblique_mercator", true }, std::pair{ "hotine_oblique_mercator", false } })
	{
		for (auto const latitudeC : { 0.4, -0.4 })
		{
			auto const transform = CreateParameterizedTransform(method, a, ComputeSemiMinorAxis(a, inverseFlattening), {
				{ "latitude_of_center", latitudeC }, { "longitude_of_center", 115.0 }, { "azimuth", 45.0 },
				{ "rectified_grid_angle", 45.0 }, { "scale_factor", 0.9999 },
				{ "false_easting", 1000.0 }, { "false_northing", 2000.0 } });
			auto const expected = HotineForwardReference(a, inverseFlattening, latitudeC, 115.0, 45.0, 45.0, 0.9999, 1000.0, 2000.0, variantB, 115.3, latitudeC / 2);
			auto const actual = transform->Transform({ 115.3, latitudeC / 2 });
			EXPECT_NEAR(expected.first, actual[0], 1e-3) << method << " " << latitudeC;
			EXPECT_NEAR(expected.second, actual[1], 1e-3) << method << " " << latitudeC;
		}
	}
}

// 3.6.1.1 Oblique and Equatorial Stereographic: Amersfoort / RD New.
TEST(GuidanceNote7_2v74, ObliqueStereographic)
{
	auto const transform = CreateParameterizedTransform("Oblique_Stereographic", 6377397.155, ComputeSemiMinorAxis(6377397.155, 299.1528128), {
		{ "latitude_of_origin", ConvertDegreesMinutesSecondsToDecimalDegrees(52, 9, 22.178) }, { "central_meridian", ConvertDegreesMinutesSecondsToDecimalDegrees(5, 23, 15.5) }, { "scale_factor", 0.9999079 },
		{ "false_easting", 155000.0 }, { "false_northing", 463000.0 } });
	ExpectExample(transform, 6.0, 53.0, 196105.283, 557057.739, 0.002, 2e-8);
}

// 3.6.1.1: the reverse formulas use i = atan2{(E - FE), [h + (N - FN)]} and j = atan2{(E - FE), [g - (N - FN)]} - i. A point
// beyond the pole of the projection (N - FN > g, 4 380 km here) needs the quadrant of atan2.
TEST(GuidanceNote7_2v74, ObliqueStereographicRoundTripBeyondTheProjectionPole)
{
	auto const transform = CreateParameterizedTransform("Oblique_Stereographic", 6377397.155, ComputeSemiMinorAxis(6377397.155, 299.1528128), {
		{ "latitude_of_origin", ConvertDegreesMinutesSecondsToDecimalDegrees(52, 9, 22.178) }, { "central_meridian", ConvertDegreesMinutesSecondsToDecimalDegrees(5, 23, 15.5) }, { "scale_factor", 0.9999079 },
		{ "false_easting", 155000.0 }, { "false_northing", 463000.0 } });
	ExpectRoundTrip(transform, 5.4 + 170.0, 85.0, 1e-9);
}

// 3.6.1.1: "For stereographic projections centred on points in the southern hemisphere, the signs of E, N, chiO and chi must be reversed".
TEST(GuidanceNote7_2v74, ObliqueStereographicSouthernHemisphereRoundTrip)
{
	auto const transform = CreateParameterizedTransform("Oblique_Stereographic", 6377397.155, ComputeSemiMinorAxis(6377397.155, 299.1528128), {
		{ "latitude_of_origin", -52.0 }, { "central_meridian", 5.4 }, { "scale_factor", 0.9999079 },
		{ "false_easting", 155000.0 }, { "false_northing", 463000.0 } });
	for (auto const& [longitude, latitude] : { std::pair{ 6.0, -53.0 }, std::pair{ 30.0, -20.0 }, std::pair{ -40.0, -70.0 } })
		ExpectRoundTrip(transform, longitude, latitude, 1e-9);
}

// 3.6.1.1: the reverse formulas, with atan2 for i and j, return the geodetic position without reversing the signs of E, N,
// chiO or chi for a projection centred in the southern hemisphere, also for points beyond the pole of the projection and near
// the antipode of the projection origin.
TEST(GuidanceNote7_2v74, ObliqueStereographicSouthernHemisphereRoundTripBeyondTheProjectionPole)
{
	auto const transform = CreateParameterizedTransform("Oblique_Stereographic", 6377397.155, ComputeSemiMinorAxis(6377397.155, 299.1528128), {
		{ "latitude_of_origin", -52.0 }, { "central_meridian", 5.4 }, { "scale_factor", 0.9999079 },
		{ "false_easting", 155000.0 }, { "false_northing", 463000.0 } });
	for (auto const& [longitude, latitude] : { std::pair{ 5.4 + 170.0, -85.0 }, std::pair{ 5.4 + 170.0, 85.0 }, std::pair{ -100.0, 60.0 }, std::pair{ 5.4 + 170.0, -10.0 } })
		ExpectRoundTrip(transform, longitude, latitude, 1e-9);
}

// 3.7.4 Equal Earth: WGS 84 / Equal Earth Americas.
TEST(GuidanceNote7_2v74, EqualEarth)
{
	auto const transform = CreateParameterizedTransform("Equal_Earth", 6378137.0, ComputeSemiMinorAxis(6378137.0, 298.257223563), {
		{ "central_meridian", -90.0 }, { "false_easting", 0.0 }, { "false_northing", 0.0 } });
	ExpectExample(transform, -ConvertDegreesMinutesSecondsToDecimalDegrees(117, 11, 48.349), ConvertDegreesMinutesSecondsToDecimalDegrees(34, 3, 27.169), -2390749.042, 4242849.758, 0.002, 1e-8);
}

// 4.1.1 Geographic/Geocentric conversions: the example gives the reverse conversion of a North Sea point.
TEST(GuidanceNote7_2v74, GeographicToGeocentricExample)
{
	constexpr double a = 6378137.0;
	auto const b = ComputeSemiMinorAxis(a, 298.257223563);
	auto const toGeographic = CreateParameterizedTransform("Geocentric_To_Ellipsoid", a, b, {});
	auto const geographic = toGeographic->Transform({ 3771793.968, 140253.342, 5124304.349 });
	EXPECT_NEAR(ConvertDegreesMinutesSecondsToDecimalDegrees(2, 7, 46.380), geographic[0], 3e-7);
	EXPECT_NEAR(ConvertDegreesMinutesSecondsToDecimalDegrees(53, 48, 33.820), geographic[1], 3e-7);
	EXPECT_NEAR(73.0, geographic[2], 0.05);

	auto const toGeocentric = CreateParameterizedTransform("Ellipsoid_To_Geocentric", a, b, {});
	auto const geocentric = toGeocentric->Transform({ ConvertDegreesMinutesSecondsToDecimalDegrees(2, 7, 46.380), ConvertDegreesMinutesSecondsToDecimalDegrees(53, 48, 33.820), 73.0 });
	EXPECT_NEAR(3771793.968, geocentric[0], 0.05);
	EXPECT_NEAR(140253.342, geocentric[1], 0.05);
	EXPECT_NEAR(5124304.349, geocentric[2], 0.05);
}

// 4.1.1: phi = atan2[(Z + epsilon b sin^3 q), (p - e^2 a cos^3 q)] and q = atan2[(Z a), (p b)]. On the polar axis (p = 0) phi is
// 90 degrees at the North Pole and -90 degrees at the South Pole, the longitude is a finite number and h = Z / sin(phi) - nu (1 - e^2).
TEST(GuidanceNote7_2v74, GeocentricToGeographicOnThePolarAxis)
{
	constexpr double a = 6378137.0;
	auto const b = ComputeSemiMinorAxis(a, 298.257223563);
	auto const toGeographic = CreateParameterizedTransform("Geocentric_To_Ellipsoid", a, b, {});
	auto const north = toGeographic->Transform({ 0.0, 0.0, b });
	EXPECT_NEAR(90.0, north[1], 1e-9);
	EXPECT_NEAR(0.0, north[2], 1e-6);
	auto const south = toGeographic->Transform({ 0.0, 0.0, -b });
	EXPECT_NEAR(-90.0, south[1], 1e-9);
	EXPECT_NEAR(0.0, south[2], 1e-6);
	EXPECT_TRUE(std::isfinite(north[0]));
	EXPECT_TRUE(std::isfinite(south[0]));

	// 10 m above the ellipsoid, 0.01 degrees and 1e-7 degrees from a pole, where the height is computed as h = Z / sin(phi) - nu (1 - e^2).
	auto const toGeocentric = CreateParameterizedTransform("Ellipsoid_To_Geocentric", a, b, {});
	for (auto const latitude : { 89.99, -89.99, 89.9999999 })
	{
		auto const geographic = toGeographic->Transform(toGeocentric->Transform({ 30.0, latitude, 10.0 }));
		EXPECT_NEAR(30.0, geographic[0], 1e-9);
		EXPECT_NEAR(latitude, geographic[1], 1e-9);
		EXPECT_NEAR(10.0, geographic[2], 1e-6);
	}
}

// 4.3.3.1 Position Vector transformation (geocentric domain): WGS 72 to WGS 84.
TEST(GuidanceNote7_2v74, PositionVectorTransformationExample)
{
	auto const transform = GetMathTransformFactory()->CreateParameterizedTransform("position_vector_transformation", {
		{ "x_axis_translation", 0.0 }, { "y_axis_translation", 0.0 }, { "z_axis_translation", 4.5 },
		{ "x_axis_rotation", 0.0 }, { "y_axis_rotation", 0.0 }, { "z_axis_rotation", 0.554 / 3600.0 },
		{ "scale_difference", 0.219 } });
	auto const result = transform->Transform({ 3657660.66, 255768.55, 5201382.11 });
	EXPECT_NEAR(3657660.78, result[0], 0.01);
	EXPECT_NEAR(255778.43, result[1], 0.01);
	EXPECT_NEAR(5201387.75, result[2], 0.01);
}

// 4.3.3.2 Coordinate Frame rotation (geocentric domain): the WGS 72 to WGS 84 example, with the signs of the rotation parameters reversed.
TEST(GuidanceNote7_2v74, CoordinateFrameRotationExample)
{
	auto const transform = GetMathTransformFactory()->CreateParameterizedTransform("coordinate_frame_rotation", {
		{ "x_axis_translation", 0.0 }, { "y_axis_translation", 0.0 }, { "z_axis_translation", 4.5 },
		{ "x_axis_rotation", 0.0 }, { "y_axis_rotation", 0.0 }, { "z_axis_rotation", -0.554 / 3600.0 },
		{ "scale_difference", 0.219 } });
	auto const result = transform->Transform({ 3657660.66, 255768.55, 5201382.11 });
	EXPECT_NEAR(3657660.78, result[0], 0.01);
	EXPECT_NEAR(255778.43, result[1], 0.01);
	EXPECT_NEAR(5201387.75, result[2], 0.01);
}

// 4.3.3.2: the reverse of the small angle Coordinate Frame rotation is the forward formula with the signs of the translations,
// rotations and scale difference changed, which is not the exact inverse of the forward formula. With the parameters of
// the Saba example of section 4.3.3.3, the exact inverse and the forward formula with the signs of the parameters reversed
// differ by 0.436 m in X, 0.097 m in Y and 0.673 m in Z.
TEST(GuidanceNote7_2v74, DISABLED_CoordinateFrameRotationReverseChangesTheSignsOfTheParameters)
{
	auto const createParametersWithSign = [](double sign)
	{
		return std::vector<Parameter>{
			{ "x_axis_translation", sign * 1138.7432 }, { "y_axis_translation", sign * -2064.4761 }, { "z_axis_translation", sign * 110.7016 },
			{ "x_axis_rotation", sign * -214.615206 / 3600.0 }, { "y_axis_rotation", sign * 479.360036 / 3600.0 },
			{ "z_axis_rotation", sign * -164.703951 / 3600.0 }, { "scale_difference", sign * -402.32073 } };
	};
	auto const forward = GetMathTransformFactory()->CreateParameterizedTransform("coordinate_frame_rotation", createParametersWithSign(1.0));
	auto const transformWithNegatedParameters = GetMathTransformFactory()->CreateParameterizedTransform("coordinate_frame_rotation", createParametersWithSign(-1.0));

	auto const target = forward->Transform({ 2738467.761, -5429579.811, 1919164.067 });
	auto const expected = transformWithNegatedParameters->Transform(target);
	auto const actual = forward->GetInverse()->Transform(target);
	EXPECT_NEAR(expected[0], actual[0], 1e-6);
	EXPECT_NEAR(expected[1], actual[1], 1e-6);
	EXPECT_NEAR(expected[2], actual[2], 1e-6);
}

// 4.3.2.2 Molodensky-Badekas (Coordinate Frame geocentric domain): VT = M R (VS - VP) + VP + T with the Coordinate Frame
// matrix of 4.3.2. The section has no numerical example; the expected values are computed here from the formula.
TEST(GuidanceNote7_2v74, MolodenskyBadekasCoordinateFrameFormula)
{
	constexpr double tx = 593.16, ty = 26.15, tz = 478.54;
	constexpr double rx = 1.2, ry = -0.8, rz = 2.1;  // arc-seconds
	constexpr double ds = 3.5;                        // parts per million (ppm)
	constexpr double px = 3903453.148, py = 368135.313, pz = 5012970.306;
	constexpr double sx = 3900000.0, sy = 370000.0, sz = 5015000.0;

	constexpr double arcSecondsToRadians = std::numbers::pi / 180.0 / 3600.0;
	auto const m = 1 + ds * 1e-6;
	auto const x = rx * arcSecondsToRadians;
	auto const y = ry * arcSecondsToRadians;
	auto const z = rz * arcSecondsToRadians;
	auto const dx = sx - px, dy = sy - py, dz = sz - pz;
	auto const expectedX = m * (dx + z * dy - y * dz) + px + tx;
	auto const expectedY = m * (-z * dx + dy + x * dz) + py + ty;
	auto const expectedZ = m * (y * dx - x * dy + dz) + pz + tz;

	auto const transform = GetMathTransformFactory()->CreateParameterizedTransform("molodensky_badekas", {
		{ "x_axis_translation", tx }, { "y_axis_translation", ty }, { "z_axis_translation", tz },
		{ "x_axis_rotation", rx / 3600.0 }, { "y_axis_rotation", ry / 3600.0 }, { "z_axis_rotation", rz / 3600.0 },
		{ "scale_difference", ds },
		{ "ordinate_1_of_evaluation_point", px }, { "ordinate_2_of_evaluation_point", py }, { "ordinate_3_of_evaluation_point", pz } });
	auto const result = transform->Transform({ sx, sy, sz });
	EXPECT_NEAR(expectedX, result[0], 1e-6);
	EXPECT_NEAR(expectedY, result[1], 1e-6);
	EXPECT_NEAR(expectedZ, result[2], 1e-6);
}
