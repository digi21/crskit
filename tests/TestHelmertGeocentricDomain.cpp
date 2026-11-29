// Helmert transformations in the geocentric domain: European Petroleum Survey Group (EPSG) method 1032 (Coordinate Frame
// rotation) and method 1033 (Position Vector transformation), created from parameters (math transform factory, Well-Known
// Text and catalogue operations) and compared with the formulas of the EPSG Guidance Note 7-2. Methods 9606 and 9607 (the
// geographic 2D domain) are checked as regression.

#include "TestBase.h"
#include "../crskit/CoordinateTransformations/CoordinateOperation.h"

#include <format>
#include <string>
#include <vector>

using namespace CrsKit;
using namespace CrsKit::CoordinateTransformations;

namespace
{
	constexpr double kArcSecondsPerDegree = 3600.0;

	// Translations in metres, rotations in arc-seconds, scale difference in parts per million.
	struct HelmertParameters
	{
		double tx, ty, tz, rx, ry, rz, scaleDifference;
	};

	enum class Convention { PositionVector, CoordinateFrame };

	constexpr char const* kPositionVectorName = "position_vector_transformation";
	constexpr char const* kCoordinateFrameName = "coordinate_frame_rotation";

	auto GetMathTransformName(Convention convention) -> char const*
	{
		return Convention::PositionVector == convention ? kPositionVectorName : kCoordinateFrameName;
	}

	// The rotation parameters of the math transforms are in degrees.
	auto CreateMathTransformParameterValues(HelmertParameters const& h) -> std::vector<std::pair<char const*, double>>
	{
		return {
			{ "x_axis_translation", h.tx }, { "y_axis_translation", h.ty }, { "z_axis_translation", h.tz },
			{ "x_axis_rotation", h.rx / kArcSecondsPerDegree },
			{ "y_axis_rotation", h.ry / kArcSecondsPerDegree },
			{ "z_axis_rotation", h.rz / kArcSecondsPerDegree },
			{ "scale_difference", h.scaleDifference } };
	}

	auto CreateMathTransformParameters(HelmertParameters const& h) -> std::vector<Parameter>
	{
		std::vector<Parameter> parameters;
		for (auto const& [name, value] : CreateMathTransformParameterValues(h))
			parameters.emplace_back(name, value);
		return parameters;
	}

	auto CreateParamMtWkt(Convention convention, HelmertParameters const& h) -> std::string
	{
		auto wkt = std::format("PARAM_MT[\"{}\"", GetMathTransformName(convention));
		for (auto const& [name, value] : CreateMathTransformParameterValues(h))
			wkt += std::format(", PARAMETER[\"{}\", {:.17g}]", name, value);
		return wkt + "]";
	}

	// (X, Y, Z) -> M R (X, Y, Z) + t of the Guidance Note 7-2, with the rotation matrix
	// [1 -s*rz s*ry; s*rz 1 -s*rx; -s*ry s*rx 1] and s = +1 for Position Vector, -1 for Coordinate Frame.
	auto CalculateExpectedGeocentricCoordinates(Convention convention, HelmertParameters const& h, std::vector<double> const& p) -> std::vector<double>
	{
		constexpr double radiansPerArcSecond = 3.14159265358979323846 / 648000.0;
		auto const s = Convention::PositionVector == convention ? 1.0 : -1.0;
		auto const rx = s * h.rx * radiansPerArcSecond;
		auto const ry = s * h.ry * radiansPerArcSecond;
		auto const rz = s * h.rz * radiansPerArcSecond;
		auto const m = 1.0 + h.scaleDifference * 1e-6;
		return {
			m * (p[0] - rz * p[1] + ry * p[2]) + h.tx,
			m * (rz * p[0] + p[1] - rx * p[2]) + h.ty,
			m * (-ry * p[0] + rx * p[1] + p[2]) + h.tz };
	}

	void ExpectNear(std::vector<double> const& expected, std::vector<double> const& actual, double tolerance)
	{
		ASSERT_EQ(expected.size(), actual.size());
		for (size_t componentIndex = 0; componentIndex < expected.size(); ++componentIndex)
			EXPECT_NEAR(expected[componentIndex], actual[componentIndex], tolerance) << "component " << componentIndex;
	}

