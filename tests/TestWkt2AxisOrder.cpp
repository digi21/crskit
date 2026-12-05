// A Well-Known Text version 2 (WKT2) AXIS may carry ORDER[n], the position n (from 1) of the axis in the coordinate tuple,
// and the text may list the axes in another order. The parser orders the axes by ORDER and keeps the direction and the unit
// of each axis. These tests do not use the Test5xxx name prefix.

#include "TestBase.h"

#include <string_view>

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;

namespace
{
	constexpr std::string_view kGeographic3DWktPrefix{ R"WKT(GEOGCRS["ETRS89 3D",DATUM["European Terrestrial Reference System 1989",ELLIPSOID["GRS 1980",6378137,298.257222101,LENGTHUNIT["metre",1]]],PRIMEM["Greenwich",0,ANGLEUNIT["degree",0.0174532925199433]],)WKT" };
	constexpr std::string_view kLatitudeAxisWktFormat{ R"WKT(AXIS["geodetic latitude (Lat)",north,ORDER[{}],ANGLEUNIT["degree",0.0174532925199433]])WKT" };
	constexpr std::string_view kLongitudeAxisWktFormat{ R"WKT(AXIS["geodetic longitude (Lon)",east,ORDER[{}],ANGLEUNIT["degree",0.0174532925199433]])WKT" };
	constexpr std::string_view kHeightAxisInUsSurveyFeetWktFormat{ R"WKT(AXIS["ellipsoidal height (h)",up,ORDER[{}],LENGTHUNIT["US survey foot",0.304800609601219]])WKT" };
	constexpr double kMetresPerUsSurveyFoot{ 0.304800609601219 };

	auto FormatAxisWkt(std::string_view axisFormat, int order) -> std::string
	{
		return std::vformat(axisFormat, std::make_format_args(order));
	}

	// Creates a geographic three-dimensional coordinate reference system whose AXIS clauses appear in argument order.
	auto CreateGeographic3DCoordinateSystem(std::string const& firstAxis, std::string const& secondAxis, std::string const& thirdAxis) -> std::shared_ptr<CoordinateSystem>
	{
		return GetCoordinateSystemFactory()->CreateFromWkt(std::format("{}CS[ellipsoidal,3],{},{},{}]", kGeographic3DWktPrefix, firstAxis, secondAxis, thirdAxis));
	}

	auto ExpectAxisOrientationAndUnitConversionFactor(CoordinateSystem const& coordinateSystem, int axisIndex, AxisOrientationEnum orientation, double unitFactor) -> void
	{
		EXPECT_EQ(orientation, coordinateSystem.GetAxis(axisIndex).GetOrientation()) << axisIndex;
		std::visit([&](auto const& unit)
		{
			using Unit = std::decay_t<decltype(unit)>;
			if constexpr (std::is_same_v<Unit, LinearUnit>)
				EXPECT_DOUBLE_EQ(unitFactor, unit.GetMetersPerUnit()) << axisIndex;
			else
				EXPECT_DOUBLE_EQ(unitFactor, unit.GetRadiansPerUnit()) << axisIndex;
		}, coordinateSystem.GetUnits(axisIndex));
	}

	constexpr double kRadiansPerDegree{ 0.0174532925199433 };
}

// The height written first with ORDER[3]: the axes are latitude, longitude and height, the height in US survey feet.
TEST(Wkt2AxisOrder, HeightWrittenFirstWithOrder3IsTheThirdAxis)
{
	auto const geographic = CreateGeographic3DCoordinateSystem(FormatAxisWkt(kHeightAxisInUsSurveyFeetWktFormat, 3), FormatAxisWkt(kLatitudeAxisWktFormat, 1), FormatAxisWkt(kLongitudeAxisWktFormat, 2));
	ASSERT_EQ(3, geographic->GetDimension());
	ExpectAxisOrientationAndUnitConversionFactor(*geographic, 0, AxisOrientationEnum::North, kRadiansPerDegree);
	ExpectAxisOrientationAndUnitConversionFactor(*geographic, 1, AxisOrientationEnum::East, kRadiansPerDegree);
	ExpectAxisOrientationAndUnitConversionFactor(*geographic, 2, AxisOrientationEnum::Up, kMetresPerUsSurveyFoot);

	// Transforming to a coordinate system with latitude, longitude and height axes converts the height from US survey feet to metres.
	auto const geographicWithHeightInMetres = GetCoordinateSystemFactory()->CreateFromWkt(std::format("{}CS[ellipsoidal,3],{},{},{}]", kGeographic3DWktPrefix, FormatAxisWkt(kLatitudeAxisWktFormat, 1), FormatAxisWkt(kLongitudeAxisWktFormat, 2),
		R"WKT(AXIS["ellipsoidal height (h)",up,ORDER[3],LENGTHUNIT["metre",1]])WKT"));
	auto const transformedCoordinates = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(geographic, geographicWithHeightInMetres)->GetMathTransform()->Transform({ 40.0, -3.0, 100.0 });
	EXPECT_NEAR(40.0, transformedCoordinates[0], 1e-12);
	EXPECT_NEAR(-3.0, transformedCoordinates[1], 1e-12);
	EXPECT_NEAR(100.0 * kMetresPerUsSurveyFoot, transformedCoordinates[2], 1e-9);
}

