// These tests verify that parsing text without a root element or with unsupported explicit AXIS counts throws
// WktParseException. Not part of the GIGS suite (no "Test5xxx" prefix).

#include <string>

#include "TestBase.h"

using namespace CrsKit;

namespace
{
	// Names that are not in the EPSG catalogue: the CRS is built from the text.
	std::string const kGeogcsWktPrefix =
		R"WKT(GEOGCS["Test geographic CRS",DATUM["Test datum",SPHEROID["Test ellipsoid",6378137,298.257223563]],PRIMEM["Greenwich",0],UNIT["degree",0.0174532925199433])WKT";
	std::string const kProjcsWktPrefix =
		R"WKT(PROJCS["Test projected CRS",)WKT" + kGeogcsWktPrefix +
		R"WKT(],PROJECTION["Transverse_Mercator"],PARAMETER["latitude_of_origin",0],PARAMETER["central_meridian",-3],PARAMETER["scale_factor",0.9996],PARAMETER["false_easting",500000],PARAMETER["false_northing",0],UNIT["metre",1])WKT";
}

// CreateFromWkt throws WktParseException when the input text has no root element.
TEST(WktMalformed, TextWithoutRootElementThrows)
{
	for (auto const* wkt : { "]", ",", "]]", ",,", "abc,", "abc]", "abc", "", "   " })
		EXPECT_THROW((void)GetCoordinateSystemFactory()->CreateFromWkt(wkt), WktParseException) << '"' << wkt << '"';
}

TEST(WktMalformed, ProjcsWithOneAxisThrows)
{
	EXPECT_THROW((void)GetCoordinateSystemFactory()->CreateFromWkt(kProjcsWktPrefix + R"(,AXIS["E",EAST]])"), WktParseException);

	EXPECT_EQ(2, GetCoordinateSystemFactory()->CreateFromWkt(kProjcsWktPrefix + "]")->GetDimension());
	EXPECT_EQ(2, GetCoordinateSystemFactory()->CreateFromWkt(kProjcsWktPrefix + R"(,AXIS["E",EAST],AXIS["N",NORTH]])")->GetDimension());
}

TEST(WktMalformed, GeogcsWithOneOrFourAxesThrows)
{
	std::string const twoAxes = R"(,AXIS["Lat",NORTH],AXIS["Long",EAST])";
	std::string const heightAxis = R"(,AXIS["h",UP])";

	EXPECT_THROW((void)GetCoordinateSystemFactory()->CreateFromWkt(kGeogcsWktPrefix + R"(,AXIS["Lat",NORTH]])"), WktParseException);
	EXPECT_THROW((void)GetCoordinateSystemFactory()->CreateFromWkt(kGeogcsWktPrefix + twoAxes + heightAxis + heightAxis + "]"), WktParseException);

	EXPECT_EQ(2, GetCoordinateSystemFactory()->CreateFromWkt(kGeogcsWktPrefix + "]")->GetDimension());
	EXPECT_EQ(2, GetCoordinateSystemFactory()->CreateFromWkt(kGeogcsWktPrefix + twoAxes + "]")->GetDimension());
	EXPECT_EQ(3, GetCoordinateSystemFactory()->CreateFromWkt(kGeogcsWktPrefix + twoAxes + heightAxis + "]")->GetDimension());
}
