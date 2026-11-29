// MadridToEd50Polynomial, the Madrid to ED50 polynomial of the European Petroleum Survey Group (EPSG) method 9617, from
// the formula of document 373-7-2 of the International Association of Oil & Gas Producers (IOGP)
// (EPSG Guidance Note 7-2, July 2026 revision), section 4.7.4. The expected values come from the polynomial written in this file from
// that text with the coefficients of operations 1026 (mean for Spain) and 1027 (north of Spain), not from crskit.

#include <array>
#include <cmath>
#include <format>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "TestBase.h"
#include "../crskit/CoordinateTransformations/CoordinateOperation.h"

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::CoordinateTransformations;

namespace
{
	constexpr int kMadrid1870MadridCode = 4903;
	constexpr int kEd50Code = 4230;

	struct PolynomialCoefficients
	{
		double a0, a1, a2, a3, b00, b0, b1, b2, b3;
	};

	// Operation 1026, Madrid 1870 (Madrid) to ED50 (1), mean for all Spain. B00 in arc-seconds.
	constexpr PolynomialCoefficients kOperation1026{ 8.4386918, -0.0972, -0.03672, 4.06e-05, -13276.58, 2.6620443, 0.07992, -0.0036, -1.09e-05 };
	// Operation 1027, Madrid 1870 (Madrid) to ED50 (2), north of Spain.
	constexpr PolynomialCoefficients kOperation1027{ 11.328779, -0.1674, -0.03852, 3.79e-05, -13276.58, 2.5079425, 0.08352, -0.00864, -3.8e-06 };

	// Position in decimal degrees; the longitude is measured from the Madrid meridian for a Madrid 1870 (Madrid) position and
	// from Greenwich for an ED50 position.
	struct Position
	{
		double latitude;
		double longitude;
	};

	// Points over mainland Spain, with the longitude measured from the Madrid meridian.
	constexpr std::array<Position, 10> kPositions{ {
		{ 36.7, -2.0 }, { 37.4, -2.3 }, { 38.0, 0.5 }, { 39.5, 1.5 }, { 40.4, 0.0 },
		{ 41.4, 5.6 }, { 42.6, 3.7 }, { 43.3, -3.0 }, { 41.0, -2.0 }, { 39.0, -3.5 } } };

	// Polynomial of the Guidance Note with the gravity-related height Hs = 0 m: returns the ED50 position, longitude from
	// Greenwich, in decimal degrees.
	auto ApplyGuidanceNotePolynomial(PolynomialCoefficients const& coefficients, Position const& position) -> Position
	{
		auto const deltaLatitudeArcSeconds = coefficients.a0 + coefficients.a1 * position.latitude + coefficients.a2 * position.longitude;
		auto const deltaLongitudeArcSeconds = coefficients.b00 + coefficients.b0 + coefficients.b1 * position.latitude + coefficients.b2 * position.longitude;
		return { position.latitude + deltaLatitudeArcSeconds / 3600.0, position.longitude + deltaLongitudeArcSeconds / 3600.0 };
	}

	// Polynomial of the Guidance Note for the gravity-related height Hs in metres.
	auto ApplyGuidanceNotePolynomial(PolynomialCoefficients const& coefficients, Position const& position, double height) -> Position
	{
		auto const deltaLatitudeArcSeconds = coefficients.a0 + coefficients.a1 * position.latitude + coefficients.a2 * position.longitude + coefficients.a3 * height;
		auto const deltaLongitudeArcSeconds = coefficients.b00 + coefficients.b0 + coefficients.b1 * position.latitude + coefficients.b2 * position.longitude + coefficients.b3 * height;
		return { position.latitude + deltaLatitudeArcSeconds / 3600.0, position.longitude + deltaLongitudeArcSeconds / 3600.0 };
	}

	// Gravity-related test heights in metres: 0, 600 and 2500.
	constexpr std::array<double, 3> kHeights{ 0.0, 600.0, 2500.0 };

	// Well-Known Text (WKT) representation of the math transform with the supplied coefficients; B00 in degrees, as the catalogue parameters reach the transform.
	// The name of the transform selects the variant without H (Madrid_to_ED50_polynomial) or with H (Madrid_to_ED50_polynomial_3D).
	auto CreateWkt(PolynomialCoefficients const& coefficients, char const* name = "Madrid_to_ED50_polynomial") -> std::string
	{
		return std::format(
			"PARAM_MT[\"{}\",PARAMETER[\"A0\",{}],PARAMETER[\"A1\",{}],PARAMETER[\"A2\",{}],PARAMETER[\"A3\",{}],"
			"PARAMETER[\"B00\",{:.17g}],PARAMETER[\"B0\",{}],PARAMETER[\"B1\",{}],PARAMETER[\"B2\",{}],PARAMETER[\"B3\",{}]]",
			name, coefficients.a0, coefficients.a1, coefficients.a2, coefficients.a3, coefficients.b00 / 3600.0, coefficients.b0, coefficients.b1, coefficients.b2, coefficients.b3);
	}

	auto CreateWkt3D(PolynomialCoefficients const& coefficients) -> std::string
	{
		return CreateWkt(coefficients, "Madrid_to_ED50_polynomial_3D");
	}

	auto CreateOperationSelectionOptions(int operationCode) -> CoordinateTransformationOptions
	{
		return CoordinateTransformationOptions{ .selectOperation = [operationCode](std::string const&, std::string const&, std::vector<CoordinateOperation> const&) { return operationCode; } };
	}

