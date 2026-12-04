// Axes and units of a compound coordinate reference system (CRS) whose head has 1, 2 or 3 axes. GetAxis(i) of the compound
// returns axis i of the head when i is less than the head dimension, and axis i minus the head dimension of the tail
// otherwise; GetUnits(i) returns the unit of the same axis. In the compound CRSs built from Well-Known Text (WKT), the
// vertical component uses US survey feet, so the unit of an axis shows whether it comes from the head or from the tail.

#include "TestBase.h"

#include <format>
#include <string>

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;

namespace
{
	constexpr int kEtrs89Utm30NEpsgCode = 25830;
	constexpr int kAlicanteHeightEpsgCode = 5782;
	constexpr double kMetresPerUsSurveyFoot = 0.304800609601219;
	constexpr double kRadiansPerDegree = 0.0174532925199433;

	auto CreateCatalogueCoordinateSystem(int code) { return GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(code); }

	// Vertical CRS whose height axis points up and is in US survey feet.
	auto const kVerticalInUsSurveyFeetWkt1 = std::string{ R"WKT(VERT_CS["Height in feet",VERT_DATUM["Height datum",2005],UNIT["US survey foot",0.304800609601219],AXIS["Gravity-related height",UP]])WKT" };
	auto const kVerticalInUsSurveyFeetWkt2 = std::string{ R"WKT(VERTCRS["Height in feet",VDATUM["Height datum"],CS[vertical,1],AXIS["gravity-related height (H)",up,LENGTHUNIT["US survey foot",0.304800609601219]]])WKT" };

	// World Geodetic System 1984 (WGS 84) 3D with latitude and longitude in degrees and the ellipsoidal height in metres.
	auto const kGeographic3DWkt2 = std::string{ R"WKT(GEOGCRS["WGS 84 3D",DATUM["World Geodetic System 1984",ELLIPSOID["WGS 84",6378137,298.257223563,LENGTHUNIT["metre",1]]],PRIMEM["Greenwich",0,ANGLEUNIT["degree",0.0174532925199433]],CS[ellipsoidal,3],AXIS["geodetic latitude (Lat)",north,ANGLEUNIT["degree",0.0174532925199433]],AXIS["geodetic longitude (Lon)",east,ANGLEUNIT["degree",0.0174532925199433]],AXIS["ellipsoidal height (h)",up,LENGTHUNIT["metre",1]]])WKT" };
	auto const kGeographic3DWkt1 = std::string{ R"WKT(GEOGCS["WGS 84 3D",DATUM["World Geodetic System 1984",SPHEROID["WGS 84",6378137,298.257223563]],PRIMEM["Greenwich",0],UNIT["degree",0.0174532925199433],AXIS["Latitude",NORTH],AXIS["Longitude",EAST],AXIS["Ellipsoidal height",UP]])WKT" };

	auto CreateCompoundCoordinateSystemFromWkt(std::string const& wkt) -> std::shared_ptr<CoordinateSystem> { return GetCoordinateSystemFactory()->CreateFromWkt(wkt); }

	auto GetMetresPerUnit(std::shared_ptr<CoordinateSystem> const& coordinateSystem, int coordinateSystemAxisIndex) -> double
	{
		return std::get<LinearUnit>(coordinateSystem->GetUnits(coordinateSystemAxisIndex)).GetMetersPerUnit();
	}

	auto GetRadiansPerUnit(std::shared_ptr<CoordinateSystem> const& coordinateSystem, int coordinateSystemAxisIndex) -> double
	{
		return std::get<AngularUnit>(coordinateSystem->GetUnits(coordinateSystemAxisIndex)).GetRadiansPerUnit();
	}

	// Checks the orientation of axis compoundAxisIndex of the compound and the metres per unit of its linear unit.
	void ExpectLengthAxis(std::shared_ptr<CoordinateSystem> const& compound, int compoundAxisIndex, AxisOrientationEnum orientation, double metresPerUnit)
	{
		EXPECT_EQ(orientation, compound->GetAxis(compoundAxisIndex).GetOrientation()) << "axis " << compoundAxisIndex;
		EXPECT_NEAR(metresPerUnit, GetMetresPerUnit(compound, compoundAxisIndex), 1e-12) << "axis " << compoundAxisIndex;
	}

	// Checks the orientation of axis compoundAxisIndex of the compound and that its angular unit is the degree.
	void ExpectDegreesAxis(std::shared_ptr<CoordinateSystem> const& compound, int compoundAxisIndex, AxisOrientationEnum orientation)
	{
		EXPECT_EQ(orientation, compound->GetAxis(compoundAxisIndex).GetOrientation()) << "axis " << compoundAxisIndex;
		EXPECT_NEAR(kRadiansPerDegree, GetRadiansPerUnit(compound, compoundAxisIndex), 1e-15) << "axis " << compoundAxisIndex;
	}
}

