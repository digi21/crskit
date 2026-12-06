// European Petroleum Survey Group (EPSG) method 1087, Geocentric translations (geog2D domain) by grid (IGN): the reader of the
// GR3D text grids of the Institut national de l'information geographique et forestiere (IGN) and the transformation from
// Nouvelle Triangulation Francaise (NTF, EPSG 4275) to Reseau geodesique francais 1993 (RGF93) version 1 (RGF93 v1, EPSG
// 4171) with EPSG operation 9327 and the grid gr3df97a.txt. Not part of the Geospatial Integrity of Geoscience Software
// (GIGS) suite (no "Test5xxx" prefix).

#include "TestBase.h"
#include "../crskit/CoordinateTransformations/Algorithms/GeocentricTranslationsByGridIgn.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <numbers>
#include <string>

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::CoordinateTransformations;
using namespace CrsKit::CoordinateTransformations::Algorithms;

namespace
{
	// GR3D text grid from 2 to 4 degrees of longitude and from 46 to 47 degrees of latitude, steps of 1 degree.
	// getNodeTranslations returns tx, ty and tz in metres for a node.
	template <typename NodeTranslationProvider>
	auto CreateGridText(NodeTranslationProvider getNodeTranslations) -> std::string
	{
		std::string text = " GR3D  002024 024 20370201\r\n GR3D1    2.0000   4.0000  46.0000  47.0000   1.0000   1.0000\r\n GR3D2 INTERPOLATION BILINEAIRE\r\n GR3D3 PREC CM 01:5 02:10 03:20 04:50 99>100\r\n";
		for (auto longitude = 2; longitude <= 4; ++longitude)
			for (auto latitude = 46; latitude <= 47; ++latitude)
			{
				auto const [tx, ty, tz] = getNodeTranslations(longitude, latitude);
				text += std::format("00002 {:14.9f} {:14.9f} {:9.3f} {:9.3f} {:9.3f}  01  0000\r\n", static_cast<double>(longitude), static_cast<double>(latitude), tx, ty, tz);
			}
		return text;
	}

	// Clarke 1880 (IGN) and Geodetic Reference System 1980 (GRS 1980), the ellipsoids of NTF and RGF93.
	auto GetClarke1880IgnEllipsoid() -> Ellipsoid
	{
		return std::dynamic_pointer_cast<GeographicCoordinateSystem>(GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(4275))->GetHorizontalDatum()->GetEllipsoid();
	}

	auto GetGrs1980Ellipsoid() -> Ellipsoid
	{
		return std::dynamic_pointer_cast<GeographicCoordinateSystem>(GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(4171))->GetHorizontalDatum()->GetEllipsoid();
	}

	// Geocentric coordinates in metres of longitude and latitude in degrees with an ellipsoidal height of 0 metres.
	auto ToGeocentric(Ellipsoid const& ellipsoid, double longitudeDegrees, double latitudeDegrees) -> std::array<double, 3>
	{
		auto const semiMajorAxisMetres = ellipsoid.GetSemiMajorAxis();
		auto const eccentricitySquared = ellipsoid.GetEccentricity() * ellipsoid.GetEccentricity();
		auto const longitude = longitudeDegrees * std::numbers::pi / 180.0;
		auto const latitude = latitudeDegrees * std::numbers::pi / 180.0;
		auto const primeVerticalRadiusMetres = semiMajorAxisMetres / std::sqrt(1.0 - eccentricitySquared * std::sin(latitude) * std::sin(latitude));
		return { primeVerticalRadiusMetres * std::cos(latitude) * std::cos(longitude), primeVerticalRadiusMetres * std::cos(latitude) * std::sin(longitude),
			(1.0 - eccentricitySquared) * primeVerticalRadiusMetres * std::sin(latitude) };
	}

	// Longitude and latitude in degrees of geocentric coordinates in metres, by fixed-point iteration on the latitude.
	auto ToLongitudeLatitude(Ellipsoid const& ellipsoid, std::array<double, 3> const& geocentric) -> std::array<double, 2>
	{
		auto const semiMajorAxisMetres = ellipsoid.GetSemiMajorAxis();
		auto const eccentricitySquared = ellipsoid.GetEccentricity() * ellipsoid.GetEccentricity();
		auto const distanceFromPolarAxisMetres = std::hypot(geocentric[0], geocentric[1]);
		auto latitude = std::atan2(geocentric[2], distanceFromPolarAxisMetres * (1.0 - eccentricitySquared));
		for (auto iteration = 0; iteration < 20; ++iteration)
		{
			auto const primeVerticalRadiusMetres = semiMajorAxisMetres / std::sqrt(1.0 - eccentricitySquared * std::sin(latitude) * std::sin(latitude));
			auto const height = distanceFromPolarAxisMetres / std::cos(latitude) - primeVerticalRadiusMetres;
			latitude = std::atan2(geocentric[2], distanceFromPolarAxisMetres * (1.0 - eccentricitySquared * primeVerticalRadiusMetres / (primeVerticalRadiusMetres + height)));
		}
		return { std::atan2(geocentric[1], geocentric[0]) * 180.0 / std::numbers::pi, latitude * 180.0 / std::numbers::pi };
	}

