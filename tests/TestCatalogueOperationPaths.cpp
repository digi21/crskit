// Transformations whose catalogue path is not a single operation between the two coordinate reference systems (CRSs): a geographic CRS without operations of
// its own (the longitude-first variants of RGF93 v1), a geographic CRS whose prime meridian is not Greenwich (the longitude
// rotations of method 9601) and a geocentric CRS paired with a projected CRS. Not part of the Geospatial Integrity of Geoscience Software (GIGS) suite (no "Test5xxx" prefix).

#include "TestBase.h"

#include <format>

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::CoordinateTransformations;

namespace
{
	auto CreateCrs(int code) -> std::shared_ptr<CoordinateSystem>
	{
		return GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(code);
	}

	auto CreateMathTransform(int sourceCode, int targetCode, CoordinateTransformationOptions const& options = {}) -> std::shared_ptr<IMathTransform>
	{
		return GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(CreateCrs(sourceCode), CreateCrs(targetCode), options)->GetMathTransform();
	}

	// Returns transformation options whose selectOperation callback returns operationCode.
	auto CreateOptionsReturningOperationCode(int operationCode) -> CoordinateTransformationOptions
	{
		return { .selectOperation = [operationCode](std::string const&, std::string const&, std::vector<CoordinateOperation> const&) { return operationCode; } };
	}

	constexpr double kGradsPerDegree{ 400.0 / 360.0 };
}

// European Petroleum Survey Group (EPSG) 7084 and 7042 (ETRS89-FRA [RGF93 v1] with longitude first, 2D and 3D) have no operations; their transformations use
// the operations of EPSG 4171, the geographic 2D CRS of their datum, and keep the longitude-first axes.
TEST(CatalogueOperationPaths, LongitudeFirstRgf93UsesTheOperationsOfItsDatum)
{
	auto const expected = CreateMathTransform(4171, 4326)->Transform({ 48.85, 2.35 });

	auto const fromLongitudeFirst2D = CreateMathTransform(7084, 4326)->Transform({ 2.35, 48.85 });
	EXPECT_NEAR(expected[0], fromLongitudeFirst2D[0], 1e-12);
	EXPECT_NEAR(expected[1], fromLongitudeFirst2D[1], 1e-12);

	auto const toWgs84Geographic3D = CreateMathTransform(7084, 4979)->Transform({ 2.35, 48.85 });
	EXPECT_NEAR(expected[0], toWgs84Geographic3D[0], 1e-12);
	EXPECT_NEAR(expected[1], toWgs84Geographic3D[1], 1e-12);

	// The transformation from EPSG 7042 to EPSG 4326 accepts longitude and latitude without ellipsoidal height; the transformation
	// from EPSG 4937 to EPSG 4326 also accepts two coordinates.
	auto const fromLongitudeFirst3D = CreateMathTransform(7042, 4326)->Transform({ 2.35, 48.85 });
	EXPECT_NEAR(expected[0], fromLongitudeFirst3D[0], 1e-12);
	EXPECT_NEAR(expected[1], fromLongitudeFirst3D[1], 1e-12);

	auto const expected3D = CreateMathTransform(4965, 4979)->Transform({ 48.85, 2.35, 100.0 });
	auto const longitudeFirst3D = CreateMathTransform(7042, 4979)->Transform({ 2.35, 48.85, 100.0 });
	ASSERT_EQ(3u, longitudeFirst3D.size());
	EXPECT_NEAR(expected3D[0], longitudeFirst3D[0], 1e-12);
	EXPECT_NEAR(expected3D[1], longitudeFirst3D[1], 1e-12);
	EXPECT_NEAR(expected3D[2], longitudeFirst3D[2], 1e-9);
}