	// Worked example of the EPSG database (WGS 72 to WGS 84, geocentric coordinates in metres, printed to 0.01 m). The
	// Coordinate Frame parameters differ from the Position Vector ones only in the sign of the rotation.
	constexpr HelmertParameters kExamplePositionVector{ 0.0, 0.0, 4.5, 0.0, 0.0, 0.554, 0.219 };
	constexpr HelmertParameters kExampleCoordinateFrame{ 0.0, 0.0, 4.5, 0.0, 0.0, -0.554, 0.219 };
	const std::vector<double> kExampleInput{ 3657660.66, 255768.55, 5201382.11 };
	const std::vector<double> kExampleOutput{ 3657660.78, 255778.43, 5201387.75 };
	constexpr double kExampleTolerance = 0.01;

	// Rotations of different magnitude on each axis, so that an axis taken from the wrong parameter changes the result.
	constexpr HelmertParameters kAllParameters{ 12.5, -7.25, 30.125, 1.1, -2.2, 3.3, 4.4 };
	const std::vector<double> kPoint{ 3800000.0, 4900000.0, 2500000.0 };

	auto CreateHelmertTransformFromParameters(Convention convention, HelmertParameters const& h) -> std::shared_ptr<IMathTransform>
	{
		return GetMathTransformFactory()->CreateParameterizedTransform(GetMathTransformName(convention), CreateMathTransformParameters(h));
	}

	auto CreateHelmertTransformFromWkt(Convention convention, HelmertParameters const& h) -> std::shared_ptr<IMathTransform>
	{
		return GetMathTransformFactory()->CreateFromWkt(CreateParamMtWkt(convention, h));
	}
}

TEST(HelmertGeocentricDomain, CoordinateFrameExampleFromParameters)
{
	ExpectNear(kExampleOutput, CreateHelmertTransformFromParameters(Convention::CoordinateFrame, kExampleCoordinateFrame)->Transform(kExampleInput), kExampleTolerance);
}

TEST(HelmertGeocentricDomain, PositionVectorExampleFromParameters)
{
	ExpectNear(kExampleOutput, CreateHelmertTransformFromParameters(Convention::PositionVector, kExamplePositionVector)->Transform(kExampleInput), kExampleTolerance);
}

TEST(HelmertGeocentricDomain, CoordinateFrameExampleFromWkt)
{
	ExpectNear(kExampleOutput, CreateHelmertTransformFromWkt(Convention::CoordinateFrame, kExampleCoordinateFrame)->Transform(kExampleInput), kExampleTolerance);
}

TEST(HelmertGeocentricDomain, PositionVectorExampleFromWkt)
{
	ExpectNear(kExampleOutput, CreateHelmertTransformFromWkt(Convention::PositionVector, kExamplePositionVector)->Transform(kExampleInput), kExampleTolerance);
}

// GetWkt writes the matrix of the transformation; reading it back gives the same transformation.
TEST(HelmertGeocentricDomain, GetWktRoundTripKeepsTheExampleResult)
{
	for (auto const convention : { Convention::PositionVector, Convention::CoordinateFrame })
	{
		auto const& h = Convention::PositionVector == convention ? kExamplePositionVector : kExampleCoordinateFrame;
		auto const original = CreateHelmertTransformFromParameters(convention, h);
		auto const reparsed = GetMathTransformFactory()->CreateFromWkt(original->GetWkt());
		ExpectNear(kExampleOutput, reparsed->Transform(kExampleInput), kExampleTolerance);
		ExpectNear(original->Transform(kPoint), reparsed->Transform(kPoint), 1e-9);
	}
}

// All seven parameters, with a different rotation on each axis, against the Guidance Note formula.
TEST(HelmertGeocentricDomain, AllSevenParametersAreUsed)
{
	for (auto const convention : { Convention::PositionVector, Convention::CoordinateFrame })
	{
		auto const expected = CalculateExpectedGeocentricCoordinates(convention, kAllParameters, kPoint);
		ExpectNear(expected, CreateHelmertTransformFromParameters(convention, kAllParameters)->Transform(kPoint), 1e-6);
		ExpectNear(expected, CreateHelmertTransformFromWkt(convention, kAllParameters)->Transform(kPoint), 1e-6);
	}
}

TEST(HelmertGeocentricDomain, TheTwoConventionsDifferOnlyInTheRotationSign)
{
	auto parametersWithNegatedRotations = kAllParameters;
	parametersWithNegatedRotations.rx = -parametersWithNegatedRotations.rx;
	parametersWithNegatedRotations.ry = -parametersWithNegatedRotations.ry;
	parametersWithNegatedRotations.rz = -parametersWithNegatedRotations.rz;
	ExpectNear(CreateHelmertTransformFromParameters(Convention::PositionVector, kAllParameters)->Transform(kPoint),
		CreateHelmertTransformFromParameters(Convention::CoordinateFrame, parametersWithNegatedRotations)->Transform(kPoint), 1e-6);
}