	auto CreateCatalogueTransformation(int sourceCode, int targetCode, int operationCode)
	{
		auto const factory = GetCoordinateSystemAuthorityFactory();
		return GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(
			factory->CreateCoordinateSystem(sourceCode), factory->CreateCoordinateSystem(targetCode), CreateOperationSelectionOptions(operationCode));
	}

	// Compound CRS of the catalogue horizontal CRS and a vertical CRS given as WKT1, as COMPD_CS text.
	auto CreateCompound(int horizontalCode, std::string const& verticalWkt) -> std::shared_ptr<CoordinateSystem>
	{
		auto const horizontal = GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(horizontalCode);
		return GetCoordinateSystemFactory()->CreateFromWkt(std::format("COMPD_CS[\"{} + height\",{},{}]", horizontal->GetName(), horizontal->GetWkt(WktVersion::Wkt1), verticalWkt));
	}

	auto CreateCompoundTransformation(int sourceCode, int targetCode, std::string const& verticalWkt, int operationCode)
	{
		return GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(
			CreateCompound(sourceCode, verticalWkt), CreateCompound(targetCode, verticalWkt), CreateOperationSelectionOptions(operationCode));
	}

	// WKT1 of the vertical CRS EPSG:5782, Alicante height, in metres.
	auto GetAlicanteHeightWkt() -> std::string
	{
		return GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(5782)->GetWkt(WktVersion::Wkt1);
	}
}

// Worked example of the Guidance Note: north zone coefficients, latitude 42 deg 38' 52.77" N = 42.647992 degrees and
// longitude 3 deg 39' 34.57" E of Madrid = 3.659603 degrees. The Guidance Note prints dLatitude = +4.05",
// dLongitude = -13270.54" and a longitude of 0 deg 01' 35.97" W of Greenwich.
TEST(MadridToEd50Polynomial, GuidanceNoteExampleMatchesPrintedValues)
{
	auto const transform = GetMathTransformFactory()->CreateFromWkt(CreateWkt(kOperation1027));
	auto const point = transform->Transform({ 3.659603, 42.647992 });
	ASSERT_EQ(2u, point.size());

	// Printed to 0.01 arc-second, 2.8e-6 degrees.
	EXPECT_NEAR(42.647992 + 4.05 / 3600.0, point[1], 5e-6);
	EXPECT_NEAR(3.659603 - 13270.54 / 3600.0, point[0], 5e-6);
	EXPECT_NEAR(-(1.0 / 60.0 + 35.97 / 3600.0), point[0], 5e-6);
}

// The result of the transform equals the polynomial of the Guidance Note at ten points over mainland Spain.
TEST(MadridToEd50Polynomial, TransformMatchesGuidanceNotePolynomialOverSpain)
{
	auto const transform = GetMathTransformFactory()->CreateFromWkt(CreateWkt(kOperation1026));
	for (auto const& position : kPositions)
	{
		auto const expected = ApplyGuidanceNotePolynomial(kOperation1026, position);
		auto const point = transform->Transform({ position.longitude, position.latitude });
		ASSERT_EQ(2u, point.size());
		EXPECT_NEAR(expected.longitude, point[0], 1e-9) << position.latitude << ' ' << position.longitude;
		EXPECT_NEAR(expected.latitude, point[1], 1e-9) << position.latitude << ' ' << position.longitude;
	}
}

// The inverse returns the Madrid position whose forward transformation is the input point, to 1e-11 degrees.
TEST(MadridToEd50Polynomial, InverseReturnsTheMadridPositionOfTheForwardResult)
{
	auto const transform = GetMathTransformFactory()->CreateFromWkt(CreateWkt(kOperation1026));
	auto const inverse = transform->GetInverse();
	for (auto const& position : kPositions)
	{
		auto const ed50 = ApplyGuidanceNotePolynomial(kOperation1026, position);
		auto const point = inverse->Transform({ ed50.longitude, ed50.latitude });
		ASSERT_EQ(2u, point.size());
		EXPECT_NEAR(position.longitude, point[0], 1e-11) << position.latitude << ' ' << position.longitude;
		EXPECT_NEAR(position.latitude, point[1], 1e-11) << position.latitude << ' ' << position.longitude;

		// The inverse of the inverse is the forward transformation.
		auto const ed50CoordinatesFromInverseOfInverse = inverse->GetInverse()->Transform({ position.longitude, position.latitude });
		EXPECT_NEAR(ed50.longitude, ed50CoordinatesFromInverseOfInverse[0], 1e-9);
		EXPECT_NEAR(ed50.latitude, ed50CoordinatesFromInverseOfInverse[1], 1e-9);
	}
}

// The WKT of the transform and of its inverse create transforms that return the same coordinates.
TEST(MadridToEd50Polynomial, WktRoundTripKeepsTheCoordinates)
{
	auto const transform = GetMathTransformFactory()->CreateFromWkt(CreateWkt(kOperation1026));
	auto const reparsed = GetMathTransformFactory()->CreateFromWkt(transform->GetWkt());
	auto const reparsedInverse = GetMathTransformFactory()->CreateFromWkt(transform->GetInverse()->GetWkt());
	for (auto const& position : kPositions)
	{
		auto const expected = transform->Transform({ position.longitude, position.latitude });
		auto const point = reparsed->Transform({ position.longitude, position.latitude });
		EXPECT_NEAR(expected[0], point[0], 1e-12);
		EXPECT_NEAR(expected[1], point[1], 1e-12);

		auto const restoredMadridCoordinates = reparsedInverse->Transform(expected);
		EXPECT_NEAR(position.longitude, restoredMadridCoordinates[0], 1e-11);
		EXPECT_NEAR(position.latitude, restoredMadridCoordinates[1], 1e-11);
	}
}

