// Coordinate reference systems: creation from EPSG and WKT, UTM, projected and geocentric CRSs, information, WKT,
// equivalence and the search of geographic CRSs by ellipsoid.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "TestSupport.h"

using namespace CrsKitCTests;

namespace
{
	auto Wkt(crskit_crs const* crs, int32_t version) -> std::string
	{
		std::size_t required{};
		if (CRSKIT_E_BUFFER_TOO_SMALL != crskit_crs_get_wkt(crs, version, nullptr, 0, &required))
			return {};
		std::string wkt(required, '\0');
		EXPECT_EQ(CRSKIT_OK, crskit_crs_get_wkt(crs, version, wkt.data(), wkt.size(), &required)) << LastErrorMessage();
		wkt.resize(required - 1);
		return wkt;
	}

	auto AreEquivalent(crskit_crs const* a, crskit_crs const* b) -> bool
	{
		int32_t equivalent{ -1 };
		EXPECT_EQ(CRSKIT_OK, crskit_crs_are_equivalent(a, b, &equivalent)) << LastErrorMessage();
		return 1 == equivalent;
	}

	auto FindByEllipsoid(double semiMajorAxis, double eccentricitySquared, double aTolerance, double e2Tolerance) -> std::vector<int32_t>
	{
		std::size_t count{};
		EXPECT_EQ(CRSKIT_OK, crskit_find_geographic_crs_by_ellipsoid(semiMajorAxis, eccentricitySquared, aTolerance, e2Tolerance, nullptr, 0, &count)) << LastErrorMessage();
		std::vector<int32_t> codes(count);
		std::size_t total{};
		EXPECT_EQ(CRSKIT_OK, crskit_find_geographic_crs_by_ellipsoid(semiMajorAxis, eccentricitySquared, aTolerance, e2Tolerance, codes.data(), codes.size(), &total)) << LastErrorMessage();
		EXPECT_EQ(count, total);
		return codes;
	}

	constexpr double kGrs80SemiMajorAxis = 6378137.0;
	constexpr double kGrs80InverseFlattening = 298.257222101;
	const double kGrs80EccentricitySquared = 2.0 / kGrs80InverseFlattening - 1.0 / (kGrs80InverseFlattening * kGrs80InverseFlattening);
}

TEST(CApiCrs, GeographicFromEpsg)
{
	auto const etrs89 = CreateFromEpsg(4258);
	ASSERT_NE(nullptr, etrs89);
	auto const info = CrsInfo(etrs89.get());
	EXPECT_EQ(CRSKIT_CRS_KIND_GEOGRAPHIC_2D, info.kind);
	EXPECT_EQ(2, info.dimension);
	EXPECT_EQ(4258, info.epsg_code);
	EXPECT_EQ(4258, info.geographic_epsg_code);
	EXPECT_EQ(1, info.first_axis_is_latitude);
	EXPECT_EQ(kGrs80SemiMajorAxis, info.semi_major_axis);
	EXPECT_EQ(kGrs80InverseFlattening, info.inverse_flattening);
	EXPECT_DOUBLE_EQ(kGrs80EccentricitySquared, info.eccentricity_squared);
	EXPECT_EQ("ETRS89", CrsName(etrs89.get()));
}