TEST(HelmertGeocentricDomain, InverseUndoesTheTransformation)
{
	for (auto const convention : { Convention::PositionVector, Convention::CoordinateFrame })
	{
		auto const transform = CreateHelmertTransformFromParameters(convention, kAllParameters);
		// The reverse negates the parameters (Guidance Note 7-2, July 2026 revision, section 4.3.3.2). For kPoint, kAllParameters and each convention, applying the forward transformation and then its reverse gives an error of at most 5e-3 m in each coordinate.
		ExpectNear(kPoint, transform->GetInverse()->Transform(transform->Transform(kPoint)), 5e-3);

		auto const fromWkt = CreateHelmertTransformFromWkt(convention, kAllParameters);
		ExpectNear(kPoint, fromWkt->GetInverse()->Transform(fromWkt->Transform(kPoint)), 5e-3);
	}
}

// Operation 7377 (ONGD14 to WGS 84 (1)) uses method 1032 and has non-zero rotations; values as catalogued (metres,
// arc-seconds, parts per million).
TEST(HelmertGeocentricDomain, CatalogueOperationOfCoordinateFrame)
{
	constexpr HelmertParameters operationParameters{ 0.819, -0.5762, -1.6446, 0.00378, 0.03317, -0.00318, 0.0693 };
	auto const transform = GetCoordinateTransformationAuthorityFactory()->CreateFromTransformationCode(7377)->GetMathTransform();
	auto const expected = CalculateExpectedGeocentricCoordinates(Convention::CoordinateFrame, operationParameters, kPoint);
	ExpectNear(expected, transform->Transform(kPoint), 1e-6);
	ExpectNear(kPoint, transform->GetInverse()->Transform(expected), 1e-6);

	// The sum of the absolute coordinate differences with and without rotations exceeds 0.01 m.
	auto const expectedCoordinatesWithoutRotations = CalculateExpectedGeocentricCoordinates(Convention::CoordinateFrame, { operationParameters.tx, operationParameters.ty, operationParameters.tz, 0, 0, 0, operationParameters.scaleDifference }, kPoint);
	EXPECT_GT(std::abs(expected[0] - expectedCoordinatesWithoutRotations[0]) + std::abs(expected[1] - expectedCoordinatesWithoutRotations[1]) + std::abs(expected[2] - expectedCoordinatesWithoutRotations[2]), 0.01);
}

// Operation 9145 (WGS 84 (Transit) to ITRF90 (1)) uses method 1033 and has non-zero rotations.
TEST(HelmertGeocentricDomain, CatalogueOperationOfPositionVector)
{
	constexpr HelmertParameters operationParameters{ -0.06, 0.517, 0.223, -0.0183, 0.0003, -0.007, 0.011 };
	auto const transform = GetCoordinateTransformationAuthorityFactory()->CreateFromTransformationCode(9145)->GetMathTransform();
	auto const expected = CalculateExpectedGeocentricCoordinates(Convention::PositionVector, operationParameters, kPoint);
	ExpectNear(expected, transform->Transform(kPoint), 1e-6);
	ExpectNear(kPoint, transform->GetInverse()->Transform(expected), 1e-6);

	auto const expectedCoordinatesWithoutRotations = CalculateExpectedGeocentricCoordinates(Convention::PositionVector, { operationParameters.tx, operationParameters.ty, operationParameters.tz, 0, 0, 0, operationParameters.scaleDifference }, kPoint);
	EXPECT_GT(std::abs(expected[0] - expectedCoordinatesWithoutRotations[0]) + std::abs(expected[1] - expectedCoordinatesWithoutRotations[1]) + std::abs(expected[2] - expectedCoordinatesWithoutRotations[2]), 0.01);
}

namespace
{
	auto TransformWithOperation(int sourceCoordinateSystemCode, int targetCoordinateSystemCode, int operationCode, std::vector<double> const& point) -> std::vector<double>
	{
		CoordinateTransformationOptions options;
		options.selectOperation = [operationCode](std::string const&, std::string const&, std::vector<CoordinateOperation> const&) { return operationCode; };
		auto const factory = GetCoordinateSystemAuthorityFactory();
		auto const transformation = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(
			factory->CreateCoordinateSystem(sourceCoordinateSystemCode), factory->CreateCoordinateSystem(targetCoordinateSystemCode), options);
		EXPECT_EQ(std::to_string(operationCode), transformation->GetAuthorityCode());
		return transformation->GetMathTransform()->Transform(point);
	}
}