// Madrid 1870 (Madrid) and ED50 have three catalogue operations between them (1026, 1027 and 1028), so the factory asks the
// callback to choose; with operation 1026 selected, the transformation takes (latitude, longitude from Madrid) in degrees and
// returns (latitude, longitude from Greenwich) in degrees.
TEST(MadridToEd50Polynomial, CatalogueOperation1026ReproducesGuidanceNotePolynomial)
{
	auto const transformation = CreateCatalogueTransformation(kMadrid1870MadridCode, kEd50Code, 1026);
	EXPECT_EQ("1026", transformation->GetAuthorityCode());
	auto const mathTransform = transformation->GetMathTransform();
	for (auto const& position : kPositions)
	{
		auto const expected = ApplyGuidanceNotePolynomial(kOperation1026, position);
		auto const point = mathTransform->Transform({ position.latitude, position.longitude });
		ASSERT_EQ(2u, point.size());
		EXPECT_NEAR(expected.latitude, point[0], 1e-9) << position.latitude << ' ' << position.longitude;
		EXPECT_NEAR(expected.longitude, point[1], 1e-9) << position.latitude << ' ' << position.longitude;
	}
}

// The catalogue transformation for operation 1027 reproduces the Guidance Note example.
TEST(MadridToEd50Polynomial, CatalogueOperation1027ReproducesGuidanceNoteExample)
{
	auto const point = CreateCatalogueTransformation(kMadrid1870MadridCode, kEd50Code, 1027)->GetMathTransform()->Transform({ 42.647992, 3.659603 });
	ASSERT_EQ(2u, point.size());
	EXPECT_NEAR(42.647992 + 4.05 / 3600.0, point[0], 5e-6);
	EXPECT_NEAR(3.659603 - 13270.54 / 3600.0, point[1], 5e-6);
}

// The transformation from ED50 to Madrid 1870 (Madrid) uses the inverse of operation 1026 and returns the starting
// position, with the longitude from Madrid, to 1e-11 degrees.
TEST(MadridToEd50Polynomial, CatalogueOperation1026InverseReturnsToTheMadridPosition)
{
	auto const transformation = CreateCatalogueTransformation(kEd50Code, kMadrid1870MadridCode, 1026);
	auto const mathTransform = transformation->GetMathTransform();
	for (auto const& position : kPositions)
	{
		auto const ed50 = ApplyGuidanceNotePolynomial(kOperation1026, position);
		auto const point = mathTransform->Transform({ ed50.latitude, ed50.longitude });
		ASSERT_EQ(2u, point.size());
		EXPECT_NEAR(position.latitude, point[0], 1e-11) << position.latitude << ' ' << position.longitude;
		EXPECT_NEAR(position.longitude, point[1], 1e-11) << position.latitude << ' ' << position.longitude;
	}
}

// Without an operation selection callback, CreateFromCoordinateSystems from EPSG:4903 to EPSG:4230 throws MultipleTransformationsFoundException.
TEST(MadridToEd50Polynomial, WithoutOperationSelectionFactoryThrowsMultipleTransformationsFoundException)
{
	auto const factory = GetCoordinateSystemAuthorityFactory();
	EXPECT_THROW(static_cast<void>(GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(
		factory->CreateCoordinateSystem(kMadrid1870MadridCode), factory->CreateCoordinateSystem(kEd50Code))), MultipleTransformationsFoundException);
}

// The WKT name Madrid_to_ED50_polynomial_3D creates the variant with H: three dimensions in and out.
TEST(MadridToEd50Polynomial, ThreeDimensionalVariantHasThreeDimensions)
{
	auto const transform = GetMathTransformFactory()->CreateFromWkt(CreateWkt3D(kOperation1026));
	EXPECT_EQ(3, transform->GetSourceDimension());
	EXPECT_EQ(3, transform->GetTargetDimension());
	EXPECT_EQ(3, transform->GetInverse()->GetSourceDimension());
	EXPECT_EQ(2, GetMathTransformFactory()->CreateFromWkt(CreateWkt(kOperation1026))->GetSourceDimension());
	EXPECT_THROW(static_cast<void>(transform->Transform({ 3.659603, 42.647992 })), DimensionMismatchException);
}

// With H = 0 m, the three-dimensional variant returns numerically equal longitude and latitude values to those of the two-dimensional variant, at the
// point of the Guidance Note example and at the ten points over Spain.
TEST(MadridToEd50Polynomial, ThreeDimensionalVariantWithZeroHeightEqualsTwoDimensionalVariant)
{
	for (auto const& coefficients : { kOperation1026, kOperation1027 })
	{
		auto const twoDimensional = GetMathTransformFactory()->CreateFromWkt(CreateWkt(coefficients));
		auto const threeDimensional = GetMathTransformFactory()->CreateFromWkt(CreateWkt3D(coefficients));
		auto positions = std::vector<Position>{ kPositions.begin(), kPositions.end() };
		positions.push_back({ 42.647992, 3.659603 });
		for (auto const& position : positions)
		{
			auto const expected = twoDimensional->Transform({ position.longitude, position.latitude });
			auto const point = threeDimensional->Transform({ position.longitude, position.latitude, 0.0 });
			ASSERT_EQ(3u, point.size());
			EXPECT_EQ(expected[0], point[0]) << position.latitude << ' ' << position.longitude;
			EXPECT_EQ(expected[1], point[1]) << position.latitude << ' ' << position.longitude;
			EXPECT_EQ(0.0, point[2]);

			auto const expectedInverse = twoDimensional->GetInverse()->Transform({ position.longitude, position.latitude });
			auto const inversePoint = threeDimensional->GetInverse()->Transform({ position.longitude, position.latitude, 0.0 });
			EXPECT_EQ(expectedInverse[0], inversePoint[0]);
			EXPECT_EQ(expectedInverse[1], inversePoint[1]);
		}
	}
}

