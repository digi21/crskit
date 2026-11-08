// StaticCoordinateTransformationFactory::CreateFromCoordinateSystems between a geocentric coordinate reference system (CRS)
// and a compound CRS (horizontal + vertical). The transformation must equal the chain geocentric CRS -> geographic 3D CRS of
// the geocentric datum -> compound CRS, and the chain compound CRS -> geographic 3D CRS -> geocentric CRS for the opposite
// direction. Each test compares the transformation with the chain point by point and prints the maximum difference in metres.
// The tests that need a geoid grid (EGM08_REDNAP.txt for the Alicante height, EGM08_REDNAP_Canarias.txt for the Lanzarote
// height) are skipped when the grid is missing from the data directory.

#include "TestBase.h"
#include "../crskit/IUtilities.h"
#include "../crskit/CoordinateTransformations/CoordinateOperation.h"

#include <algorithm>
#include <iostream>

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::CoordinateTransformations;

namespace
{
	using Point = std::vector<double>;

	auto CreateCatalogueCoordinateSystem(int code) -> std::shared_ptr<CoordinateSystem>
	{
		return GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(code);
	}

	auto CreateCatalogueCompoundCoordinateSystem(int horizontalCode, int verticalCode) -> std::shared_ptr<CoordinateSystem>
	{
		return std::dynamic_pointer_cast<CoordinateSystem>(GetCoordinateSystemAuthorityFactory()->CreateCompoundCoordinateSystem(horizontalCode, verticalCode));
	}

	// The operation selection callback returns the code of the first operation in its operations argument, so that the direct
	// transformation and the chain use the same datum shift. An unknown vertical CRS keeps the height as it is.
	auto CreateOptions() -> CoordinateTransformationOptions
	{
		CoordinateTransformationOptions options;
		options.unknownCrsPolicy = UnknownCrsPolicy::Identity;
		options.selectOperation = [](std::string const&, std::string const&, std::vector<CoordinateOperation> const& operations) { return operations.front().Code; };
		return options;
	}

	auto CreateMathTransform(std::shared_ptr<CoordinateSystem> const& source, std::shared_ptr<CoordinateSystem> const& target) -> std::shared_ptr<IMathTransform>
	{
		return GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(source, target, CreateOptions())->GetMathTransform();
	}

	// Largest absolute difference between corresponding coordinates of the two points.
	auto ComputeMaximumAbsoluteCoordinateDifference(Point const& first, Point const& second) -> double
	{
		EXPECT_EQ(first.size(), second.size());
		auto maximumDifference = 0.0;
		for (std::size_t coordinateIndex = 0; coordinateIndex < std::min(first.size(), second.size()); ++coordinateIndex)
			maximumDifference = std::max(maximumDifference, std::abs(first[coordinateIndex] - second[coordinateIndex]));
		return maximumDifference;
	}

	// Geocentric coordinates (metres) of the points given as latitude and longitude (degrees) and ellipsoidal height (metres)
	// in the geographic 3D CRS of the catalogue.
	auto CreateGeocentricPoints(int geographic3DCode, int geocentricCode, std::vector<Point> const& geographicPoints) -> std::vector<Point>
	{
		auto const toGeocentric = CreateMathTransform(CreateCatalogueCoordinateSystem(geographic3DCode), CreateCatalogueCoordinateSystem(geocentricCode));
		std::vector<Point> geocentricPoints;
		for (auto const& geographicPoint : geographicPoints)
			geocentricPoints.push_back(toGeocentric->Transform(geographicPoint));
		return geocentricPoints;
	}