TEST(CApiCrs, ProjectedGeocentricAndGeographic3DFromEpsg)
{
	auto const utm = CreateFromEpsg(23030);
	auto const utmInfo = CrsInfo(utm.get());
	EXPECT_EQ(CRSKIT_CRS_KIND_PROJECTED, utmInfo.kind);
	EXPECT_EQ(23030, utmInfo.epsg_code);
	EXPECT_EQ(4230, utmInfo.geographic_epsg_code);
	EXPECT_EQ(0, utmInfo.first_axis_is_latitude);
	EXPECT_EQ(6378388.0, utmInfo.semi_major_axis);
	EXPECT_EQ(297.0, utmInfo.inverse_flattening);

	auto const geocentric = CreateFromEpsg(4936);
	auto const geocentricInfo = CrsInfo(geocentric.get());
	EXPECT_EQ(CRSKIT_CRS_KIND_GEOCENTRIC, geocentricInfo.kind);
	EXPECT_EQ(3, geocentricInfo.dimension);
	EXPECT_EQ(4258, geocentricInfo.geographic_epsg_code);

	auto const geographic3D = CreateFromEpsg(4937);
	auto const geographic3DInfo = CrsInfo(geographic3D.get());
	EXPECT_EQ(CRSKIT_CRS_KIND_GEOGRAPHIC_3D, geographic3DInfo.kind);
	EXPECT_EQ(3, geographic3DInfo.dimension);
	EXPECT_EQ(4258, geographic3DInfo.geographic_epsg_code);

	auto const vertical = CreateFromEpsg(5782);
	auto const verticalInfo = CrsInfo(vertical.get());
	EXPECT_EQ(CRSKIT_CRS_KIND_VERTICAL, verticalInfo.kind);
	EXPECT_EQ(0, verticalInfo.geographic_epsg_code);
	EXPECT_EQ(0.0, verticalInfo.semi_major_axis);
}

TEST(CApiCrs, UnknownEpsgCodeAndMalformedWkt)
{
	crskit_crs* crs{};
	EXPECT_EQ(CRSKIT_E_AUTHORITY_CODE_NOT_FOUND, crskit_crs_create_from_epsg(999999, &crs));
	EXPECT_EQ(nullptr, crs);
	EXPECT_EQ(CRSKIT_E_WKT_PARSE, crskit_crs_create_from_wkt("GEOGCS[\"x\",DATUM[", &crs)) << LastErrorMessage();
	EXPECT_EQ(nullptr, crs);
	EXPECT_FALSE(LastErrorMessage().empty());
}

TEST(CApiCrs, WktRoundTripIsEquivalent)
{
	auto const utm = CreateFromEpsg(25830);
	for (auto const version : { CRSKIT_WKT1, CRSKIT_WKT1_ESRI, CRSKIT_WKT1_ESRI_WITH_EPSG_CODE, CRSKIT_WKT2_2015, CRSKIT_WKT2_2019 })
	{
		auto const wkt = Wkt(utm.get(), version);
		ASSERT_FALSE(wkt.empty()) << version;
		crskit_crs* parsed{};
		ASSERT_EQ(CRSKIT_OK, crskit_crs_create_from_wkt(wkt.c_str(), &parsed)) << version << ": " << LastErrorMessage();
		Crs const owner{ parsed };
		// ESRI WKT without the EPSG code names the datum D_ETRS_1989, which crskit does not match with the EPSG datum.
		if (CRSKIT_WKT1_ESRI != version)
			EXPECT_TRUE(AreEquivalent(utm.get(), parsed)) << version << ": " << wkt;
	}

	std::size_t required{};
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_get_wkt(utm.get(), 5, nullptr, 0, &required));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_get_wkt(utm.get(), -1, nullptr, 0, &required));

	auto const etrs89 = CreateFromEpsg(4258);
	EXPECT_FALSE(AreEquivalent(utm.get(), etrs89.get()));
}

TEST(CApiCrs, GeographicFromEllipsoid)
{
	auto const crs = CreateGeographicFromEllipsoid("Hayford", 6378388.0, 297.0);
	ASSERT_NE(nullptr, crs);
	auto const info = CrsInfo(crs.get());
	EXPECT_EQ(CRSKIT_CRS_KIND_GEOGRAPHIC_2D, info.kind);
	EXPECT_EQ(0, info.epsg_code);
	EXPECT_EQ(0, info.geographic_epsg_code);
	EXPECT_EQ(1, info.first_axis_is_latitude);
	EXPECT_EQ(6378388.0, info.semi_major_axis);
	EXPECT_EQ(297.0, info.inverse_flattening);
	EXPECT_EQ("Hayford", CrsName(crs.get()));

	auto const sphere = CreateGeographicFromEllipsoid("Sphere", 6371000.0, 0.0);
	EXPECT_EQ(0.0, CrsInfo(sphere.get()).eccentricity_squared);

	crskit_crs* invalid{};
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_geographic_from_ellipsoid("x", -1.0, 297.0, &invalid));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_geographic_from_ellipsoid("x", 6378388.0, 0.5, &invalid));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_geographic_from_ellipsoid("x", std::nan(""), 297.0, &invalid));
	EXPECT_EQ(nullptr, invalid);
}

