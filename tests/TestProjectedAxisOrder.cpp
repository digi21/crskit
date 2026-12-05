// A projected CRS receives and returns its coordinates in the order of its axes, whatever their names: the projection
// formulas give easting and northing, and the transformation swaps easting and northing when the first projected axis points
// north and the second points east. Not part of the Geospatial Integrity of Geoscience Software (GIGS) suite (no "Test5xxx" prefix).

#include "TestBase.h"

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;

namespace
{
	auto Project(int geographicCode, std::shared_ptr<CoordinateSystem> const& projected, double latitude, double longitude) -> std::vector<double>
	{
		return GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(geographicCode), projected)
			->GetMathTransform()->Transform({ latitude, longitude });
	}
}

// EPSG 31467 (DHDN / 3-degree Gauss-Kruger zone 3), 3139 (Vanua Levu 1915 / Vanua Levu Grid), 29701 (Tananarive (Paris) /
// Laborde Grid) and 22175 (POSGAR 98 / Argentina 5) declare the axes X north and Y east: the transformation returns the
// northing first. EPSG 3035 (ETRS89-extended / LAEA Europe) declares Y north and X east and also returns the northing first.
// The same CRSs with east and north axes return the same values in the opposite order.
TEST(ProjectedAxisOrder, NorthFirstAxesReturnTheNorthingFirst)
{
	struct ProjectedAxisOrderCase { int geographicCode; int projectedCode; double latitude; double longitude; };
	ProjectedAxisOrderCase const cases[]{
		{ 4314, 31467, 50.0, 9.0 },
		{ 4748, 3139, -16.5, 179.3 },
		{ 4810, 29701, -18.9 / 0.9, 47.5 / 0.9 - 2.5969213 },
		{ 4190, 22175, -40.0, -60.0 },
		{ 4258, 3035, 50.0, 10.0 },
	};
	for (auto const& axisOrderCase : cases)
	{
		auto const projected = GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(axisOrderCase.projectedCode);
		ASSERT_EQ(AxisOrientationEnum::North, projected->GetAxis(0).GetOrientation()) << axisOrderCase.projectedCode;

		auto const northingFirstCoordinates = Project(axisOrderCase.geographicCode, projected, axisOrderCase.latitude, axisOrderCase.longitude);
		auto const eastingFirstCoordinates = Project(axisOrderCase.geographicCode, GetCoordinateSystemFactory()->ModifyWithAxisEastNorth(projected), axisOrderCase.latitude, axisOrderCase.longitude);
		EXPECT_DOUBLE_EQ(eastingFirstCoordinates[1], northingFirstCoordinates[0]) << axisOrderCase.projectedCode;
		EXPECT_DOUBLE_EQ(eastingFirstCoordinates[0], northingFirstCoordinates[1]) << axisOrderCase.projectedCode;
	}
}

// EPSG 31467 at latitude 50 degrees and longitude 9 degrees: northing about 5 540 000 metres and easting about 3 500 000
// metres (the false easting of zone 3 plus the distance from the central meridian, 9 degrees east).
TEST(ProjectedAxisOrder, GaussKrugerZone3ReturnsNorthingAndEasting)
{
	auto const projected = Project(4314, GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(31467), 50.0, 9.0);
	EXPECT_NEAR(5540000.0, projected[0], 5000.0);
	EXPECT_NEAR(3500000.0, projected[1], 1.0);
}

// EPSG 23700 (HD72 / EOV) declares Y east and X north: the transformation returns the easting first.
TEST(ProjectedAxisOrder, EastFirstAxesNamedYAndXReturnTheEastingFirst)
{
	auto const projected = GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(23700);
	ASSERT_EQ(AxisOrientationEnum::East, projected->GetAxis(0).GetOrientation());
	auto const eastingFirstCoordinates = Project(4237, projected, 47.0, 19.0);
	EXPECT_GT(eastingFirstCoordinates[0], 400000.0);
	EXPECT_LT(eastingFirstCoordinates[1], 400000.0);
}