	// Compares, for each geocentric point, the transformation geocentric -> target with the chain geocentric -> geographic
	// 3D -> target, and the transformation target -> geocentric with the chain target -> geographic 3D -> geocentric. In each
	// direction, the maximum absolute difference between corresponding coordinate values must not exceed tolerance, using
	// each coordinate's CRS unit. After transformation to the target CRS and back to the geocentric CRS, the maximum absolute
	// coordinate difference from the original geocentric point must not exceed roundTripTolerance metres.
	auto ExpectDirectEqualsChain(int geocentricCode, int geographic3DCode, std::shared_ptr<CoordinateSystem> const& target, std::vector<Point> const& geocentricPoints, double tolerance, double roundTripTolerance) -> void
	{
		auto const geocentric = CreateCatalogueCoordinateSystem(geocentricCode);
		auto const geographic3D = CreateCatalogueCoordinateSystem(geographic3DCode);

		std::shared_ptr<IMathTransform> direct;
		std::shared_ptr<IMathTransform> inverse;
		std::shared_ptr<IMathTransform> geocentricToGeographic3D;
		std::shared_ptr<IMathTransform> geographic3DToTarget;
		std::shared_ptr<IMathTransform> targetToGeographic3D;
		std::shared_ptr<IMathTransform> geographic3DToGeocentric;
		try
		{
			direct = CreateMathTransform(geocentric, target);
			inverse = CreateMathTransform(target, geocentric);
			geocentricToGeographic3D = CreateMathTransform(geocentric, geographic3D);
			geographic3DToTarget = CreateMathTransform(geographic3D, target);
			targetToGeographic3D = CreateMathTransform(target, geographic3D);
			geographic3DToGeocentric = CreateMathTransform(geographic3D, geocentric);
		}
		catch (GridFileNotFoundException const& exception)
		{
			GTEST_SKIP() << exception.what();
		}

		auto directMaximumDifference = 0.0;
		auto inverseMaximumDifference = 0.0;
		auto roundTripMaximumDifference = 0.0;
		for (auto const& geocentricPoint : geocentricPoints)
		{
			auto const targetPoint = direct->Transform(geocentricPoint);
			directMaximumDifference = std::max(directMaximumDifference, ComputeMaximumAbsoluteCoordinateDifference(targetPoint, geographic3DToTarget->Transform(geocentricToGeographic3D->Transform(geocentricPoint))));
			inverseMaximumDifference = std::max(inverseMaximumDifference, ComputeMaximumAbsoluteCoordinateDifference(inverse->Transform(targetPoint), geographic3DToGeocentric->Transform(targetToGeographic3D->Transform(targetPoint))));
			roundTripMaximumDifference = std::max(roundTripMaximumDifference, ComputeMaximumAbsoluteCoordinateDifference(geocentricPoint, inverse->Transform(targetPoint)));
		}

		std::cout << "[  COORDINATE DIFFERENCES  ] geocentric -> target maximum absolute difference with the chain (in each target coordinate's CRS unit): " << directMaximumDifference
			<< "; target -> geocentric maximum difference with the chain: " << inverseMaximumDifference
			<< "; round trip maximum difference: " << roundTripMaximumDifference << std::endl;
		EXPECT_LE(directMaximumDifference, tolerance);
		EXPECT_LE(inverseMaximumDifference, tolerance);
		EXPECT_LE(roundTripMaximumDifference, roundTripTolerance);
	}

	// Latitude and longitude (degrees) and ellipsoidal height (metres) of points in the area of use of ETRS89 / UTM zone 30N
	// (Bronchales, Madrid, Alicante).
	std::vector<Point> const kPeninsulaGeographicPoints{ { 40.5, -1.5, 1630.0 }, { 40.4, -3.7, 700.0 }, { 38.35, -0.48, 20.0 } };

	// Latitude and longitude (degrees) and ellipsoidal height (metres) of points in Lanzarote.
	std::vector<Point> const kLanzaroteGeographicPoints{ { 29.0, -13.6, 100.0 }, { 28.95, -13.55, 5.0 }, { 29.05, -13.7, 400.0 } };

	// The tests use a maximum absolute coordinate difference of 1e-6 in each coordinate's CRS unit for comparisons with the
	// chain, and 1e-3 metres for geocentric round trips, because the inverse transformation of a geoid grid interpolates the
	// grid.
	constexpr auto kChainTolerance = 1e-6;
	constexpr auto kRoundTripTolerance = 1e-3;
}