// With H = 600 m and H = 2500 m, the three-dimensional variant equals the polynomial of the Guidance Note with the A3 and B3
// terms, to 1e-9 degrees, and returns H unchanged.
TEST(MadridToEd50Polynomial, ThreeDimensionalVariantMatchesGuidanceNotePolynomialWithHeight)
{
	for (auto const& coefficients : { kOperation1026, kOperation1027 })
	{
		auto const transform = GetMathTransformFactory()->CreateFromWkt(CreateWkt3D(coefficients));
		for (auto const& position : kPositions)
			for (auto const height : kHeights)
			{
				auto const expected = ApplyGuidanceNotePolynomial(coefficients, position, height);
				auto const point = transform->Transform({ position.longitude, position.latitude, height });
				ASSERT_EQ(3u, point.size());
				EXPECT_NEAR(expected.longitude, point[0], 1e-9) << position.latitude << ' ' << position.longitude << ' ' << height;
				EXPECT_NEAR(expected.latitude, point[1], 1e-9) << position.latitude << ' ' << position.longitude << ' ' << height;
				EXPECT_EQ(height, point[2]);
			}
	}

	// The height changes the result: at the Madrid meridian, 2500 m moves the latitude by more than 0.03 arc-seconds.
	auto const transform = GetMathTransformFactory()->CreateFromWkt(CreateWkt3D(kOperation1026));
	auto const pointAtZeroHeight = transform->Transform({ 0.0, 40.4, 0.0 });
	auto const pointAtHeight2500Metres = transform->Transform({ 0.0, 40.4, 2500.0 });
	EXPECT_GT(std::fabs(pointAtHeight2500Metres[1] - pointAtZeroHeight[1]) * 3600.0, 0.03);
}

// The inverse of the three-dimensional variant recovers the Madrid longitude and latitude within 1e-11 degrees and returns H unchanged.
TEST(MadridToEd50Polynomial, ThreeDimensionalInverseReturnsTheMadridPositionAndHeight)
{
	auto const transform = GetMathTransformFactory()->CreateFromWkt(CreateWkt3D(kOperation1026));
	auto const inverse = transform->GetInverse();
	for (auto const& position : kPositions)
		for (auto const height : kHeights)
		{
			auto const ed50 = ApplyGuidanceNotePolynomial(kOperation1026, position, height);
			auto const point = inverse->Transform({ ed50.longitude, ed50.latitude, height });
			ASSERT_EQ(3u, point.size());
			EXPECT_NEAR(position.longitude, point[0], 1e-11) << position.latitude << ' ' << position.longitude << ' ' << height;
			EXPECT_NEAR(position.latitude, point[1], 1e-11) << position.latitude << ' ' << position.longitude << ' ' << height;
			EXPECT_EQ(height, point[2]);

			auto const forward = inverse->GetInverse()->Transform({ position.longitude, position.latitude, height });
			EXPECT_NEAR(ed50.longitude, forward[0], 1e-9);
			EXPECT_NEAR(ed50.latitude, forward[1], 1e-9);
		}
}

// The WKT of the three-dimensional variant, forward and inverse, keeps the name with the suffix _3D and creates transforms that
// return the same coordinates.
TEST(MadridToEd50Polynomial, ThreeDimensionalWktRoundTripKeepsTheCoordinates)
{
	auto const transform = GetMathTransformFactory()->CreateFromWkt(CreateWkt3D(kOperation1026));
	auto const wkt = transform->GetWkt();
	EXPECT_NE(std::string::npos, wkt.find("Madrid_to_ED50_polynomial_3D")) << wkt;
	auto const inverseWkt = transform->GetInverse()->GetWkt();
	EXPECT_EQ(0u, inverseWkt.find("INVERSE_MT[")) << inverseWkt;
	EXPECT_NE(std::string::npos, inverseWkt.find("Madrid_to_ED50_polynomial_3D")) << inverseWkt;

	auto const reparsed = GetMathTransformFactory()->CreateFromWkt(wkt);
	auto const reparsedInverse = GetMathTransformFactory()->CreateFromWkt(inverseWkt);
	EXPECT_EQ(3, reparsed->GetSourceDimension());
	EXPECT_EQ(3, reparsedInverse->GetSourceDimension());
	for (auto const& position : kPositions)
		for (auto const height : kHeights)
		{
			auto const expected = transform->Transform({ position.longitude, position.latitude, height });
			auto const point = reparsed->Transform({ position.longitude, position.latitude, height });
			EXPECT_NEAR(expected[0], point[0], 1e-12);
			EXPECT_NEAR(expected[1], point[1], 1e-12);
			EXPECT_EQ(height, point[2]);

			auto const restored = reparsedInverse->Transform(expected);
			EXPECT_NEAR(position.longitude, restored[0], 1e-11);
			EXPECT_NEAR(position.latitude, restored[1], 1e-11);
			EXPECT_EQ(height, restored[2]);
		}
}