// Tests for operations 1314 (method 9606) and 1665 (method 9607) compare transformed coordinates with fixed expected
// values.
TEST(HelmertGeocentricDomain, PositionVectorGeographic2DDomainKeepsItsResult)
{
	// Operation 1314, OSGB36 (EPSG 4277) to WGS 84 (EPSG 4326).
	auto const point = TransformWithOperation(4277, 4326, 1314, { 52.0, -1.0 });
	ASSERT_EQ(2u, point.size());
	EXPECT_NEAR(52.000439574451377, point[0], 1e-11);
	EXPECT_NEAR(-1.0015262257828017, point[1], 1e-11);
}

TEST(HelmertGeocentricDomain, CoordinateFrameGeographic2DDomainKeepsItsResult)
{
	// Operation 1665, AGD66 (EPSG 4202) to WGS 84 (EPSG 4326).
	auto const point = TransformWithOperation(4202, 4326, 1665, { -33.0, 151.0 });
	ASSERT_EQ(2u, point.size());
	EXPECT_NEAR(-32.998425911625873, point[0], 1e-11);
	EXPECT_NEAR(151.00114122059804, point[1], 1e-11);
}

// Scale difference in parts per billion (unit EPSG:1028): the math transforms take parts per million, so the catalogue value
// is divided by 1000. The tests convert the catalogue scale differences to parts per million
// and calculate the expected coordinates using the Helmert formula.
namespace
{
	constexpr double kDegreesToRadians = 3.14159265358979323846 / 180.0;

	// Geocentric coordinates (X, Y, Z) in metres of (latitude, longitude) in degrees at ellipsoidal height 0.
	auto CalculateGeocentricCoordinates(double semiMajorAxis, double inverseFlattening, std::vector<double> const& latitudeLongitude) -> std::vector<double>
	{
		auto const eccentricitySquared = 2.0 / inverseFlattening - 1.0 / (inverseFlattening * inverseFlattening);
		auto const latitude = latitudeLongitude[0] * kDegreesToRadians;
		auto const longitude = latitudeLongitude[1] * kDegreesToRadians;
		auto const primeVerticalRadiusOfCurvature = semiMajorAxis / std::sqrt(1.0 - eccentricitySquared * std::sin(latitude) * std::sin(latitude));
		return { primeVerticalRadiusOfCurvature * std::cos(latitude) * std::cos(longitude), primeVerticalRadiusOfCurvature * std::cos(latitude) * std::sin(longitude), primeVerticalRadiusOfCurvature * (1.0 - eccentricitySquared) * std::sin(latitude) };
	}

	// Calculates latitude and longitude in degrees from geocentric coordinates; stops after 20 iterations or when the latitude
	// changes by less than 1e-15 radians.
	auto CalculateLatitudeLongitude(double semiMajorAxis, double inverseFlattening, std::vector<double> const& xyz) -> std::vector<double>
	{
		auto const eccentricitySquared = 2.0 / inverseFlattening - 1.0 / (inverseFlattening * inverseFlattening);
		auto const distanceFromPolarAxis = std::hypot(xyz[0], xyz[1]);
		auto latitude = std::atan2(xyz[2], distanceFromPolarAxis * (1.0 - eccentricitySquared));
		for (auto iteration = 0; iteration < 20; ++iteration)
		{
			auto const primeVerticalRadiusOfCurvature = semiMajorAxis / std::sqrt(1.0 - eccentricitySquared * std::sin(latitude) * std::sin(latitude));
			auto const nextLatitude = std::atan2(xyz[2] + eccentricitySquared * primeVerticalRadiusOfCurvature * std::sin(latitude), distanceFromPolarAxis);
			auto const absoluteLatitudeChange = std::abs(nextLatitude - latitude);
			latitude = nextLatitude;
			if (absoluteLatitudeChange < 1e-15)
				break;
		}
		return { latitude / kDegreesToRadians, std::atan2(xyz[1], xyz[0]) / kDegreesToRadians };
	}
}