// WGS 84 geocentric (EPSG 4978) to ETRS89 / UTM zone 30N + Alicante height (EPSG 25830 + 5782): the direct transformation
// equals the chain through WGS 84 3D (EPSG 4979).
TEST(GeocentricToCompound, Wgs84GeocentricToUtmZone30NAndAlicanteHeight)
{
	ExpectDirectEqualsChain(4978, 4979, CreateCatalogueCompoundCoordinateSystem(25830, 5782), CreateGeocentricPoints(4979, 4978, kPeninsulaGeographicPoints), kChainTolerance, kRoundTripTolerance);
}

// ETRS89 geocentric (EPSG 4936) to ETRS89 / UTM zone 30N + Alicante height: the direct transformation equals the chain
// through ETRS89 3D (EPSG 4937).
TEST(GeocentricToCompound, Etrs89GeocentricToUtmZone30NAndAlicanteHeight)
{
	ExpectDirectEqualsChain(4936, 4937, CreateCatalogueCompoundCoordinateSystem(25830, 5782), CreateGeocentricPoints(4937, 4936, kPeninsulaGeographicPoints), kChainTolerance, kRoundTripTolerance);
}

// WGS 84 geocentric to REGCAN95 / UTM zone 28N + Lanzarote height (EPSG 4083 + 9395), whose geoid grid is the one of
// EPSG operation 9415.
TEST(GeocentricToCompound, Wgs84GeocentricToRegcan95UtmZone28NAndLanzaroteHeight)
{
	ExpectDirectEqualsChain(4978, 4979, CreateCatalogueCompoundCoordinateSystem(4083, 9395), CreateGeocentricPoints(4979, 4978, kLanzaroteGeographicPoints), kChainTolerance, kRoundTripTolerance);
}

// ETRS89 geocentric to ETRS89 geographic 2D + Alicante height (EPSG 4258 + 5782): the compound CRS has a geographic
// horizontal component.
TEST(GeocentricToCompound, Etrs89GeocentricToGeographic2DAndAlicanteHeight)
{
	ExpectDirectEqualsChain(4936, 4937, CreateCatalogueCompoundCoordinateSystem(4258, 5782), CreateGeocentricPoints(4937, 4936, kPeninsulaGeographicPoints), kChainTolerance, kRoundTripTolerance);
}

// ETRS89 geocentric to ETRS89 / UTM zone 30N + the unknown vertical CRS of GetUnknownVerticalWkt, which needs no grid: the
// height passes unchanged between the geographic 3D CRS and the compound CRS.
TEST(GeocentricToCompound, Etrs89GeocentricToUtmZone30NAndUnknownVertical)
{
	auto const utilities = GetUtilities();
	auto const compoundWkt = utilities->CreateCompoundCrsWktFromHorizontalAndVerticalCrs(utilities->GetWktFromEpsgCode(25830), utilities->GetUnknownVerticalWkt());
	auto const compound = GetCoordinateSystemFactory()->CreateFromWkt(compoundWkt);
	ASSERT_EQ(3, compound->GetDimension());
	ExpectDirectEqualsChain(4936, 4937, compound, CreateGeocentricPoints(4937, 4936, kPeninsulaGeographicPoints), kChainTolerance, kRoundTripTolerance);
}

// The transformation from WGS 84 geocentric to ETRS89 / UTM zone 30N with an unknown vertical CRS changes the datum from WGS 84
// to ETRS89 without requiring a grid.
TEST(GeocentricToCompound, Wgs84GeocentricToUtmZone30NAndUnknownVertical)
{
	auto const utilities = GetUtilities();
	auto const compoundWkt = utilities->CreateCompoundCrsWktFromHorizontalAndVerticalCrs(utilities->GetWktFromEpsgCode(25830), utilities->GetUnknownVerticalWkt());
	auto const compound = GetCoordinateSystemFactory()->CreateFromWkt(compoundWkt);
	ExpectDirectEqualsChain(4978, 4979, compound, CreateGeocentricPoints(4979, 4978, kPeninsulaGeographicPoints), kChainTolerance, kRoundTripTolerance);
}