// Compound CRS EPSG:4903 + EPSG:5782 to EPSG:4230 + EPSG:5782 with operation 1026: the third coordinate, the gravity-related
// height in metres, is the H of the polynomial and is returned unchanged; the transformation takes (latitude, longitude from
// Madrid, H) and returns (latitude, longitude from Greenwich, H).
TEST(MadridToEd50Polynomial, CompoundWithAlicanteHeightUsesTheGravityRelatedHeight)
{
	auto const transformation = CreateCompoundTransformation(kMadrid1870MadridCode, kEd50Code, GetAlicanteHeightWkt(), 1026);
	auto const mathTransform = transformation->GetMathTransform();
	auto const inverse = mathTransform->GetInverse();
	ASSERT_EQ(3, mathTransform->GetSourceDimension());
	ASSERT_EQ(3, mathTransform->GetTargetDimension());
	for (auto const& position : { kPositions[0], kPositions[4], kPositions[7] })
		for (auto const height : kHeights)
		{
			auto const expected = ApplyGuidanceNotePolynomial(kOperation1026, position, height);
			auto const point = mathTransform->Transform({ position.latitude, position.longitude, height });
			ASSERT_EQ(3u, point.size());
			EXPECT_NEAR(expected.latitude, point[0], 1e-9) << position.latitude << ' ' << position.longitude << ' ' << height;
			EXPECT_NEAR(expected.longitude, point[1], 1e-9) << position.latitude << ' ' << position.longitude << ' ' << height;
			EXPECT_NEAR(height, point[2], 1e-9);

			auto const restored = inverse->Transform(point);
			EXPECT_NEAR(position.latitude, restored[0], 1e-11);
			EXPECT_NEAR(position.longitude, restored[1], 1e-11);
			EXPECT_NEAR(height, restored[2], 1e-9);
		}
}

// The compound transformation in the opposite direction, EPSG:4230 + EPSG:5782 to EPSG:4903 + EPSG:5782 with operation 1026,
// uses the inverse polynomial with the same H.
TEST(MadridToEd50Polynomial, CompoundFromEd50UsesTheGravityRelatedHeight)
{
	auto const mathTransform = CreateCompoundTransformation(kEd50Code, kMadrid1870MadridCode, GetAlicanteHeightWkt(), 1026)->GetMathTransform();
	for (auto const& position : { kPositions[0], kPositions[4], kPositions[7] })
		for (auto const height : kHeights)
		{
			auto const ed50 = ApplyGuidanceNotePolynomial(kOperation1026, position, height);
			auto const point = mathTransform->Transform({ ed50.latitude, ed50.longitude, height });
			ASSERT_EQ(3u, point.size());
			EXPECT_NEAR(position.latitude, point[0], 1e-11) << position.latitude << ' ' << position.longitude << ' ' << height;
			EXPECT_NEAR(position.longitude, point[1], 1e-11) << position.latitude << ' ' << position.longitude << ' ' << height;
			EXPECT_NEAR(height, point[2], 1e-9);
		}
}

// A vertical CRS in feet, or with the axis pointing down, still gives the polynomial the height in metres, positive upwards;
// the third coordinate is returned in the unit and direction of the vertical CRS.
TEST(MadridToEd50Polynomial, CompoundWithVerticalCrsInFeetOrDepthConvertsHeightToMetres)
{
	constexpr auto kFeetWkt = R"WKT(VERT_CS["Test height (ft)",VERT_DATUM["Test datum",2005],UNIT["foot",0.3048],AXIS["Up",UP]])WKT";
	constexpr auto kDepthWkt = R"WKT(VERT_CS["Test depth",VERT_DATUM["Test datum",2005],UNIT["metre",1],AXIS["Depth",DOWN]])WKT";
	auto const position = kPositions[7];
	for (auto const height : { 600.0, 2500.0 })
	{
		auto const expected = ApplyGuidanceNotePolynomial(kOperation1026, position, height);

		auto const transformWithHeightInFeet = CreateCompoundTransformation(kMadrid1870MadridCode, kEd50Code, kFeetWkt, 1026)->GetMathTransform();
		auto const heightInFeet = height / 0.3048;
		auto const feetPoint = transformWithHeightInFeet->Transform({ position.latitude, position.longitude, heightInFeet });
		EXPECT_NEAR(expected.latitude, feetPoint[0], 1e-9);
		EXPECT_NEAR(expected.longitude, feetPoint[1], 1e-9);
		EXPECT_NEAR(heightInFeet, feetPoint[2], 1e-9);

		auto const transformWithDepthInMetres = CreateCompoundTransformation(kMadrid1870MadridCode, kEd50Code, kDepthWkt, 1026)->GetMathTransform();
		auto const depthPoint = transformWithDepthInMetres->Transform({ position.latitude, position.longitude, -height });
		EXPECT_NEAR(expected.latitude, depthPoint[0], 1e-9);
		EXPECT_NEAR(expected.longitude, depthPoint[1], 1e-9);
		EXPECT_NEAR(-height, depthPoint[2], 1e-9);
	}
}