// Projected EPSG:25830 (east, north, metres) followed by the vertical EPSG:5782 (up, metres), both from the catalogue.
TEST(CompoundAxes, HeadWithTwoAxesFromTheCatalogue)
{
	auto const compound = GetCoordinateSystemAuthorityFactory()->CreateCompoundCoordinateSystem(kEtrs89Utm30NEpsgCode, kAlicanteHeightEpsgCode);
	ASSERT_NE(nullptr, compound);

	ASSERT_EQ(3, compound->GetDimension());
	ExpectLengthAxis(compound, 0, AxisOrientationEnum::East, 1.0);
	ExpectLengthAxis(compound, 1, AxisOrientationEnum::North, 1.0);
	ExpectLengthAxis(compound, 2, AxisOrientationEnum::Up, 1.0);
}

// Projected EPSG:25830 followed by a vertical CRS in US survey feet, from WKT version 1 and version 2: axis 2 is the vertical axis.
TEST(CompoundAxes, HeadWithTwoAxesFromWkt)
{
	auto const projectedWkt1 = CreateCatalogueCoordinateSystem(kEtrs89Utm30NEpsgCode)->GetWkt(WktVersion::Wkt1);
	auto const projectedWkt2 = CreateCatalogueCoordinateSystem(kEtrs89Utm30NEpsgCode)->GetWkt(WktVersion::Wkt2_2019);

	for (auto const& wkt : {
		std::format(R"WKT(COMPD_CS["Projected + feet",{},{}])WKT", projectedWkt1, kVerticalInUsSurveyFeetWkt1),
		std::format(R"WKT(COMPOUNDCRS["Projected + feet",{},{}])WKT", projectedWkt2, kVerticalInUsSurveyFeetWkt2) })
	{
		SCOPED_TRACE(wkt);
		auto const compound = CreateCompoundCoordinateSystemFromWkt(wkt);
		ASSERT_NE(nullptr, std::dynamic_pointer_cast<CompoundCoordinateSystem>(compound));

		ASSERT_EQ(3, compound->GetDimension());
		ExpectLengthAxis(compound, 0, AxisOrientationEnum::East, 1.0);
		ExpectLengthAxis(compound, 1, AxisOrientationEnum::North, 1.0);
		ExpectLengthAxis(compound, 2, AxisOrientationEnum::Up, kMetresPerUsSurveyFoot);
	}
}

// Geographic 3D (latitude, longitude, ellipsoidal height in metres) followed by a vertical CRS in US survey feet, from WKT1
// and from WKT2: axes 0 to 2 are the head's and axis 3 is the vertical axis.
TEST(CompoundAxes, HeadWithThreeAxesFromWkt)
{
	for (auto const& wkt : {
		std::format(R"WKT(COMPD_CS["Geographic 3D + feet",{},{}])WKT", kGeographic3DWkt1, kVerticalInUsSurveyFeetWkt1),
		std::format(R"WKT(COMPOUNDCRS["Geographic 3D + feet",{},{}])WKT", kGeographic3DWkt2, kVerticalInUsSurveyFeetWkt2) })
	{
		SCOPED_TRACE(wkt);
		auto const compound = CreateCompoundCoordinateSystemFromWkt(wkt);
		ASSERT_NE(nullptr, std::dynamic_pointer_cast<CompoundCoordinateSystem>(compound));

		ASSERT_EQ(4, compound->GetDimension());
		ExpectDegreesAxis(compound, 0, AxisOrientationEnum::North);
		ExpectDegreesAxis(compound, 1, AxisOrientationEnum::East);
		ExpectLengthAxis(compound, 2, AxisOrientationEnum::Up, 1.0);
		ExpectLengthAxis(compound, 3, AxisOrientationEnum::Up, kMetresPerUsSurveyFoot);
		EXPECT_NE(compound->GetAxis(2).GetName(), compound->GetAxis(3).GetName());
	}
}

// Vertical CRS in US survey feet followed by projected EPSG:25830, from WKT1 and from WKT2: axis 0 is the vertical axis and
// axes 1 and 2 are the east and north axes of the projected CRS, in metres.
TEST(CompoundAxes, HeadWithOneAxisFromWkt)
{
	auto const projectedWkt1 = CreateCatalogueCoordinateSystem(kEtrs89Utm30NEpsgCode)->GetWkt(WktVersion::Wkt1);
	auto const projectedWkt2 = CreateCatalogueCoordinateSystem(kEtrs89Utm30NEpsgCode)->GetWkt(WktVersion::Wkt2_2019);

	for (auto const& wkt : {
		std::format(R"WKT(COMPD_CS["Feet + projected",{},{}])WKT", kVerticalInUsSurveyFeetWkt1, projectedWkt1),
		std::format(R"WKT(COMPOUNDCRS["Feet + projected",{},{}])WKT", kVerticalInUsSurveyFeetWkt2, projectedWkt2) })
	{
		SCOPED_TRACE(wkt);
		auto const compound = CreateCompoundCoordinateSystemFromWkt(wkt);
		ASSERT_NE(nullptr, std::dynamic_pointer_cast<CompoundCoordinateSystem>(compound));

		ASSERT_EQ(3, compound->GetDimension());
		ExpectLengthAxis(compound, 0, AxisOrientationEnum::Up, kMetresPerUsSurveyFoot);
		ExpectLengthAxis(compound, 1, AxisOrientationEnum::East, 1.0);
		ExpectLengthAxis(compound, 2, AxisOrientationEnum::North, 1.0);
	}
}