TEST(CApiCrs, UtmFromCatalogueAndBuilt)
{
	auto const ed50 = CreateFromEpsg(4230);
	crskit_crs* crs{};

	ASSERT_EQ(CRSKIT_OK, crskit_crs_create_utm(ed50.get(), 30, 0, &crs)) << LastErrorMessage();
	Crs const zone30{ crs };
	EXPECT_EQ(23030, CrsInfo(zone30.get()).epsg_code);

	// ED50 has no UTM zone 27N in EPSG: the CRS is built, without code.
	ASSERT_EQ(CRSKIT_OK, crskit_crs_create_utm(ed50.get(), 27, 0, &crs)) << LastErrorMessage();
	Crs const zone27{ crs };
	auto const info27 = CrsInfo(zone27.get());
	EXPECT_EQ(CRSKIT_CRS_KIND_PROJECTED, info27.kind);
	EXPECT_EQ(0, info27.epsg_code);
	EXPECT_EQ(4230, info27.geographic_epsg_code);
	EXPECT_EQ("ED50 / UTM zone 27N", CrsName(zone27.get()));
	// Central meridian of zone 27: -21 degrees.
	double const onCentralMeridian[]{ 40.0, -21.0 };
	double eastingNorthing[2]{};
	ASSERT_EQ(CRSKIT_OK, crskit_projection_forward(zone27.get(), onCentralMeridian, eastingNorthing, 1, nullptr));
	EXPECT_NEAR(500000.0, eastingNorthing[0], 1e-6);

	// Creating UTM zone 30S from the Hayford CRS produces a projected CRS without an EPSG code.
	auto const hayford = CreateGeographicFromEllipsoid("Hayford", 6378388.0, 297.0);
	ASSERT_EQ(CRSKIT_OK, crskit_crs_create_utm(hayford.get(), 30, 1, &crs)) << LastErrorMessage();
	Crs const south{ crs };
	EXPECT_EQ(0, CrsInfo(south.get()).epsg_code);
	EXPECT_EQ("Hayford / UTM zone 30S", CrsName(south.get()));
	double const equator[]{ -1e-9, -3.0 };
	ASSERT_EQ(CRSKIT_OK, crskit_projection_forward(south.get(), equator, eastingNorthing, 1, nullptr));
	EXPECT_NEAR(10000000.0, eastingNorthing[1], 1e-3);

	auto const etrs89 = CreateFromEpsg(4258);
	ASSERT_EQ(CRSKIT_OK, crskit_crs_create_utm(etrs89.get(), 31, 0, &crs)) << LastErrorMessage();
	Crs const etrsZone31{ crs };
	EXPECT_EQ(25831, CrsInfo(etrsZone31.get()).epsg_code);
}

TEST(CApiCrs, UtmRejectsZonesOutsideOneToSixtyAndNonGeographicBases)
{
	auto const ed50 = CreateFromEpsg(4230);
	auto const projected = CreateFromEpsg(23030);
	crskit_crs* crs{};
	for (auto const zone : { 0, 61, -1 })
	{
		EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_utm(ed50.get(), zone, 0, &crs)) << zone;
		EXPECT_NE(std::string::npos, LastErrorMessage().find("zone")) << LastErrorMessage();
	}
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_utm(projected.get(), 30, 0, &crs));
	EXPECT_EQ(nullptr, crs);
}