// Operation 1027 takes the compound path as well as 1026: H = 2500 m moves the result by the A3 and B3 terms of 1027.
TEST(MadridToEd50Polynomial, CompoundWithOperation1027UsesTheCoefficientsOfThatOperation)
{
	auto const mathTransform = CreateCompoundTransformation(kMadrid1870MadridCode, kEd50Code, GetAlicanteHeightWkt(), 1027)->GetMathTransform();
	auto const position = kPositions[5];
	auto const expected = ApplyGuidanceNotePolynomial(kOperation1027, position, 2500.0);
	auto const point = mathTransform->Transform({ position.latitude, position.longitude, 2500.0 });
	EXPECT_NEAR(expected.latitude, point[0], 1e-9);
	EXPECT_NEAR(expected.longitude, point[1], 1e-9);
}

namespace
{
	// Vertical transformation supplied through resolveTransform: h -> factor * h.
	auto CreateHeightScaleTransform(double factor) -> std::shared_ptr<IMathTransform>
	{
		return GetMathTransformFactory()->CreateFromWkt(std::format(R"WKT(PARAM_MT["Affine",PARAMETER["num_row",2],PARAMETER["num_col",2],PARAMETER["elt_0_0",{:.17g}],PARAMETER["elt_0_1",0],PARAMETER["elt_1_0",0],PARAMETER["elt_1_1",1]])WKT", factor));
	}

	// Vertical transformation supplied through resolveTransform: (x, y, h) -> (x, y, h + 10).
	auto CreateThreeDimensionalTransformAddingTenMetresToHeight() -> std::shared_ptr<IMathTransform>
	{
		return GetMathTransformFactory()->CreateFromWkt(R"WKT(PARAM_MT["Affine",PARAMETER["num_row",4],PARAMETER["num_col",4],)WKT"
			R"WKT(PARAMETER["elt_0_0",1],PARAMETER["elt_0_1",0],PARAMETER["elt_0_2",0],PARAMETER["elt_0_3",0],)WKT"
			R"WKT(PARAMETER["elt_1_0",0],PARAMETER["elt_1_1",1],PARAMETER["elt_1_2",0],PARAMETER["elt_1_3",0],)WKT"
			R"WKT(PARAMETER["elt_2_0",0],PARAMETER["elt_2_1",0],PARAMETER["elt_2_2",1],PARAMETER["elt_2_3",10],)WKT"
			R"WKT(PARAMETER["elt_3_0",0],PARAMETER["elt_3_1",0],PARAMETER["elt_3_2",0],PARAMETER["elt_3_3",1]])WKT");
	}

	// selectOperation returns operation 1026 when the catalogue offers it and, otherwise, the first operation that needs no
	// grid file; resolveTransform, when verticalTransformation is not null, returns it for every pair of vertical or local CRS.
	auto CreateOptions(std::shared_ptr<IMathTransform> const& verticalTransformation) -> CoordinateTransformationOptions
	{
		CoordinateTransformationOptions options;
		options.selectOperation = [](std::string const&, std::string const&, std::vector<CoordinateOperation> const& operations)
		{
			for (auto const& operation : operations)
				if (1026 == operation.Code)
					return operation.Code;
			for (auto const& operation : operations)
				if (operation.GridFiles.empty())
					return operation.Code;
			return operations.front().Code;
		};
		if (nullptr != verticalTransformation)
			options.resolveTransform = [verticalTransformation](auto const&, auto const&) { return verticalTransformation; };
		return options;
	}

	auto CreateCompoundFromCatalogue(int horizontalCode, int verticalCode) -> std::shared_ptr<CoordinateSystem>
	{
		return CreateCompound(horizontalCode, GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(verticalCode)->GetWkt(WktVersion::Wkt1));
	}

	constexpr auto kLocalVerticalWkt = R"WKT(LOCAL_CS["LocalV",LOCAL_DATUM["LocalV",32767],UNIT["m",1.0],AXIS["Z",UP]])WKT";
	constexpr auto kFeetVerticalWkt = R"WKT(VERT_CS["Test height (ft)",VERT_DATUM["Test datum",2005],UNIT["foot",0.3048],AXIS["Up",UP]])WKT";
	constexpr auto kMetresVerticalWkt = R"WKT(VERT_CS["Test height (m)",VERT_DATUM["Test datum",2005],UNIT["metre",1],AXIS["Up",UP]])WKT";
	constexpr auto kOtherDatumVerticalWkt = R"WKT(VERT_CS["Other height",VERT_DATUM["Other datum",2005],UNIT["metre",1],AXIS["Up",UP]])WKT";

	struct UnchangedCase
	{
		char const* name;
		std::function<std::shared_ptr<ICoordinateTransformation>()> create;
		std::array<double, 3> input;
	};

