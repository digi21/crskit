// Adversarial edge review of the map projections: GIGS validates interior reference points, but not
// the singular edges (poles, far from the central meridian, antimeridian, wide projected grids).
// These tests sweep each projection well past its comfort zone and assert the maths never returns
// NaN (a true singularity may return +/-inf, which is acceptable) and the iterative inverses never
// hang (guaranteed by their iteration caps). Not part of the GIGS suite (no "Test5xxx" prefix).

#include "TestBase.h"
#include "GigsFactory.h"

#include <format>

using namespace TestCrsKit;
using namespace CrsKit;

namespace
{
	struct ProjectionCase
	{
		char const* name;
		char const* gigsCode; // GIGS projected-CRS code understood by GigsFactory
	};

	// One representative projected CRS per projection method (the codes exercised by Test5101-5113).
	constexpr ProjectionCase kCases[] = {
		{ "TransverseMercator", "62007" },
		{ "TransverseMercatorSouthOrientated", "62017" },
		{ "LambertConformalConic1SP", "62035" },
		{ "LambertConformalConic2SP", "62013" },
		{ "ObliqueStereographic", "62011" },
		{ "ObliqueMercator", "62020" },
		{ "HotineObliqueMercator", "62021" },
		{ "AmericanPolyconic", "62019" },
		{ "CassiniSoldner", "62022" },
		{ "AlbersConicEqualArea", "62016" },
		{ "LambertAzimuthalEqualArea", "62023" },
		{ "Mercator1SP", "62037" },
		{ "Mercator2SP", "62034" },
	};

	[[nodiscard]] auto hasNaN(std::vector<double> const& v) -> bool
	{
		for (auto const value : v)
			if (std::isnan(value))
				return true;
		return false;
	}
}

// Forward well past each projection's intended zone must never yield NaN. The sweep stays inside the
// usable domain (it excludes the genuine singularities: the poles, ~90 deg from the central meridian,
// the antipode) -- those are mathematically undefined and may return +/-inf, which is acceptable.
TEST(ProjectionEdges, ForwardNeverNaN)
{
	Gigs::GigsFactory gigs;
	for (auto const& projection : kCases)
	{
		auto const pcs = gigs.CreateProjectedCoordinateSystem(projection.gigsCode);
		ASSERT_TRUE(pcs) << projection.name;
		auto const [d, i] = BuildDirectInverse(pcs->GetGeographicCoordinateSystem(), pcs);

		std::string failure;
		for (int lat = -85; lat <= 85 && failure.empty(); lat += 1)
			for (int lon = -70; lon <= 70; lon += 2)
				if (hasNaN(d->Transform({ static_cast<double>(lat), static_cast<double>(lon) })))
				{
					failure = std::format("lat={} lon={}", lat, lon);
					break;
				}

		EXPECT_TRUE(failure.empty()) << projection.name << " forward produced NaN at " << failure;
	}
}

// Inverse over a wide projected grid must never yield NaN and must never hang (iteration caps).
TEST(ProjectionEdges, InverseNeverNaNNorHangs)
{
	Gigs::GigsFactory gigs;
	for (auto const& projection : kCases)
	{
		auto const pcs = gigs.CreateProjectedCoordinateSystem(projection.gigsCode);
		ASSERT_TRUE(pcs) << projection.name;
		auto const [d, i] = BuildDirectInverse(pcs->GetGeographicCoordinateSystem(), pcs);

		std::string failure;
		for (double x = -5e6; x <= 5e6 && failure.empty(); x += 5e5)
			for (double y = -5e6; y <= 5e6; y += 5e5)
				if (hasNaN(i->Transform({ x, y })))
				{
					failure = std::format("x={} y={}", x, y);
					break;
				}

		EXPECT_TRUE(failure.empty()) << projection.name << " inverse produced NaN at " << failure;
	}
}

// Note: a projected<->geographic round-trip test was considered to catch atan-vs-atan2 quadrant
// defects, but the GIGS suite (Test5101-5113) already round-trips every projection at many reference
// points on both sides of the central meridian and in both hemispheres -- a quadrant defect would
// flip the longitude by ~180deg and fail there. No such defect exists, so atan was left as-is. A
// generic round-trip here would also have to honour each CRS's per-axis order (Lat/Long vs Long/Lat,
// E/N vs N/E), which GIGS already covers; it is intentionally not duplicated.

namespace
{
	struct SingularPoleCase
	{
		int geographicCode;
		int projectedCode;
		double latitudeInGeographicCrsUnits;
		double longitudeInGeographicCrsUnits;
		bool isFirstProjectedCoordinateExpectedToBeFinite;   // Mercator keeps a finite easting at a pole
	};

	auto TransformGeographicToProjectedCoordinates(int geographicCode, int projectedCode, double latitudeInGeographicCrsUnits, double longitudeInGeographicCrsUnits) -> std::vector<double>
	{
		auto const factory = GetCoordinateSystemAuthorityFactory();
		return GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(factory->CreateCoordinateSystem(geographicCode), factory->CreateCoordinateSystem(projectedCode))
			->GetMathTransform()->Transform({ latitudeInGeographicCrsUnits, longitudeInGeographicCrsUnits });
	}
}