// Geocentric CRS without EPSG code to a compound CRS: the datum of the geocentric CRS is the datum of the horizontal CRS, so
// the geocentric-to-compound transformation must produce the same compound coordinates as the sequence geocentric -> ETRS89
// geographic 3D -> compound.
TEST(GeocentricToCompound, GeocentricWithoutCodeToUtmZone30NAndUnknownVertical)
{
	auto const geocentric = GetCoordinateSystemFactory()->CreateFromWkt(
		R"WKT(GEOCCS["ETRS89 geocentric",DATUM["European_Terrestrial_Reference_System_1989",SPHEROID["GRS 1980",6378137,298.257222101]],PRIMEM["Greenwich",0],UNIT["metre",1]])WKT");
	auto const utilities = GetUtilities();
	auto const compound = GetCoordinateSystemFactory()->CreateFromWkt(utilities->CreateCompoundCrsWktFromHorizontalAndVerticalCrs(utilities->GetWktFromEpsgCode(25830), utilities->GetUnknownVerticalWkt()));
	auto const direct = CreateMathTransform(geocentric, compound);
	auto const reference = CreateMathTransform(CreateCatalogueCoordinateSystem(4937), compound);
	auto const geocentricToGeographic3D = CreateMathTransform(CreateCatalogueCoordinateSystem(4936), CreateCatalogueCoordinateSystem(4937));

	auto maximumDifference = 0.0;
	for (auto const& geocentricPoint : CreateGeocentricPoints(4937, 4936, kPeninsulaGeographicPoints))
		maximumDifference = std::max(maximumDifference, ComputeMaximumAbsoluteCoordinateDifference(direct->Transform(geocentricPoint), reference->Transform(geocentricToGeographic3D->Transform(geocentricPoint))));
	std::cout << "[  COORDINATE DIFFERENCES  ] geocentric without code -> compound maximum absolute difference with the chain: " << maximumDifference << std::endl;
	EXPECT_LE(maximumDifference, 1e-3);
}

// ETRS89 geocentric (EPSG 4936) <-> ETRS89 / UTM zone 30N + Alicante height. Utilities::CreateTransformToGeocentric receives
// the horizontal and vertical CRSs, not the geocentric CRS, and returns compoundToGeocentricSteps and
// geocentricToCompoundSteps. The test compares each sequence, within 1 mm, with the transformation in the corresponding
// direction.
TEST(GeocentricToCompound, Etrs89GeocentricEqualsCreateTransformToGeocentric)
{
	auto const horizontal = CreateCatalogueCoordinateSystem(25830);
	auto const vertical = CreateCatalogueCoordinateSystem(5782);
	std::vector<std::shared_ptr<IMathTransform>> compoundToGeocentricSteps;
	std::vector<std::shared_ptr<IMathTransform>> geocentricToCompoundSteps;
	std::shared_ptr<IMathTransform> geocentricToCompound;
	std::shared_ptr<IMathTransform> compoundToGeocentric;
	try
	{
		GetUtilities()->CreateTransformToGeocentric(horizontal, vertical, compoundToGeocentricSteps, geocentricToCompoundSteps,
			[](std::string const&, std::string const&) -> std::shared_ptr<IMathTransform> { return nullptr; },
			[](std::string const&, std::string const&, std::vector<CoordinateOperation> const& operations) { return operations.front().Code; });
		auto const compound = CreateCatalogueCompoundCoordinateSystem(25830, 5782);
		geocentricToCompound = CreateMathTransform(CreateCatalogueCoordinateSystem(4936), compound);
		compoundToGeocentric = CreateMathTransform(compound, CreateCatalogueCoordinateSystem(4936));
	}
	catch (GridFileNotFoundException const& exception)
	{
		GTEST_SKIP() << exception.what();
	}

	auto const applySteps = [](std::vector<std::shared_ptr<IMathTransform>> const& steps, Point point)
	{
		for (auto const& step : steps)
			point = step->Transform(point);
		return point;
	};
	auto maximumDifference = 0.0;
	for (auto const& geocentricPoint : CreateGeocentricPoints(4937, 4936, kPeninsulaGeographicPoints))
	{
		auto const compoundPoint = applySteps(geocentricToCompoundSteps, geocentricPoint);
		maximumDifference = std::max(maximumDifference, ComputeMaximumAbsoluteCoordinateDifference(compoundPoint, geocentricToCompound->Transform(geocentricPoint)));
		maximumDifference = std::max(maximumDifference, ComputeMaximumAbsoluteCoordinateDifference(applySteps(compoundToGeocentricSteps, compoundPoint), compoundToGeocentric->Transform(compoundPoint)));
	}
	std::cout << "[  COORDINATE DIFFERENCES  ] geocentric <-> compound maximum absolute difference with CreateTransformToGeocentric: " << maximumDifference << std::endl;
	EXPECT_LE(maximumDifference, kRoundTripTolerance);
}