	// Compound pairs without a forward Madrid to ED50 polynomial, and pairs with it and the same vertical datum on both sides.
	auto CreateUnchangedCases() -> std::vector<UnchangedCase>
	{
		auto const factory = GetCoordinateTransformationFactory();
		auto const noResolver = std::shared_ptr<IMathTransform>{};
		return {
			{ "ETRS89 + 5782 to ETRS89 + 5782", [=] { return factory->CreateFromCoordinateSystems(CreateCompoundFromCatalogue(4258, 5782), CreateCompoundFromCatalogue(4258, 5782), CreateOptions(noResolver)); }, { 40.2, -3.7, 600.0 } },
			{ "ETRS89 + 5782 to UTM 30N + 5782", [=] { return factory->CreateFromCoordinateSystems(CreateCompoundFromCatalogue(4258, 5782), CreateCompoundFromCatalogue(25830, 5782), CreateOptions(noResolver)); }, { 40.2, -3.7, 600.0 } },
			{ "UTM 30N + 5782 to ETRS89 + 5782", [=] { return factory->CreateFromCoordinateSystems(CreateCompoundFromCatalogue(25830, 5782), CreateCompoundFromCatalogue(4258, 5782), CreateOptions(noResolver)); }, { 440000.0, 4450000.0, 600.0 } },
			{ "ETRS89 + 5782 to ETRS89 + 5703 (scale 1.5)", [=] { return factory->CreateFromCoordinateSystems(CreateCompoundFromCatalogue(4258, 5782), CreateCompoundFromCatalogue(4258, 5703), CreateOptions(CreateHeightScaleTransform(1.5))); }, { 40.2, -3.7, 600.0 } },
			{ "ETRS89 + 5782 to UTM 30N + 5703 (scale 1.5)", [=] { return factory->CreateFromCoordinateSystems(CreateCompoundFromCatalogue(4258, 5782), CreateCompoundFromCatalogue(25830, 5703), CreateOptions(CreateHeightScaleTransform(1.5))); }, { 40.2, -3.7, 600.0 } },
			{ "UTM 30N + 5703 to ETRS89 + 5782 (scale 1.5)", [=] { return factory->CreateFromCoordinateSystems(CreateCompoundFromCatalogue(25830, 5703), CreateCompoundFromCatalogue(4258, 5782), CreateOptions(CreateHeightScaleTransform(1.5))); }, { 440000.0, 4450000.0, 600.0 } },
			{ "ED50 + 5782 to ED50 UTM 30N + 5703 (scale 1.5)", [=] { return factory->CreateFromCoordinateSystems(CreateCompoundFromCatalogue(4230, 5782), CreateCompoundFromCatalogue(23030, 5703), CreateOptions(CreateHeightScaleTransform(1.5))); }, { 40.2, -3.7, 600.0 } },
			{ "ETRS89 + 5782 to ETRS89 + local (add 10 m)", [=] { return factory->CreateFromCoordinateSystems(CreateCompoundFromCatalogue(4258, 5782), CreateCompound(4258, kLocalVerticalWkt), CreateOptions(CreateThreeDimensionalTransformAddingTenMetresToHeight())); }, { 40.2, -3.7, 600.0 } },
			{ "ETRS89 + 5782 to ETRS89 + other datum (add 10 m, 3D)", [=] { return factory->CreateFromCoordinateSystems(CreateCompoundFromCatalogue(4258, 5782), CreateCompound(4258, kOtherDatumVerticalWkt), CreateOptions(CreateThreeDimensionalTransformAddingTenMetresToHeight())); }, { 40.2, -3.7, 600.0 } },
			{ "Madrid 1870 + 5782 to ED50 + 5782 (1026)", [=] { return factory->CreateFromCoordinateSystems(CreateCompoundFromCatalogue(kMadrid1870MadridCode, 5782), CreateCompoundFromCatalogue(kEd50Code, 5782), CreateOptions(noResolver)); }, { 40.4, 0.0, 600.0 } },
			{ "ED50 + 5782 to Madrid 1870 + 5782 (1026)", [=] { return factory->CreateFromCoordinateSystems(CreateCompoundFromCatalogue(kEd50Code, 5782), CreateCompoundFromCatalogue(kMadrid1870MadridCode, 5782), CreateOptions(noResolver)); }, { 40.4, -3.6, 600.0 } },
			{ "Madrid 1870 + feet to ED50 + metres, same datum (1026)", [=] { return factory->CreateFromCoordinateSystems(CreateCompound(kMadrid1870MadridCode, kFeetVerticalWkt), CreateCompound(kEd50Code, kMetresVerticalWkt), CreateOptions(noResolver)); }, { 40.4, 0.0, 2000.0 } },
			{ "ED50 + metres to Madrid 1870 + feet, same datum (1026)", [=] { return factory->CreateFromCoordinateSystems(CreateCompound(kEd50Code, kMetresVerticalWkt), CreateCompound(kMadrid1870MadridCode, kFeetVerticalWkt), CreateOptions(noResolver)); }, { 40.4, -3.6, 600.0 } },
		};
	}
}

namespace
{
	// Expected transformed coordinates for the input of each case returned by CreateUnchangedCases, in case order.
	constexpr std::array<std::array<double, 3>, 13> kUnchangedExpected{ {
		{ 40.200000000000003, -3.7000000000000002, 600 },
		{ 440422.64930581924, 4450190.5592468735, 600 },
		{ 40.198253154590553, -3.7049477547478249, 600 },
		{ 40.200000000000003, -3.7000000000000002, 900 },
		{ 440422.64930581924, 4450190.5592468735, 900 },
		{ 40.198253154590553, -3.7049477547478249, 900 },
		{ 440419.95264301013, 4450267.101582665, 900 },
		{ 40.200000000000003, -3.7000000000000002, 610 },
		{ 40.200000000000003, -3.7000000000000002, 610 },
		{ 40.401260047722218, -3.6863043688055521, 600 },
		{ 40.398740798585067, 0.086304483064306936, 600 },
		{ 40.401260155988886, -3.6863043978722185, 609.60000000000002 },
		{ 40.398740798585067, 0.086304483064306936, 1968.5039370078739 },
	} };
}

