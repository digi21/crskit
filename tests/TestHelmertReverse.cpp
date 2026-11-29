// Reverse of the Position Vector (1033), Coordinate Frame (1032) and Molodensky-Badekas transforms: IOGP 373-7-2 (Guidance Note 7-2),
// July 2026 revision, sections 4.3.2 and 4.3.3. The reverse is the forward formula with the signs of the translations, rotations and
// scale difference changed and the evaluation point unchanged; it is not the exact inverse of the matrix of the forward formula.

#include <cmath>
#include <string>
#include <vector>

#include "TestBase.h"

using namespace CrsKit;
using namespace TestCrsKit;

namespace
{
	struct Method
	{
		char const* name;
		bool hasEvaluationPoint;
	};

	constexpr Method kMethods[]{ { "position_vector_transformation", false }, { "coordinate_frame_rotation", false }, { "molodensky_badekas", true } };

	// Translations in metres, rotations in degrees, scale difference in parts per million, evaluation point in metres.
	constexpr double kTranslations[]{ 446.448, -125.157, 542.06 };
	constexpr double kRotations[]{ 0.15 / 3600.0, 0.247 / 3600.0, 0.842 / 3600.0 };
	constexpr double kScaleDifference = -20.489;
	constexpr double kEvaluationPoint[]{ 3903453.148, 368135.313, 5012970.306 };

	const std::vector<double> kPoint{ 3800000.0, 4900000.0, 2500000.0 };

	auto CreateParameters(Method const& method, double sign) -> std::vector<Parameter>
	{
		std::vector<Parameter> parameters{
			{ "x_axis_translation", sign * kTranslations[0] }, { "y_axis_translation", sign * kTranslations[1] }, { "z_axis_translation", sign * kTranslations[2] },
			{ "x_axis_rotation", sign * kRotations[0] }, { "y_axis_rotation", sign * kRotations[1] }, { "z_axis_rotation", sign * kRotations[2] },
			{ "scale_difference", sign * kScaleDifference } };
		if (method.hasEvaluationPoint)
		{
			parameters.push_back({ "ordinate_1_of_evaluation_point", kEvaluationPoint[0] });
			parameters.push_back({ "ordinate_2_of_evaluation_point", kEvaluationPoint[1] });
			parameters.push_back({ "ordinate_3_of_evaluation_point", kEvaluationPoint[2] });
		}
		return parameters;
	}

	auto CreateTransform(Method const& method, double sign) -> MathTransform
	{
		return GetMathTransformFactory()->CreateParameterizedTransform(method.name, CreateParameters(method, sign));
	}

	void ExpectEqual(std::vector<double> const& expected, std::vector<double> const& actual, std::string const& description)
	{
		ASSERT_EQ(expected.size(), actual.size()) << description;
		for (size_t componentIndex = 0; componentIndex < expected.size(); ++componentIndex)
			EXPECT_EQ(expected[componentIndex], actual[componentIndex]) << description << ", component " << componentIndex;
	}

	auto CalculateDistance(std::vector<double> const& first, std::vector<double> const& second) -> double
	{
		return std::hypot(first[0] - second[0], first[1] - second[1], first[2] - second[2]);
	}
}

// The reverse has the parameters of the forward transform with the signs of the translations, rotations and scale difference changed.
TEST(HelmertReverse, ReverseIsTheForwardFormulaWithTheSignsChanged)
{
	for (auto const& method : kMethods)
	{
		auto const forward = CreateTransform(method, 1.0);
		auto const withChangedSigns = CreateTransform(method, -1.0);
		ExpectEqual(withChangedSigns->Transform(kPoint), forward->GetInverse()->Transform(kPoint), method.name);
	}
}

// The reverse of the reverse has the original parameters, exactly.
TEST(HelmertReverse, ReverseOfTheReverseHasTheOriginalParameters)
{
	for (auto const& method : kMethods)
	{
		auto const forward = CreateTransform(method, 1.0);
		auto const reverseOfReverse = forward->GetInverse()->GetInverse();
		EXPECT_EQ(forward->GetWkt(), reverseOfReverse->GetWkt()) << method.name;
		ExpectEqual(forward->Transform(kPoint), reverseOfReverse->Transform(kPoint), method.name);
	}
}

// For kPoint and the parameters used by kMethods, applying each transformation followed by its reverse produces a Euclidean position error greater than 1e-6 m and less than 0.02 m.
TEST(HelmertReverse, RoundTripMisclosureIsNotZeroAndIsBelowTwoCentimetres)
{
	for (auto const& method : kMethods)
	{
		auto const forward = CreateTransform(method, 1.0);
		auto const misclosure = CalculateDistance(kPoint, forward->GetInverse()->Transform(forward->Transform(kPoint)));
		EXPECT_GT(misclosure, 1e-6) << method.name;
		EXPECT_LT(misclosure, 0.02) << method.name;
	}
}