// Operation 8048 (GDA94 to GDA2020 (1)) uses method 9607 with the scale difference -9.994 parts per billion. The other
// catalogue values are 61.55 mm, -10.87 mm, -40.19 mm and -39.4924, -32.7221, -32.8979 milliarc-seconds.
TEST(HelmertGeocentricDomain, CoordinateFrameGeographic2DDomainScaleDifferenceInPartsPerBillion)
{
	constexpr HelmertParameters operationParameters{ 0.06155, -0.01087, -0.04019, -0.0394924, -0.0327221, -0.0328979, -9.994 / 1000.0 };
	constexpr double semiMajorAxis = 6378137.0;
	constexpr double inverseFlattening = 298.257222101;

	std::vector<double> const input{ -33.0, 151.0 };
	auto const expectedGeocentric = CalculateExpectedGeocentricCoordinates(Convention::CoordinateFrame, operationParameters, CalculateGeocentricCoordinates(semiMajorAxis, inverseFlattening, input));
	auto const expected = CalculateLatitudeLongitude(semiMajorAxis, inverseFlattening, expectedGeocentric);

	auto const point = TransformWithOperation(4283, 7844, 8048, input);
	ASSERT_EQ(2u, point.size());
	EXPECT_NEAR(expected[0], point[0], 1e-10);
	EXPECT_NEAR(expected[1], point[1], 1e-10);
}

// Operation 9020 (ITRF88 to ITRF89 (1)) uses method 1033 with the scale difference -3.0 parts per billion. The other
// catalogue values are 0.5, 3.6, 2.4 cm and -0.1, 0, 0 milliarc-seconds.
TEST(HelmertGeocentricDomain, PositionVectorGeocentricDomainScaleDifferenceInPartsPerBillion)
{
	constexpr HelmertParameters operationParameters{ 0.005, 0.036, 0.024, -0.1 / 1000.0, 0.0, 0.0, -3.0 / 1000.0 };
	auto const transform = GetCoordinateTransformationAuthorityFactory()->CreateFromTransformationCode(9020)->GetMathTransform();
	auto const expected = CalculateExpectedGeocentricCoordinates(Convention::PositionVector, operationParameters, kPoint);
	ExpectNear(expected, transform->Transform(kPoint), 1e-6);
	ExpectNear(kPoint, transform->GetInverse()->Transform(expected), 1e-6);
}

// Operation 9960 (WGS 84 (Transit) to WGS 84 (G730) (1)) uses method 1032 with the scale difference 10.7 parts per billion.
// The other catalogue values are -58, 521, 239 mm and 18.3, -0.3, 7 milliarc-seconds.
TEST(HelmertGeocentricDomain, CoordinateFrameGeocentricDomainScaleDifferenceInPartsPerBillion)
{
	constexpr HelmertParameters operationParameters{ -0.058, 0.521, 0.239, 0.0183, -0.0003, 0.007, 10.7 / 1000.0 };
	auto const transform = GetCoordinateTransformationAuthorityFactory()->CreateFromTransformationCode(9960)->GetMathTransform();
	auto const expected = CalculateExpectedGeocentricCoordinates(Convention::CoordinateFrame, operationParameters, kPoint);
	ExpectNear(expected, transform->Transform(kPoint), 1e-6);
	ExpectNear(kPoint, transform->GetInverse()->Transform(expected), 1e-6);
}

// The provider returns the scale difference (the seventh value) in parts per million: parts per billion are divided by
// 1000 and parts per million are returned as catalogued, as are the three values catalogued in unity (operations 1471,
// 1508 and 1534) that are parts per million.
TEST(HelmertGeocentricDomain, ProviderReturnsTheScaleDifferenceInPartsPerMillion)
{
	auto const& provider = GetCurrentEnvironment()->Provider;
	EXPECT_NEAR(-0.009994, std::get<double>(provider->GetTransformationParameters(8048, 9607)[6]), 1e-15);
	EXPECT_NEAR(-0.003, std::get<double>(provider->GetTransformationParameters(9020, 1033)[6]), 1e-15);
	EXPECT_NEAR(0.0107, std::get<double>(provider->GetTransformationParameters(9960, 1032)[6]), 1e-15);
	EXPECT_EQ(-2.955, std::get<double>(provider->GetTransformationParameters(1665, 9607)[6]));
	EXPECT_EQ(-20.489, std::get<double>(provider->GetTransformationParameters(1314, 9606)[6]));
	EXPECT_EQ(5.66, std::get<double>(provider->GetTransformationParameters(1508, 9607)[6]));
}
