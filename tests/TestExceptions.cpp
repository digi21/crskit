// The library throws typed exceptions (all derived from OpenGisException : std::runtime_error) so
// callers can discriminate failures by type, while existing catch(std::exception)/catch(OpenGisException)
// keeps working (backward compatible). Not part of the GIGS suite (no "Test5xxx" prefix).

#include "TestBase.h"
#include "../crskit/WktDeserializer.h"

using namespace CrsKit;

// A non-existent EPSG code raises AuthorityCodeNotFoundException.
TEST(TypedExceptions, UnknownAuthorityCode)
{
	EXPECT_THROW((void)GetCoordinateSystemAuthorityFactory()->CreateLinearUnit(99999999), AuthorityCodeNotFoundException);
}

// A CRS code that is not in the catalogue raises AuthorityCodeNotFoundException too, rather than the
// bare runtime_error the kind dispatch used to throw for anything it did not recognize.
TEST(TypedExceptions, UnknownCrsCode)
{
	EXPECT_THROW((void)GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(999999), AuthorityCodeNotFoundException);
}

// A CRS that exists but whose kind this factory cannot build from a code alone (a compound CRS needs
// its two components) raises UnsupportedFormatException: a different failure from a missing code.
TEST(TypedExceptions, UnsupportedCrsKind)
{
	// EPSG 7415: Amersfoort / RD New + NAP height, a compound CRS.
	EXPECT_THROW((void)GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(7415), UnsupportedFormatException);
}

// Malformed WKT raises WktParseException.
TEST(TypedExceptions, MalformedWkt)
{
	EXPECT_THROW((void)GetCoordinateSystemFactory()->CreateFromWkt("this is not valid wkt"), WktParseException);
}

// Backward compatibility: the typed exceptions are still catchable through the base classes.
TEST(TypedExceptions, DerivedAreCatchableAsBase)
{
	EXPECT_THROW((void)GetCoordinateSystemAuthorityFactory()->CreateLinearUnit(99999999), OpenGisException);
	EXPECT_THROW((void)GetCoordinateSystemAuthorityFactory()->CreateLinearUnit(99999999), std::runtime_error);
	EXPECT_THROW((void)GetCoordinateSystemFactory()->CreateFromWkt("this is not valid wkt"), std::exception);
}

// A concatenation without transforms has no dimensions, so the constructor rejects it.
TEST(TypedExceptions, EmptyConcatenatedTransform)
{
	EXPECT_THROW((void)CoordinateTransformations::ConcatenatedTransform{ std::vector<std::shared_ptr<CoordinateTransformations::IMathTransform>>{} }, OpenGisException);
}

// A transformation from a coordinate reference system to itself preserves the coordinates and their dimension: vertical
// (EPSG 5782, 5703) and geocentric (EPSG 4936, 4978).
TEST(TypedExceptions, TransformationFromACrsToItself)
{
	for (auto const [epsgCode, dimension] : { std::pair{ 5782, 1 }, std::pair{ 5703, 1 }, std::pair{ 4936, 3 }, std::pair{ 4978, 3 } })
	{
		auto const crs = GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(epsgCode);
		auto const transformation = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(crs, crs);
		auto const mathTransform = transformation->GetMathTransform();
		EXPECT_EQ(dimension, mathTransform->GetSourceDimension()) << epsgCode;
		EXPECT_EQ(dimension, mathTransform->GetTargetDimension()) << epsgCode;
		EXPECT_TRUE(mathTransform->GetIsIdentity()) << epsgCode;
		std::vector<double> const point(dimension, 12.5);
		EXPECT_EQ(point, mathTransform->Transform(point)) << epsgCode;
		EXPECT_EQ(point, mathTransform->GetInverse()->Transform(point)) << epsgCode;
	}
}

// WKT that nests more square brackets than the limit raises WktParseException instead of exhausting the stack.
TEST(TypedExceptions, WktNestedBeyondTheLimit)
{
	for (auto const depth : { Wkt::WktDeserializer::MaximumDepth + 1, std::size_t{ 200000 } })
	{
		std::string wkt;
		for (std::size_t i = 0; i < depth; ++i)
			wkt += "GEOGCS[";
		EXPECT_THROW((void)GetCoordinateSystemFactory()->CreateFromWkt(wkt), WktParseException) << depth;
	}
}