// The height written first with ORDER[1]: the axes are height, latitude and longitude, each with its own unit. Creating a
// transformation from a geographic coordinate reference system whose third axis is longitude throws UnsupportedFormatException.
TEST(Wkt2AxisOrder, HeightWithOrder1IsTheFirstAxis)
{
	auto const geographic = CreateGeographic3DCoordinateSystem(FormatAxisWkt(kHeightAxisInUsSurveyFeetWktFormat, 1), FormatAxisWkt(kLatitudeAxisWktFormat, 2), FormatAxisWkt(kLongitudeAxisWktFormat, 3));
	ASSERT_EQ(3, geographic->GetDimension());
	ExpectAxisOrientationAndUnitConversionFactor(*geographic, 0, AxisOrientationEnum::Up, kMetresPerUsSurveyFoot);
	ExpectAxisOrientationAndUnitConversionFactor(*geographic, 1, AxisOrientationEnum::North, kRadiansPerDegree);
	ExpectAxisOrientationAndUnitConversionFactor(*geographic, 2, AxisOrientationEnum::East, kRadiansPerDegree);

	auto const geographicWithLatitudeLongitudeHeightAxes = CreateGeographic3DCoordinateSystem(FormatAxisWkt(kLatitudeAxisWktFormat, 1), FormatAxisWkt(kLongitudeAxisWktFormat, 2), FormatAxisWkt(kHeightAxisInUsSurveyFeetWktFormat, 3));
	EXPECT_THROW(static_cast<void>(GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(geographic, geographicWithLatitudeLongitudeHeightAxes)), UnsupportedFormatException);
}

// Longitude written first with ORDER[2] and latitude with ORDER[1]: the axes are latitude and longitude.
TEST(Wkt2AxisOrder, LongitudeWrittenFirstWithOrder2IsTheSecondAxis)
{
	auto const geographic = GetCoordinateSystemFactory()->CreateFromWkt(std::format("{}CS[ellipsoidal,2],{},{}]", kGeographic3DWktPrefix, FormatAxisWkt(kLongitudeAxisWktFormat, 2), FormatAxisWkt(kLatitudeAxisWktFormat, 1)));
	ASSERT_EQ(2, geographic->GetDimension());
	ExpectAxisOrientationAndUnitConversionFactor(*geographic, 0, AxisOrientationEnum::North, kRadiansPerDegree);
	ExpectAxisOrientationAndUnitConversionFactor(*geographic, 1, AxisOrientationEnum::East, kRadiansPerDegree);
}

// ETRS89 / UTM zone 30N (EPSG 25830) written in WKT2 with the northing AXIS first and ORDER[2]: the axes are easting and
// northing. Transforming (40.4, -3.7) from ETRS89 (EPSG 4258) with the parsed CRS gives the easting and northing that the
// definition of EPSG 25830 from the authority factory gives.
TEST(Wkt2AxisOrder, ProjectedNorthingWrittenFirstWithOrder2IsTheSecondAxis)
{
	auto const projectedFromAuthorityFactory = GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(25830);
	auto wkt = projectedFromAuthorityFactory->GetWkt(WktVersion::Wkt2_2019);
	auto const coordinateSystemStart = wkt.find("CS[Cartesian");
	ASSERT_NE(std::string::npos, coordinateSystemStart) << wkt;
	auto const eastingStart = wkt.find("AXIS[", coordinateSystemStart);
	ASSERT_NE(std::string::npos, eastingStart) << wkt;
	auto const northingStart = wkt.find("AXIS[", eastingStart + 1);
	ASSERT_NE(std::string::npos, northingStart) << wkt;
	// Each AXIS clause ends at the bracket that balances its opening bracket.
	auto const FindAxisClauseEndIndex = [&wkt](std::size_t axisClauseStartIndexInWkt)
	{
		auto depth = 0;
		for (auto wktCharacterIndex = axisClauseStartIndexInWkt; wktCharacterIndex < wkt.size(); ++wktCharacterIndex)
			if ('[' == wkt[wktCharacterIndex])
				++depth;
			else if (']' == wkt[wktCharacterIndex] && 0 == --depth)
				return wktCharacterIndex + 1;
		return std::string::npos;
	};
	auto const eastingAxisWkt = wkt.substr(eastingStart, FindAxisClauseEndIndex(eastingStart) - eastingStart);
	auto const northingAxisWkt = wkt.substr(northingStart, FindAxisClauseEndIndex(northingStart) - northingStart);
	ASSERT_NE(std::string::npos, eastingAxisWkt.find("east,ORDER[1]")) << eastingAxisWkt;
	ASSERT_NE(std::string::npos, northingAxisWkt.find("north,ORDER[2]")) << northingAxisWkt;
	wkt.replace(northingStart, northingAxisWkt.size(), eastingAxisWkt);
	wkt.replace(eastingStart, eastingAxisWkt.size(), northingAxisWkt);

	auto const projected = GetCoordinateSystemFactory()->CreateFromWkt(wkt);
	ASSERT_EQ(AxisOrientationEnum::East, projected->GetAxis(0).GetOrientation()) << wkt;
	ASSERT_EQ(AxisOrientationEnum::North, projected->GetAxis(1).GetOrientation()) << wkt;

	auto const geographic = GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(4258);
	auto const expectedCoordinates = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(geographic, projectedFromAuthorityFactory)->GetMathTransform()->Transform({ 40.4, -3.7 });
	auto const transformedCoordinates = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(geographic, projected)->GetMathTransform()->Transform({ 40.4, -3.7 });
	EXPECT_NEAR(expectedCoordinates[0], transformedCoordinates[0], 1e-6);
	EXPECT_NEAR(expectedCoordinates[1], transformedCoordinates[1], 1e-6);
}