	// The tx, ty and tz translations, in metres, of EPSG operation 1651, used as the standard transformation T0 by EPSG
	// operation 9327.
	constexpr std::array kStandardTranslations{ -168.0, -60.0, 320.0 };
}

// When every node contains the translations of T0, the forward transformation matches the standard geocentric transformation
// T0: the conversion to geocentric coordinates on Clarke 1880 (IGN) with an ellipsoidal height of 0 metres, the translations,
// and the conversion to longitude and latitude on GRS 1980. The inverse reproduces each source coordinate within an absolute
// tolerance of 2e-8 degrees.
TEST(GeocentricTranslationsByGridIgn, ConstantGridEqualsTheStandardTranslations)
{
	auto const grid = std::make_shared<GeocentricTranslationGridIgn const>(CreateGridText([](int, int) { return kStandardTranslations; }), "constant.txt");
	auto const transformation = std::make_shared<GeocentricTranslationsByGridIgn>(grid, GetClarke1880IgnEllipsoid(), GetGrs1980Ellipsoid(), kStandardTranslations, true);

	std::vector<double> const point{ 2.35, 46.5 };
	auto const geocentric = ToGeocentric(GetClarke1880IgnEllipsoid(), point[0], point[1]);
	auto const expected = ToLongitudeLatitude(GetGrs1980Ellipsoid(), { geocentric[0] + kStandardTranslations[0], geocentric[1] + kStandardTranslations[1], geocentric[2] + kStandardTranslations[2] });

	auto const transformed = transformation->Transform(point);
	ASSERT_EQ(2u, transformed.size());
	EXPECT_NEAR(expected[0], transformed[0], 1e-12);
	EXPECT_NEAR(expected[1], transformed[1], 1e-12);

	// The intermediate target geocentric coordinates correspond to a nonzero ellipsoidal height. Transform discards that height,
	// and the inverse assumes 0 metres, so the inverse result can differ from the source coordinates.
	auto const inverseTransformedPoint = transformation->GetInverse()->Transform(transformed);
	EXPECT_NEAR(point[0], inverseTransformedPoint[0], 2e-8);
	EXPECT_NEAR(point[1], inverseTransformedPoint[1], 2e-8);
}

// Bilinear interpolation: tx grows 1 metre per degree of longitude and ty 2 metres per degree of latitude; tz is constant.
TEST(GeocentricTranslationsByGridIgn, GridInterpolatesBilinearly)
{
	GeocentricTranslationGridIgn const grid{ CreateGridText([](int longitude, int latitude) { return std::array{ static_cast<double>(longitude), 2.0 * latitude, 5.0 }; }), "linear.txt" };
	auto const translations = grid.Interpolate(2.25, 46.75);
	EXPECT_NEAR(2.25, translations[0], 1e-12);
	EXPECT_NEAR(93.5, translations[1], 1e-12);
	EXPECT_NEAR(5.0, translations[2], 1e-12);

	// The east and north edges belong to the grid; a point beyond them does not.
	EXPECT_NEAR(4.0, grid.Interpolate(4.0, 47.0)[0], 1e-12);
	EXPECT_THROW(static_cast<void>(grid.Interpolate(4.01, 46.5)), CoordinateOutsideDomainException);
	EXPECT_THROW(static_cast<void>(grid.Interpolate(3.0, 45.99)), CoordinateOutsideDomainException);
}

