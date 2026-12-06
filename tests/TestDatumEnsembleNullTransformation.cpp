// When the European Petroleum Survey Group (EPSG) catalogue has no coordinate operation between two datums that both belong
// to the datum ensemble of the European Terrestrial Reference System 1989 (ETRS89, EPSG 6258) or both to that of the World
// Geodetic System 1984 (WGS 84, EPSG 6326), the transformation does not shift the coordinates. For any other pair of datums
// without a catalogue operation, CreateFromCoordinateSystems throws TransformationNotFoundException. Not part of the
// Geospatial Integrity of Geoscience Software (GIGS) suite (no "Test5xxx" prefix).

#include "TestBase.h"

#include <string>

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::CoordinateTransformations;

namespace
{
	auto CreateCrs(int code) -> std::shared_ptr<CoordinateSystem>
	{
		return GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(code);
	}

	auto CreateTransformation(int sourceCode, int targetCode) -> std::shared_ptr<ICoordinateTransformation>
	{
		return GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(CreateCrs(sourceCode), CreateCrs(targetCode));
	}

	// Latitude and longitude in degrees and ellipsoidal height in metres, in Madrid.
	std::vector<double> const kMadridPoint{ 40.4168, -3.7038, 650.0 };

	auto ExpectSameCoordinates(std::vector<double> const& expected, std::vector<double> const& actual, double tolerance) -> void
	{
		ASSERT_EQ(expected.size(), actual.size());
		for (std::size_t coordinateIndex = 0; coordinateIndex < expected.size(); ++coordinateIndex)
			EXPECT_NEAR(expected[coordinateIndex], actual[coordinateIndex], tolerance) << "coordinate " << coordinateIndex;
	}
}

// ETRS89-ESP [REGENTE] geographic 3D (EPSG 11130) to ETRS89 geocentric (EPSG 4936): the catalogue has no operation between the
// datum ETRS89-ESP [REGENTE] (EPSG 1441) and the ETRS89 datum ensemble (EPSG 6258), so the result equals the conversion of
// the same coordinates from ETRS89 geographic 3D (EPSG 4937).
TEST(DatumEnsembleNullTransformation, RegenteToEtrs89GeocentricDoesNotShiftTheCoordinates)
{
	auto const expected = CreateTransformation(4937, 4936)->GetMathTransform()->Transform(kMadridPoint);
	ExpectSameCoordinates(expected, CreateTransformation(11130, 4936)->GetMathTransform()->Transform(kMadridPoint), 1e-6);
}

// ETRS89-ESP [ERGNSS] geocentric (EPSG 11126) to ETRS89 geocentric (EPSG 4936) and back return the same coordinates.
TEST(DatumEnsembleNullTransformation, ErgnssGeocentricToEtrs89GeocentricIsTheIdentity)
{
	std::vector<double> const geocentricPoint{ 4849202.0, -313949.0, 4114484.0 };
	auto const transformation = CreateTransformation(11126, 4936)->GetMathTransform();
	ExpectSameCoordinates(geocentricPoint, transformation->Transform(geocentricPoint), 1e-9);
	ExpectSameCoordinates(geocentricPoint, transformation->GetInverse()->Transform(geocentricPoint), 1e-9);
}

// ETRS89-ESP [REGENTE] geographic 2D (EPSG 11134) to ETRS89-MDA [MOLDREF99] geographic 2D (EPSG 4023): two national
// realizations of ETRS89 without an operation between them. The name of the transformation names both datums and the
// ensemble, and its remarks state the accuracy of the ETRS89 ensemble in the catalogue, 0.1 metres.
TEST(DatumEnsembleNullTransformation, TwoNationalRealizationsOfEtrs89UseTheNullTransformation)
{
	auto const transformation = CreateTransformation(11134, 4023);
	ExpectSameCoordinates({ 40.4168, -3.7038 }, transformation->GetMathTransform()->Transform({ 40.4168, -3.7038 }), 1e-12);
	EXPECT_NE(std::string::npos, transformation->GetName().find("ETRS89-ESP [REGENTE]")) << transformation->GetName();
	EXPECT_NE(std::string::npos, transformation->GetName().find("European Terrestrial Reference System 1989 ensemble")) << transformation->GetName();
	EXPECT_NE(std::string::npos, transformation->GetRemarks().find("0.1 m")) << transformation->GetRemarks();
	EXPECT_EQ("", transformation->GetAuthorityCode());
}

// WGS 84 (G1762) geographic 3D (EPSG 7665) to WGS 84 geographic 3D (EPSG 4979) keeps latitude, longitude and height, and the
// remarks state the accuracy of the WGS 84 ensemble in the catalogue, 2 metres.
TEST(DatumEnsembleNullTransformation, Wgs84RealizationToWgs84UsesTheNullTransformation)
{
	auto const transformation = CreateTransformation(7665, 4979);
	ExpectSameCoordinates(kMadridPoint, transformation->GetMathTransform()->Transform(kMadridPoint), 1e-12);
	EXPECT_NE(std::string::npos, transformation->GetRemarks().find("2 m")) << transformation->GetRemarks();
}

// NAD83(PA11) (EPSG 6322) and NAD83(2011) (EPSG 6318) are realizations of the North American Datum 1983, which is not a datum
// ensemble in the catalogue, and the catalogue has no operation between them, so CreateFromCoordinateSystems throws.
TEST(DatumEnsembleNullTransformation, Nad83RealizationsWithoutOperationThrowTransformationNotFoundException)
{
	EXPECT_THROW(static_cast<void>(CreateTransformation(6322, 6318)), TransformationNotFoundException);
}

// ETRS89-ESP [REGENTE] (EPSG 11130) and WGS 84 (G1762) (EPSG 7665) belong to different datum ensembles; without an operation
// between them, CreateFromCoordinateSystems throws.
TEST(DatumEnsembleNullTransformation, RealizationsOfDifferentDatumEnsemblesThrowTransformationNotFoundException)
{
	EXPECT_THROW(static_cast<void>(CreateTransformation(11130, 7665)), TransformationNotFoundException);
}