// Parsing the Well-Known Text (WKT) produced by GetWkt preserves the results of the transformation and of its reverse; parsing INVERSE_MT containing the forward transformation produces its reverse.
TEST(HelmertReverse, WktOfTheTransformAndOfItsReverseRoundTrips)
{
	for (auto const& method : kMethods)
	{
		auto const forward = CreateTransform(method, 1.0);
		auto const reverse = forward->GetInverse();

		auto const reparsedForward = GetMathTransformFactory()->CreateFromWkt(forward->GetWkt());
		ExpectEqual(forward->Transform(kPoint), reparsedForward->Transform(kPoint), method.name);

		auto const reparsedReverse = GetMathTransformFactory()->CreateFromWkt(reverse->GetWkt());
		ExpectEqual(reverse->Transform(kPoint), reparsedReverse->Transform(kPoint), method.name);
		ExpectEqual(forward->Transform(kPoint), reparsedReverse->GetInverse()->Transform(kPoint), method.name);
		EXPECT_EQ(forward->GetWkt(), reparsedReverse->GetInverse()->GetWkt()) << method.name;

		auto const fromInverseMt = GetMathTransformFactory()->CreateFromWkt("INVERSE_MT[" + forward->GetWkt() + "]");
		ExpectEqual(reverse->Transform(kPoint), fromInverseMt->Transform(kPoint), method.name);
	}
}

// A concatenation of the transform and its reverse is not an identity: it applies both formulas.
TEST(HelmertReverse, ConcatenationOfTheTransformAndItsReverseIsNotSimplified)
{
	for (auto const& method : kMethods)
	{
		auto const forward = CreateTransform(method, 1.0);
		auto const concatenation = GetMathTransformFactory()->CreateConcatenatedTransform({ forward, forward->GetInverse() });
		EXPECT_FALSE(concatenation->GetIsIdentity()) << method.name;
		ExpectEqual(forward->GetInverse()->Transform(forward->Transform(kPoint)), concatenation->Transform(kPoint), method.name);
		EXPECT_GT(CalculateDistance(kPoint, concatenation->Transform(kPoint)), 1e-6) << method.name;
	}
}

// Parsing INVERSE_MT for each method in kMethods produces the same results as negating its translations, rotations and scale difference while preserving the evaluation point.
TEST(HelmertReverse, InverseMtOfTheParameterizedTransformChangesTheSigns)
{
	for (auto const& method : kMethods)
	{
		auto const forward = CreateTransform(method, 1.0);
		auto const fromInverseMt = GetMathTransformFactory()->CreateFromWkt("INVERSE_MT[" + forward->GetWkt() + "]");
		ExpectEqual(CreateTransform(method, -1.0)->Transform(kPoint), fromInverseMt->Transform(kPoint), method.name);
	}
}

// Operations 1588 (ED50 to ETRS89) and 1311 (ED50 to WGS 84) are Position Vector transformations of the geographic 2D domain: the
// transform built for the reverse direction has the parameters of the operation with the signs changed.
TEST(HelmertReverse, CataloguePositionVectorReverseWktContainsNegatedXTranslation)
{
	struct Case
	{
		int targetCode;
		int operationCode;
		char const* expectedForwardXTranslationWkt;
		char const* expectedReverseXTranslationWkt;
	};
	for (auto const& [targetCode, operationCode, expectedForwardXTranslationWkt, expectedReverseXTranslationWkt] : { Case{ 4258, 1588, "\"x_axis_translation\", -116.64", "\"x_axis_translation\", 116.64" },
		Case{ 4326, 1311, "\"x_axis_translation\", -89.5", "\"x_axis_translation\", 89.5" } })
	{
		auto const [forwardTransform, reverseTransform] = BuildDirectInverseWithOperation(
			GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(4230), GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(targetCode), operationCode);
		auto const forwardWkt = forwardTransform->GetWkt();
		auto const reverseWkt = reverseTransform->GetWkt();
		EXPECT_NE(std::string::npos, forwardWkt.find(expectedForwardXTranslationWkt)) << operationCode << ": " << forwardWkt;
		EXPECT_EQ(std::string::npos, forwardWkt.find(expectedReverseXTranslationWkt)) << operationCode << ": " << forwardWkt;
		EXPECT_NE(std::string::npos, reverseWkt.find(expectedReverseXTranslationWkt)) << operationCode << ": " << reverseWkt;
		EXPECT_EQ(std::string::npos, reverseWkt.find(expectedForwardXTranslationWkt)) << operationCode << ": " << reverseWkt;
	}
}