// A conformal projection maps a pole to infinity: the pole opposite to the pole of a polar stereographic projection (variants
// A, B and C), either pole for Mercator, and the pole on the opposite side of the cone apex for Lambert Conic Conformal. A
// latitude less than 2e-6 radians (about 0.4 arc-seconds) from that pole gives infinite coordinates. Each source geographic
// coordinate reference system used by these test cases declares latitude as its first axis.
TEST(ProjectionEdges, SingularPoleGivesInfiniteCoordinates)
{
	SingularPoleCase const cases[]{
		{ 4326, 3995, -89.99999, 0.0, false },   // WGS 84 / Arctic Polar Stereographic (variant B)
		{ 4326, 3995, -90.0, 0.0, false },
		{ 4326, 3031, 89.99999, 0.0, false },    // WGS 84 / Antarctic Polar Stereographic (variant B)
		{ 4326, 32661, -90.0, 0.0, false },      // WGS 84 / UPS North (N,E) (variant A)
		{ 4326, 32761, 90.0, 0.0, false },       // WGS 84 / UPS South (N,E) (variant A)
		{ 4636, 2985, 90.0, 140.0, false },      // Petrels 1972 / Terre Adelie Polar Stereographic (variant C)
		{ 4326, 3395, 90.0, 0.0, true },         // WGS 84 / World Mercator (variant A)
		{ 4326, 3395, -89.99999, 0.0, true },
		{ 4326, 3857, 90.0, 0.0, true },         // WGS 84 / Pseudo-Mercator
		{ 4171, 2154, -90.0, 3.0, false },       // RGF93 v1 / Lambert-93 (2SP)
		{ 4807, 27572, -100.0, 0.0, false },     // NTF (Paris) / Lambert zone II (1SP); NTF (Paris) is in grads
		{ 4313, 31370, -90.0, 4.0, false },      // BD72 / Belgian Lambert 72 (2SP Belgium)
	};
	for (auto const& singularPoleCase : cases)
	{
		auto const projected = TransformGeographicToProjectedCoordinates(singularPoleCase.geographicCode, singularPoleCase.projectedCode,
			singularPoleCase.latitudeInGeographicCrsUnits, singularPoleCase.longitudeInGeographicCrsUnits);
		auto const label = std::format("EPSG:{} to EPSG:{} at latitude {}, longitude {} (source geographic coordinate reference system angular units)",
			singularPoleCase.geographicCode, singularPoleCase.projectedCode, singularPoleCase.latitudeInGeographicCrsUnits, singularPoleCase.longitudeInGeographicCrsUnits);
		EXPECT_EQ(singularPoleCase.isFirstProjectedCoordinateExpectedToBeFinite, std::isfinite(projected[0])) << label;
		EXPECT_TRUE(std::isinf(projected[1])) << label;
	}
}

// At 0.001 degrees (1.7e-5 radians) from the singular pole, outside the 2e-6 radians that give infinite coordinates, the
// coordinates are finite and the reverse conversion returns the latitude.
TEST(ProjectionEdges, NearSingularPoleGivesFiniteCoordinatesThatRoundTrip)
{
	auto const factory = GetCoordinateSystemAuthorityFactory();
	auto const forward = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(factory->CreateCoordinateSystem(4326), factory->CreateCoordinateSystem(3995))->GetMathTransform();
	auto const projected = forward->Transform({ -89.999, 30.0 });
	ASSERT_TRUE(std::isfinite(projected[0]));
	ASSERT_TRUE(std::isfinite(projected[1]));
	auto const geographic = forward->GetInverse()->Transform(projected);
	EXPECT_NEAR(-89.999, geographic[0], 1e-9);
	EXPECT_NEAR(30.0, geographic[1], 1e-6);
}

// A latitude beyond a pole by more than 1e-12 radians makes the forward conversion of a map projection throw
// CoordinateOutsideDomainException; when the finite latitude exceeds the nearest pole by at most 1e-12 radians, the forward conversion
// clamps the latitude to that pole.
TEST(ProjectionEdges, LatitudeBeyondPoleToleranceThrowsCoordinateOutsideDomainException)
{
	for (auto const& [geographicCode, projectedCode] : { std::pair{ 4326, 3995 }, std::pair{ 4258, 25830 }, std::pair{ 4326, 3395 } })
	{
		EXPECT_THROW(static_cast<void>(TransformGeographicToProjectedCoordinates(geographicCode, projectedCode, 95.0, 0.0)), CoordinateOutsideDomainException) << projectedCode;
		EXPECT_THROW(static_cast<void>(TransformGeographicToProjectedCoordinates(geographicCode, projectedCode, -90.5, 0.0)), CoordinateOutsideDomainException) << projectedCode;
	}

	auto const atPole = TransformGeographicToProjectedCoordinates(4326, 3995, 90.0, 0.0);
	auto const justBeyondPole = TransformGeographicToProjectedCoordinates(4326, 3995, 90.0 + 1e-11, 0.0);
	EXPECT_NEAR(atPole[0], justBeyondPole[0], 1e-6);
	EXPECT_NEAR(atPole[1], justBeyondPole[1], 1e-6);
}
