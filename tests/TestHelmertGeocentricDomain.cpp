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
		ExpectNear(kPoint, transform->GetInverse()->Transform(transform->Transform(kPoint)), 1e-6);

		auto const fromWkt = CreateHelmertTransformFromWkt(convention, kAllParameters);
		ExpectNear(kPoint, fromWkt->GetInverse()->Transform(fromWkt->Transform(kPoint)), 1e-6);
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