// The transformed coordinates for each case returned by CreateUnchangedCases match kUnchangedExpected within 4 units in the last
// place. Three computed coordinate values differ by 1 unit in the last place between Windows and Linux.
TEST(MadridToEd50Polynomial, CompoundPairsWithoutMadridToEd50PolynomialOrWithSameVerticalDatumKeepTheirResults)
{
	auto const cases = CreateUnchangedCases();
	ASSERT_EQ(kUnchangedExpected.size(), cases.size());
	for (auto caseIndex = std::size_t{}; caseIndex < cases.size(); ++caseIndex)
	{
		auto const& testCase = cases[caseIndex];
		auto const point = testCase.create()->GetMathTransform()->Transform({ testCase.input[0], testCase.input[1], testCase.input[2] });
		ASSERT_EQ(3u, point.size()) << testCase.name;
		EXPECT_DOUBLE_EQ(kUnchangedExpected[caseIndex][0], point[0]) << testCase.name;
		EXPECT_DOUBLE_EQ(kUnchangedExpected[caseIndex][1], point[1]) << testCase.name;
		EXPECT_DOUBLE_EQ(kUnchangedExpected[caseIndex][2], point[2]) << testCase.name;
	}
}

// Madrid 1870 + EPSG:5782 to ED50 + EPSG:5703 with a vertical step that multiplies the height by 1.5: the polynomial receives
// the height in EPSG:5782, the height of the Madrid 1870 position, and the transformation returns the height in EPSG:5703.
TEST(MadridToEd50Polynomial, ForwardCompoundWithDifferentVerticalCrsUsesTheHeightOfTheMadridPosition)
{
	for (auto const& [operationCode, coefficients] : { std::pair{ 1026, kOperation1026 }, std::pair{ 1027, kOperation1027 } })
	{
		auto options = CreateOptions(CreateHeightScaleTransform(1.5));
		options.selectOperation = [operationCode](std::string const&, std::string const&, std::vector<CoordinateOperation> const&) { return operationCode; };
		auto const mathTransform = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(
			CreateCompoundFromCatalogue(kMadrid1870MadridCode, 5782), CreateCompoundFromCatalogue(kEd50Code, 5703), options)->GetMathTransform();
		for (auto const& position : kPositions)
			for (auto const height : kHeights)
			{
				auto const expected = ApplyGuidanceNotePolynomial(coefficients, position, height);
				auto const point = mathTransform->Transform({ position.latitude, position.longitude, height });
				ASSERT_EQ(3u, point.size());
				EXPECT_NEAR(expected.latitude, point[0], 1e-12) << operationCode << ' ' << position.latitude << ' ' << position.longitude << ' ' << height;
				EXPECT_NEAR(expected.longitude, point[1], 1e-12) << operationCode << ' ' << position.latitude << ' ' << position.longitude << ' ' << height;
				EXPECT_NEAR(1.5 * height, point[2], 1e-9);
			}
	}
}

// A three-dimensional vertical step, (x, y, h) -> (x, y, h + 10) supplied through resolveTransform from EPSG:5782 to a vertical CRS
// of another datum: the polynomial receives the height in EPSG:5782 before the vertical step adds 10 metres to that height.
TEST(MadridToEd50Polynomial, ForwardCompoundWithThreeDimensionalVerticalStepUsesTheHeightOfTheMadridPosition)
{
	auto const mathTransform = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(
		CreateCompoundFromCatalogue(kMadrid1870MadridCode, 5782), CreateCompound(kEd50Code, kOtherDatumVerticalWkt), CreateOptions(CreateThreeDimensionalTransformAddingTenMetresToHeight()))->GetMathTransform();
	for (auto const& position : { kPositions[1], kPositions[4], kPositions[8] })
		for (auto const height : kHeights)
		{
			auto const expected = ApplyGuidanceNotePolynomial(kOperation1026, position, height);
			auto const point = mathTransform->Transform({ position.latitude, position.longitude, height });
			ASSERT_EQ(3u, point.size());
			EXPECT_NEAR(expected.latitude, point[0], 1e-12) << position.latitude << ' ' << position.longitude << ' ' << height;
			EXPECT_NEAR(expected.longitude, point[1], 1e-12) << position.latitude << ' ' << position.longitude << ' ' << height;
			EXPECT_NEAR(height + 10.0, point[2], 1e-9);
		}
}

// ED50 + EPSG:5703 to Madrid 1870 + EPSG:5782 with a vertical step that multiplies the height by 2/3: the inverse polynomial
// receives the height in EPSG:5782, the height of the Madrid 1870 position.
TEST(MadridToEd50Polynomial, ReverseCompoundWithDifferentVerticalCrsUsesTheHeightOfTheMadridPosition)
{
	auto const mathTransform = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(
		CreateCompoundFromCatalogue(kEd50Code, 5703), CreateCompoundFromCatalogue(kMadrid1870MadridCode, 5782), CreateOptions(CreateHeightScaleTransform(2.0 / 3.0)))->GetMathTransform();
	for (auto const& position : kPositions)
		for (auto const height : kHeights)
		{
			auto const ed50 = ApplyGuidanceNotePolynomial(kOperation1026, position, height);
			auto const point = mathTransform->Transform({ ed50.latitude, ed50.longitude, 1.5 * height });
			ASSERT_EQ(3u, point.size());
			EXPECT_NEAR(position.latitude, point[0], 1e-12) << position.latitude << ' ' << position.longitude << ' ' << height;
			EXPECT_NEAR(position.longitude, point[1], 1e-12) << position.latitude << ' ' << position.longitude << ' ' << height;
			EXPECT_NEAR(height, point[2], 1e-9);
		}
}