namespace
{
	constexpr auto kVerticalWithoutCodeWkt = R"(VERT_CS["my vertical",VERT_DATUM["my datum",2005],UNIT["metre",1],AXIS["Up",UP]])";
	constexpr auto kEtrs89GeocentricWithoutCodeWkt = R"(GEOCCS["ETRS89 geocentric",DATUM["European_Terrestrial_Reference_System_1989",SPHEROID["GRS 1980",6378137,298.257222101]],PRIMEM["Greenwich",0],UNIT["metre",1]])";

	auto CreateVerticalWithoutCode() -> std::shared_ptr<CoordinateSystem>
	{
		return GetCoordinateSystemFactory()->CreateFromWkt(kVerticalWithoutCodeWkt);
	}

	auto CreateEtrs89GeocentricWithoutCode() -> std::shared_ptr<CoordinateSystem>
	{
		return GetCoordinateSystemFactory()->CreateFromWkt(kEtrs89GeocentricWithoutCodeWkt);
	}
}

// CreateMathTransform throws TransformationNotFoundException when the source coordinate reference system is geocentric and the target is vertical.
TEST(GeocentricToCompound, Epsg4978ToVerticalWithoutCodeThrowsTransformationNotFound)
{
	EXPECT_THROW(CreateMathTransform(CreateCatalogueCoordinateSystem(4978), CreateVerticalWithoutCode()), TransformationNotFoundException);
}

TEST(GeocentricToCompound, Epsg4936ToVerticalWithoutCodeThrowsTransformationNotFound)
{
	EXPECT_THROW(CreateMathTransform(CreateCatalogueCoordinateSystem(4936), CreateVerticalWithoutCode()), TransformationNotFoundException);
}

TEST(GeocentricToCompound, GeocentricWithoutCodeToVerticalWithoutCodeThrowsTransformationNotFound)
{
	EXPECT_THROW(CreateMathTransform(CreateEtrs89GeocentricWithoutCode(), CreateVerticalWithoutCode()), TransformationNotFoundException);
}

TEST(GeocentricToCompound, GeocentricWithoutCodeToEpsg5782ThrowsTransformationNotFound)
{
	EXPECT_THROW(CreateMathTransform(CreateEtrs89GeocentricWithoutCode(), CreateCatalogueCoordinateSystem(5782)), TransformationNotFoundException);
}

TEST(GeocentricToCompound, GetBothHorizontalSystemsAreIdenticalWithGeocentricCrs)
{
	auto const utilities = GetUtilities();
	auto const epsg4978Wkt = utilities->GetWktFromEpsgCode(4978);
	auto const epsg4936Wkt = utilities->GetWktFromEpsgCode(4936);
	EXPECT_TRUE(utilities->GetBothHorizontalSystemsAreIdentical(epsg4978Wkt, epsg4978Wkt));
	EXPECT_FALSE(utilities->GetBothHorizontalSystemsAreIdentical(epsg4978Wkt, epsg4936Wkt));
	EXPECT_NO_THROW(static_cast<void>(utilities->GetBothHorizontalSystemsAreIdentical(kEtrs89GeocentricWithoutCodeWkt, epsg4978Wkt)));
	EXPECT_NO_THROW(static_cast<void>(utilities->GetBothHorizontalSystemsAreIdentical(kEtrs89GeocentricWithoutCodeWkt, kEtrs89GeocentricWithoutCodeWkt)));
	EXPECT_FALSE(utilities->GetBothHorizontalSystemsAreIdentical(kVerticalWithoutCodeWkt, epsg4978Wkt));
}