// The GeocentricTranslationGridIgn constructor throws UnsupportedFormatException for text outside the GR3D format or for a
// grid with a missing node; the exception message names the grid.
TEST(GeocentricTranslationsByGridIgn, MalformedGridThrowsUnsupportedFormatException)
{
	try
	{
		GeocentricTranslationGridIgn const grid{ "binary grid of another format", "ARAMCO_AAA-KSAGRF_6.tac" };
		FAIL() << "expected UnsupportedFormatException";
	}
	catch (UnsupportedFormatException const& exception)
	{
		EXPECT_NE(std::string::npos, std::string{ exception.what() }.find("ARAMCO_AAA-KSAGRF_6.tac")) << exception.what();
	}

	auto text = CreateGridText([](int, int) { return kStandardTranslations; });
	text.erase(text.rfind("00002"));
	EXPECT_THROW(GeocentricTranslationGridIgn(text, "incomplete.txt"), UnsupportedFormatException);
}

// NTF (EPSG 4275) to RGF93 v1 (EPSG 4171) with EPSG operation 9327 and gr3df97a.txt, compared with PROJ 9.8.1, which applies
// the same operation with the grid fr_ign_gr3df97a.tif converted from gr3df97a.txt. The test uses
// CRSKIT_TEST_IGN_GRID_DIRECTORY when the variable is nonempty; otherwise, it uses the data directory. The test is skipped if
// gr3df97a.txt is absent from the selected directory.
TEST(GeocentricTranslationsByGridIgn, NtfToRgf93MatchesProj)
{
	auto const context = GetDefaultContext();
	auto const savedDataDirectory = context->dataDirectory;
	if (auto const* directory = std::getenv("CRSKIT_TEST_IGN_GRID_DIRECTORY"); nullptr != directory && '\0' != *directory)
		context->dataDirectory = std::string{ directory } + "/";
	if (!IsGridFileInstalled("gr3df97a.txt"))
	{
		context->dataDirectory = savedDataDirectory;
		GTEST_SKIP() << "gr3df97a.txt not installed in the data directory";
	}

	// Latitude and longitude in degrees of NTF and the RGF93 v1 result of PROJ.
	struct NtfToRgf93ReferencePoint
	{
		double ntfLatitude, ntfLongitude, rgf93Latitude, rgf93Longitude;
	};
	constexpr std::array kReferencePoints{
		NtfToRgf93ReferencePoint{ 48.85, 2.35, 48.849933560544, 2.349295595185 },
		NtfToRgf93ReferencePoint{ 43.3, 5.37, 43.300023679880, 5.369466943436 },
		NtfToRgf93ReferencePoint{ 45.75, 3.9, 45.749968108962, 3.899374669792 } };

	auto const transformation = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(4275), GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(4171));
	context->dataDirectory = savedDataDirectory;
	EXPECT_EQ("9327", transformation->GetAuthorityCode());
	auto const forward = transformation->GetMathTransform();
	auto const inverse = forward->GetInverse();
	// The forward transformation is checked with an absolute tolerance of 2e-9 degrees for each latitude and longitude component.
	for (auto const& referencePoint : kReferencePoints)
	{
		auto const rgf93 = forward->Transform({ referencePoint.ntfLatitude, referencePoint.ntfLongitude });
		EXPECT_NEAR(referencePoint.rgf93Latitude, rgf93[0], 2e-9);
		EXPECT_NEAR(referencePoint.rgf93Longitude, rgf93[1], 2e-9);
		auto const ntf = inverse->Transform({ referencePoint.rgf93Latitude, referencePoint.rgf93Longitude });
		EXPECT_NEAR(referencePoint.ntfLatitude, ntf[0], 2e-8);
		EXPECT_NEAR(referencePoint.ntfLongitude, ntf[1], 2e-8);
	}
}

// CreateFromCoordinateSystems throws GridFileNotFoundException when creating the transformation from NTF (EPSG 4275) to RGF93 v1
// (EPSG 4171) if gr3df97a.txt cannot be opened in the data directory; the exception holds the grid name and the operation 9327.
TEST(GeocentricTranslationsByGridIgn, MissingGridThrowsGridFileNotFoundException)
{
	auto const context = GetDefaultContext();
	auto const savedDataDirectory = context->dataDirectory;
	auto const emptyDirectory = std::filesystem::temp_directory_path() / "crskit_tests_empty_ign_grid_directory";
	std::filesystem::create_directories(emptyDirectory);
	context->dataDirectory = emptyDirectory.string() + "/";
	try
	{
		static_cast<void>(GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(4275), GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(4171)));
		ADD_FAILURE() << "expected GridFileNotFoundException";
	}
	catch (GridFileNotFoundException const& exception)
	{
		EXPECT_EQ("gr3df97a.txt", exception.gridFileName);
		EXPECT_EQ(9327, exception.operationCode);
	}
	context->dataDirectory = savedDataDirectory;
}