TEST(CApiCrs, ProjectedFromParameters)
{
	auto const ed50 = CreateFromEpsg(4230);
	crskit_projection_parameters parameters{};
	parameters.method_epsg_code = CRSKIT_METHOD_TRANSVERSE_MERCATOR;
	parameters.central_meridian = -3.0;
	parameters.scale_factor = 0.9996;
	parameters.false_easting = 500000.0;
	auto const built = CreateProjected(ed50.get(), parameters);
	ASSERT_NE(nullptr, built);
	auto const catalogue = CreateFromEpsg(23030);
	EXPECT_TRUE(AreEquivalent(built.get(), catalogue.get()));
	EXPECT_EQ("Test projected CRS", CrsName(built.get()));

	parameters.struct_size = sizeof(parameters);
	crskit_crs* crs{};
	parameters.method_epsg_code = 9999;
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_projected("x", ed50.get(), &parameters, &crs));
	parameters.method_epsg_code = CRSKIT_METHOD_TRANSVERSE_MERCATOR;
	parameters.scale_factor = 0.0;
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_projected("x", ed50.get(), &parameters, &crs));
	parameters.scale_factor = 1.0;
	parameters.false_easting = std::nan("");
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_projected("x", ed50.get(), &parameters, &crs));
	EXPECT_EQ(nullptr, crs);
}

TEST(CApiCrs, GeocentricOfTheDatum)
{
	auto const etrs89 = CreateFromEpsg(25830);
	crskit_crs* crs{};
	ASSERT_EQ(CRSKIT_OK, crskit_crs_create_geocentric(etrs89.get(), &crs)) << LastErrorMessage();
	Crs const etrs89Geocentric{ crs };
	EXPECT_EQ(4936, CrsInfo(etrs89Geocentric.get()).epsg_code);

	auto const ed50 = CreateFromEpsg(4230);
	ASSERT_EQ(CRSKIT_OK, crskit_crs_create_geocentric(ed50.get(), &crs)) << LastErrorMessage();
	Crs const ed50Geocentric{ crs };
	auto const info = CrsInfo(ed50Geocentric.get());
	EXPECT_EQ(CRSKIT_CRS_KIND_GEOCENTRIC, info.kind);
	EXPECT_EQ(0, info.epsg_code);
	EXPECT_EQ(4230, info.geographic_epsg_code);
	EXPECT_EQ(6378388.0, info.semi_major_axis);

	auto const vertical = CreateFromEpsg(5782);
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_geocentric(vertical.get(), &crs));
}

TEST(CApiCrs, FindGeographicCrsByEllipsoid)
{
	auto const grs80 = FindByEllipsoid(kGrs80SemiMajorAxis, kGrs80EccentricitySquared, 1e-3, 1e-12);
	EXPECT_TRUE(std::ranges::is_sorted(grs80));
	EXPECT_NE(grs80.end(), std::ranges::find(grs80, 4258));
	// WGS 84 differs from GRS 1980 by 3.3e-11 in e2.
	EXPECT_EQ(grs80.end(), std::ranges::find(grs80, 4326));

	auto const international1924 = FindByEllipsoid(6378388.0, 2.0 / 297.0 - 1.0 / (297.0 * 297.0), 1e-3, 1e-12);
	EXPECT_NE(international1924.end(), std::ranges::find(international1924, 4230));
	EXPECT_EQ(international1924.end(), std::ranges::find(international1924, 4258));

	auto const wgs84 = FindByEllipsoid(6378137.0, 2.0 / 298.257223563 - 1.0 / (298.257223563 * 298.257223563), 1e-3, 1e-12);
	EXPECT_NE(wgs84.end(), std::ranges::find(wgs84, 4326));

	// A capacity smaller than the total writes only the first codes and reports the total.
	int32_t first[2]{};
	std::size_t total{};
	ASSERT_EQ(CRSKIT_OK, crskit_find_geographic_crs_by_ellipsoid(kGrs80SemiMajorAxis, kGrs80EccentricitySquared, 1e-3, 1e-12, first, 2, &total));
	EXPECT_EQ(grs80.size(), total);
	ASSERT_GE(grs80.size(), 2u);
	EXPECT_EQ(grs80[0], first[0]);
	EXPECT_EQ(grs80[1], first[1]);

	EXPECT_TRUE(FindByEllipsoid(1000.0, 0.0, 1e-3, 1e-12).empty());
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_find_geographic_crs_by_ellipsoid(kGrs80SemiMajorAxis, kGrs80EccentricitySquared, -1.0, 1e-12, nullptr, 0, &total));
}