// Nouvelle Triangulation Francaise (NTF), with the Paris prime meridian, (EPSG 4807, latitude and longitude in grads from the
// Paris meridian) to World Geodetic System 1984 (WGS 84) goes through the longitude
// rotation 1763 to NTF (EPSG 4275, degrees from Greenwich) and the datum shift from NTF to WGS 84. The Paris meridian is
// 2.5969213 grads east of Greenwich.
TEST(CatalogueOperationPaths, NtfParisToWgs84GoesThroughTheLongitudeRotationToNtf)
{
	constexpr double latitudeGrads{ 54.27 };
	constexpr double longitudeGrads{ 0.5 };
	auto const parisToWgs84 = CreateMathTransform(4807, 4326);
	auto const fromParis = parisToWgs84->Transform({ latitudeGrads, longitudeGrads });
	auto const fromGreenwich = CreateMathTransform(4275, 4326)->Transform({ latitudeGrads / kGradsPerDegree, (longitudeGrads + 2.5969213) / kGradsPerDegree });
	EXPECT_NEAR(fromGreenwich[0], fromParis[0], 1e-9);
	EXPECT_NEAR(fromGreenwich[1], fromParis[1], 1e-9);

	auto const backToParis = parisToWgs84->GetInverse()->Transform(fromParis);
	EXPECT_NEAR(latitudeGrads, backToParis[0], 1e-7);
	EXPECT_NEAR(longitudeGrads, backToParis[1], 1e-7);
}

// The datum shifts from CH1903 (EPSG 4149), Batavia (4211) and Bogota 1975 (4218) to WGS 84 have several candidates, so the
// transformations from their non-Greenwich variants CH1903 (Bern) (4801), Batavia (Jakarta) (4813) and Bogota 1975 (Bogota)
// (4802) throw MultipleTransformationsFoundException without selectOperation and use the selected datum shift with it.
TEST(CatalogueOperationPaths, NonGreenwichGeographicToWgs84UsesTheSelectedDatumShift)
{
	struct Case { int nonGreenwichCrsCode; int greenwichCrsCode; double primeMeridianDegrees; double latitude; double longitudeFromPrimeMeridian; };
	Case const cases[]{
		{ 4801, 4149, 7.0 + 26.0 / 60.0 + 22.5 / 3600.0, 46.95, 0.3 },
		{ 4813, 4211, 106.0 + 48.0 / 60.0 + 27.79 / 3600.0, -6.2, 0.1 },
		{ 4802, 4218, -(74.0 + 4.0 / 60.0 + 51.3 / 3600.0), 4.6, 0.2 },
	};
	for (auto const& c : cases)
	{
		EXPECT_THROW(static_cast<void>(CreateMathTransform(c.nonGreenwichCrsCode, 4326)), MultipleTransformationsFoundException) << c.nonGreenwichCrsCode;

		int firstCandidateOperationCode{};
		CoordinateTransformationOptions const selectFirstOperationOptions{ .selectOperation = [&firstCandidateOperationCode](std::string const&, std::string const&, std::vector<CoordinateOperation> const& candidates)
		{
			firstCandidateOperationCode = candidates.front().Code;
			return firstCandidateOperationCode;
		} };
		auto const fromNonGreenwich = CreateMathTransform(c.nonGreenwichCrsCode, 4326, selectFirstOperationOptions)->Transform({ c.latitude, c.longitudeFromPrimeMeridian });
		auto const fromGreenwich = CreateMathTransform(c.greenwichCrsCode, 4326, CreateOptionsReturningOperationCode(firstCandidateOperationCode))->Transform({ c.latitude, c.longitudeFromPrimeMeridian + c.primeMeridianDegrees });
		EXPECT_NEAR(fromGreenwich[0], fromNonGreenwich[0], 1e-6) << c.nonGreenwichCrsCode;
		EXPECT_NEAR(fromGreenwich[1], fromNonGreenwich[1], 1e-6) << c.nonGreenwichCrsCode;
	}
}

