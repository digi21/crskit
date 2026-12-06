// With CoordinateTransformationOptions::trimOutputToTargetDimension set to true, a transformation to a vertical coordinate
// reference system (CRS) returns only the height, and a transformation from a geocentric CRS to a two-dimensional CRS returns
// the first two coordinates. Not part of the GIGS suite (no "Test5xxx" prefix).

#include "TestBase.h"

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::CoordinateTransformations;

namespace
{
	auto CreateCrsFromEpsgCode(int epsgCode) -> std::shared_ptr<CoordinateSystem>
	{
		return GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(epsgCode);
	}

	auto CreateTransformationFromEpsgCodes(int sourceEpsgCode, int targetEpsgCode, bool trimOutputToTargetDimension) -> std::shared_ptr<ICoordinateTransformation>
	{
		CoordinateTransformationOptions options;
		options.trimOutputToTargetDimension = trimOutputToTargetDimension;
		return GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(CreateCrsFromEpsgCode(sourceEpsgCode), CreateCrsFromEpsgCode(targetEpsgCode), options);
	}

	// ETRS89 geocentric coordinates in metres of latitude 40 degrees, longitude -3 degrees and ellipsoidal height 0 metres.
	std::vector<double> const kGeocentricPoint{ 4886002.3144, -256064.5309, 4077985.5721 };
}

// ETRS89 geographic 3D (EPSG 4937) to Alicante height (EPSG 5782): the trimmed transformation returns the third coordinate of
// the transformation without the option, and its inverse throws OperationNotSupportedException.
TEST(TrimOutputToTargetDimension, VerticalTargetReturnsOnlyTheHeight)
{
	if (!IsGridFileInstalled("EGM08_REDNAP.txt"))
		GTEST_SKIP() << "EGM08_REDNAP.txt not installed in the data directory";

	std::vector<double> const point{ 40.4168, -3.7038, 700.0 };
	auto const untrimmed = CreateTransformationFromEpsgCodes(4937, 5782, false);
	auto const trimmed = CreateTransformationFromEpsgCodes(4937, 5782, true);
	ASSERT_EQ(3, untrimmed->GetMathTransform()->GetTargetDimension());
	ASSERT_EQ(3, trimmed->GetMathTransform()->GetSourceDimension());
	ASSERT_EQ(1, trimmed->GetMathTransform()->GetTargetDimension());

	auto const height = trimmed->GetMathTransform()->Transform(point);
	ASSERT_EQ(1u, height.size());
	EXPECT_EQ(untrimmed->GetMathTransform()->Transform(point)[2], height[0]);
	EXPECT_EQ(untrimmed->GetAccuracy(), trimmed->GetAccuracy());
	EXPECT_THROW(static_cast<void>(trimmed->GetMathTransform()->GetInverse()), OperationNotSupportedException);
}

// ETRS89 geocentric (EPSG 4936) to ETRS89 geographic 2D (EPSG 4258): the trimmed transformation returns latitude and
// longitude, and its inverse inserts an ellipsoidal height of 0 metres before the conversion to geocentric coordinates.
TEST(TrimOutputToTargetDimension, TwoDimensionalTargetReturnsTheFirstTwoCoordinates)
{
	auto const untrimmed = CreateTransformationFromEpsgCodes(4936, 4258, false);
	auto const trimmed = CreateTransformationFromEpsgCodes(4936, 4258, true);
	ASSERT_EQ(3, untrimmed->GetMathTransform()->GetTargetDimension());
	ASSERT_EQ(2, trimmed->GetMathTransform()->GetTargetDimension());

	auto const latitudeLongitude = trimmed->GetMathTransform()->Transform(kGeocentricPoint);
	auto const latitudeLongitudeHeight = untrimmed->GetMathTransform()->Transform(kGeocentricPoint);
	ASSERT_EQ(2u, latitudeLongitude.size());
	EXPECT_EQ(latitudeLongitudeHeight[0], latitudeLongitude[0]);
	EXPECT_EQ(latitudeLongitudeHeight[1], latitudeLongitude[1]);
	EXPECT_NEAR(40.0, latitudeLongitude[0], 1e-6);
	EXPECT_NEAR(-3.0, latitudeLongitude[1], 1e-6);
	EXPECT_EQ(std::optional{ 0.0 }, trimmed->GetAccuracy());

	auto const inverse = trimmed->GetMathTransform()->GetInverse();
	ASSERT_EQ(2, inverse->GetSourceDimension());
	ASSERT_EQ(3, inverse->GetTargetDimension());
	auto const expected = untrimmed->GetMathTransform()->GetInverse()->Transform({ latitudeLongitude[0], latitudeLongitude[1], 0.0 });
	auto const geocentric = inverse->Transform(latitudeLongitude);
	for (std::size_t coordinateIndex = 0; coordinateIndex < 3; ++coordinateIndex)
		EXPECT_EQ(expected[coordinateIndex], geocentric[coordinateIndex]) << coordinateIndex;
}

// ETRS89 geocentric (EPSG 4936) to ETRS89 / UTM zone 30N (EPSG 25830): the trimmed transformation returns easting and
// northing.
TEST(TrimOutputToTargetDimension, ProjectedTargetReturnsEastingAndNorthing)
{
	auto const untrimmed = CreateTransformationFromEpsgCodes(4936, 25830, false)->GetMathTransform()->Transform(kGeocentricPoint);
	auto const trimmed = CreateTransformationFromEpsgCodes(4936, 25830, true)->GetMathTransform()->Transform(kGeocentricPoint);
	ASSERT_EQ(3u, untrimmed.size());
	ASSERT_EQ(2u, trimmed.size());
	EXPECT_EQ(untrimmed[0], trimmed[0]);
	EXPECT_EQ(untrimmed[1], trimmed[1]);
}

// For the transformation from EPSG 4258 to EPSG 25830, setting trimOutputToTargetDimension to true does not change the
// returned coordinates. The default value of trimOutputToTargetDimension is false.
TEST(TrimOutputToTargetDimension, TransformationWithTheDimensionOfTheTargetIsUnchanged)
{
	std::vector<double> const point{ 40.0, -3.0 };
	auto const untrimmed = CreateTransformationFromEpsgCodes(4258, 25830, false)->GetMathTransform()->Transform(point);
	auto const trimmed = CreateTransformationFromEpsgCodes(4258, 25830, true)->GetMathTransform()->Transform(point);
	EXPECT_EQ(untrimmed, trimmed);
	EXPECT_FALSE(CoordinateTransformationOptions{}.trimOutputToTargetDimension);
}