// WGS 84 geocentric (EPSG 4978) to NTF (Paris) shifts the datum through NTF and returns latitude, longitude from Paris in
// grads and the ellipsoidal height.
TEST(CatalogueOperationPaths, GeocentricToNtfParis)
{
	auto const geocentric = CreateMathTransform(4326, 4978)->Transform({ 48.85, 2.35, 100.0 });
	ASSERT_EQ(3u, geocentric.size());

	auto const toParis = CreateMathTransform(4978, 4807)->Transform(geocentric);
	auto const toGreenwich = CreateMathTransform(4978, 4275)->Transform(geocentric);
	ASSERT_EQ(3u, toParis.size());
	EXPECT_NEAR(toGreenwich[0] * kGradsPerDegree, toParis[0], 1e-9);
	EXPECT_NEAR(toGreenwich[1] * kGradsPerDegree - 2.5969213, toParis[1], 1e-9);
	EXPECT_NEAR(toGreenwich[2], toParis[2], 1e-6);
}

// Between WGS 84 geocentric (EPSG 4978) and European Terrestrial Reference System 1989 (ETRS89), projected using Universal
// Transverse Mercator (UTM) zone 30N (EPSG 25830), the transformation goes through ETRS89 (EPSG 4258). The forward
// transformation returns easting, northing and ellipsoidal height in metres; the inverse transformation accepts these three
// coordinates and returns geocentric X, Y and Z.
TEST(CatalogueOperationPaths, GeocentricToProjectedKeepsTheEllipsoidalHeight)
{
	auto const geocentric = CreateMathTransform(4326, 4978)->Transform({ 40.4, -3.7, 650.0 });
	auto const geographic = CreateMathTransform(4978, 4258)->Transform(geocentric);
	auto const expected = CreateMathTransform(4258, 25830)->Transform({ geographic[0], geographic[1] });

	auto const projected = CreateMathTransform(4978, 25830)->Transform(geocentric);
	ASSERT_EQ(3u, projected.size());
	EXPECT_NEAR(expected[0], projected[0], 1e-6);
	EXPECT_NEAR(expected[1], projected[1], 1e-6);
	EXPECT_NEAR(geographic[2], projected[2], 1e-6);

	auto const backToGeocentric = CreateMathTransform(25830, 4978)->Transform(projected);
	ASSERT_EQ(3u, backToGeocentric.size());
	for (std::size_t coordinateIndex = 0; coordinateIndex < 3; ++coordinateIndex)
		EXPECT_NEAR(geocentric[coordinateIndex], backToGeocentric[coordinateIndex], 1e-5);

	// NTF (Paris) / Lambert zone II (EPSG 27572) has a base geographic CRS with the Paris meridian.
	auto const lambert = CreateMathTransform(4978, 27572)->Transform(geocentric);
	auto const ntfParis = CreateMathTransform(4978, 4807)->Transform(geocentric);
	auto const expectedLambert = CreateMathTransform(4807, 27572)->Transform({ ntfParis[0], ntfParis[1] });
	ASSERT_EQ(3u, lambert.size());
	EXPECT_NEAR(expectedLambert[0], lambert[0], 1e-6);
	EXPECT_NEAR(expectedLambert[1], lambert[1], 1e-6);
}

// Without any catalogue path between the datums, the transformation throws TransformationNotFoundException naming both datums.
TEST(CatalogueOperationPaths, NoCataloguePathThrowsTransformationNotFoundNamingTheDatums)
{
	try
	{
		static_cast<void>(CreateMathTransform(4230, 4283));
		FAIL() << "expected TransformationNotFoundException";
	}
	catch (MultipleTransformationsFoundException const&)
	{
		FAIL() << "expected TransformationNotFoundException, not MultipleTransformationsFoundException";
	}
	catch (TransformationNotFoundException const& e)
	{
		std::string const message{ e.what() };
		EXPECT_NE(std::string::npos, message.find("European Datum 1950")) << message;
		EXPECT_NE(std::string::npos, message.find("Geocentric Datum of Australia 1994")) << message;
	}
}
