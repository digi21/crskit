// INVERSE_MT over the math transforms built on Affine (geocentric translations, Position Vector, Coordinate Frame and the
// generic Affine): the transform created from the Well-Known Text applies the inverse of the matrix.

#include "TestBase.h"

#include <format>
#include <string>
#include <vector>

using namespace CrsKit;
using namespace CrsKit::CoordinateTransformations;

namespace
{
	// Translations in metres, rotations in degrees, scale difference in parts per million.
	constexpr char const* kHelmertParameters =
		"PARAMETER[\"x_axis_translation\", 12.5], PARAMETER[\"y_axis_translation\", -7.25], PARAMETER[\"z_axis_translation\", 30.125], "
		"PARAMETER[\"x_axis_rotation\", 0.0003], PARAMETER[\"y_axis_rotation\", -0.0006], PARAMETER[\"z_axis_rotation\", 0.0009], "
		"PARAMETER[\"scale_difference\", 4.4]";

	const std::vector<double> kPoint{ 3800000.0, 4900000.0, 2500000.0 };

	auto CreateParamMtWkt(std::string const& methodName) -> std::string
	{
		return std::format("PARAM_MT[\"{}\", {}]", methodName, kHelmertParameters);
	}

	auto CreateInverseMtWkt(std::string const& methodName) -> std::string
	{
		return "INVERSE_MT[" + CreateParamMtWkt(methodName) + "]";
	}

	void ExpectNear(std::vector<double> const& expected, std::vector<double> const& actual, double tolerance)
	{
		ASSERT_EQ(expected.size(), actual.size());
		for (size_t componentIndex = 0; componentIndex < expected.size(); ++componentIndex)
			EXPECT_NEAR(expected[componentIndex], actual[componentIndex], tolerance) << "component " << componentIndex;
	}

	const std::vector<std::string> kRotationMethodNames{ "position_vector_transformation", "coordinate_frame_rotation" };
}

TEST(AffineInverse, InverseMtUndoesTheForwardTransformOfTheRotationMethods)
{
	for (auto const& methodName : kRotationMethodNames)
	{
		auto const forward = GetMathTransformFactory()->CreateFromWkt(CreateParamMtWkt(methodName));
		auto const inverse = GetMathTransformFactory()->CreateFromWkt(CreateInverseMtWkt(methodName));
		auto const transformed = forward->Transform(kPoint);
		ASSERT_GT(std::abs(transformed[0] - kPoint[0]), 1.0) << methodName;
		// The reverse negates the parameters (Guidance Note 7-2, July 2026 revision, section 4.3.3.2). For kPoint and each method in kRotationMethodNames, applying forward and then inverse gives an error of at most 5e-3 m in each coordinate.
		ExpectNear(kPoint, inverse->Transform(transformed), 5e-3);
		ExpectNear(forward->GetInverse()->Transform(transformed), inverse->Transform(transformed), 1e-6);
	}
}

TEST(AffineInverse, InverseMtOfGeocentricTranslationsSubtractsTheTranslations)
{
	auto const inverse = GetMathTransformFactory()->CreateFromWkt(
		"INVERSE_MT[PARAM_MT[\"geocentric_translations\", PARAMETER[\"x_axis_translation\", 12.5], PARAMETER[\"y_axis_translation\", -7.25], PARAMETER[\"z_axis_translation\", 30.125]]]");
	ExpectNear({ kPoint[0] - 12.5, kPoint[1] + 7.25, kPoint[2] - 30.125 }, inverse->Transform(kPoint), 1e-9);
}

TEST(AffineInverse, InverseMtOfTheGenericAffineAppliesTheInverseMatrix)
{
	// The forward matrix maps (x, y) to (2 * x + 1, 4 * y - 3).
	auto const inverse = GetMathTransformFactory()->CreateFromWkt(
		"INVERSE_MT[PARAM_MT[\"Affine\", PARAMETER[\"num_row\", 3], PARAMETER[\"num_col\", 3], "
		"PARAMETER[\"elt_0_0\", 2], PARAMETER[\"elt_0_1\", 0], PARAMETER[\"elt_0_2\", 1], "
		"PARAMETER[\"elt_1_0\", 0], PARAMETER[\"elt_1_1\", 4], PARAMETER[\"elt_1_2\", -3], "
		"PARAMETER[\"elt_2_0\", 0], PARAMETER[\"elt_2_1\", 0], PARAMETER[\"elt_2_2\", 1]]]");
	ExpectNear({ 5.0, 2.0 }, inverse->Transform({ 11.0, 5.0 }), 1e-12);
}

TEST(AffineInverse, InverseOfTheInverseIsTheForwardTransform)
{
	for (auto const& methodName : kRotationMethodNames)
	{
		auto const forward = GetMathTransformFactory()->CreateFromWkt(CreateParamMtWkt(methodName));
		auto const inverse = GetMathTransformFactory()->CreateFromWkt(CreateInverseMtWkt(methodName));
		ExpectNear(forward->Transform(kPoint), inverse->GetInverse()->Transform(kPoint), 1e-6);
	}
}

// Parsing the WKT returned by GetWkt creates a transform that applies the same matrix.
TEST(AffineInverse, GetWktOfTheInverseParsesToAnEquivalentTransform)
{
	for (auto const& methodName : kRotationMethodNames)
	{
		auto const inverse = GetMathTransformFactory()->CreateFromWkt(CreateInverseMtWkt(methodName));
		auto const reparsed = GetMathTransformFactory()->CreateFromWkt(inverse->GetWkt());
		ExpectNear(inverse->Transform(kPoint), reparsed->Transform(kPoint), 1e-9);

		auto const forward = GetMathTransformFactory()->CreateFromWkt(CreateParamMtWkt(methodName));
		// The reverse negates the parameters (Guidance Note 7-2, July 2026 revision, section 4.3.3.2). For kPoint and each method in kRotationMethodNames, applying forward and then reparsed gives an error of at most 5e-3 m in each coordinate.
		ExpectNear(kPoint, reparsed->Transform(forward->Transform(kPoint)), 5e-3);
	}
}

TEST(AffineInverse, ForwardWktPreservesResultsAndInverseRestoresInputPoint)
{
	for (auto const& methodName : kRotationMethodNames)
	{
		auto const forward = GetMathTransformFactory()->CreateFromWkt(CreateParamMtWkt(methodName));
		auto const reparsed = GetMathTransformFactory()->CreateFromWkt(forward->GetWkt());
		ExpectNear(forward->Transform(kPoint), reparsed->Transform(kPoint), 1e-9);
		// The reverse negates the parameters (Guidance Note 7-2, July 2026 revision, section 4.3.3.2). For kPoint and each method in kRotationMethodNames, applying forward and then forward->GetInverse() gives an error of at most 5e-3 m in each coordinate.
		ExpectNear(kPoint, forward->GetInverse()->Transform(forward->Transform(kPoint)), 5e-3);
	}
}

TEST(AffineInverse, InverseMtOfANonSquareAffineThrows)
{
	EXPECT_THROW((void)GetMathTransformFactory()->CreateFromWkt(
		"INVERSE_MT[PARAM_MT[\"Affine\", PARAMETER[\"num_row\", 3], PARAMETER[\"num_col\", 4], "
		"PARAMETER[\"elt_0_0\", 1], PARAMETER[\"elt_0_1\", 0], PARAMETER[\"elt_0_2\", 0], PARAMETER[\"elt_0_3\", 0], "
		"PARAMETER[\"elt_1_0\", 0], PARAMETER[\"elt_1_1\", 1], PARAMETER[\"elt_1_2\", 0], PARAMETER[\"elt_1_3\", 0], "
		"PARAMETER[\"elt_2_0\", 0], PARAMETER[\"elt_2_1\", 0], PARAMETER[\"elt_2_2\", 0], PARAMETER[\"elt_2_3\", 1]]]"), std::runtime_error);
}

namespace
{
	// The matrix rows (1, 2, 0), (2, 4, 0), (0, 0, 1) have determinant 0: the second row is twice the first.
	constexpr char const* kSingularAffineWkt =
		"PARAM_MT[\"Affine\", PARAMETER[\"num_row\", 3], PARAMETER[\"num_col\", 3], "
		"PARAMETER[\"elt_0_0\", 1], PARAMETER[\"elt_0_1\", 2], PARAMETER[\"elt_0_2\", 0], "
		"PARAMETER[\"elt_1_0\", 2], PARAMETER[\"elt_1_1\", 4], PARAMETER[\"elt_1_2\", 0], "
		"PARAMETER[\"elt_2_0\", 0], PARAMETER[\"elt_2_1\", 0], PARAMETER[\"elt_2_2\", 1]]";
}

TEST(AffineInverse, InverseMtOfASingularAffineThrows)
{
	EXPECT_THROW((void)GetMathTransformFactory()->CreateFromWkt(std::string{ "INVERSE_MT[" } + kSingularAffineWkt + "]"), OperationNotSupportedException);
}

TEST(AffineInverse, InverseMtOfAConcatMtWithASingularAffineThrows)
{
	EXPECT_THROW((void)GetMathTransformFactory()->CreateFromWkt(std::string{ "INVERSE_MT[CONCAT_MT[" } + kSingularAffineWkt + "," + kSingularAffineWkt + "]]"), OperationNotSupportedException);
}

TEST(AffineInverse, GetInverseOfASingularAffineThrows)
{
	auto const forward = GetMathTransformFactory()->CreateFromWkt(kSingularAffineWkt);
	EXPECT_THROW((void)forward->GetInverse(), OperationNotSupportedException);
}

TEST(AffineInverse, GetInverseOfAnAffineWithAZeroRowThrows)
{
	auto const forward = GetMathTransformFactory()->CreateFromWkt(
		"PARAM_MT[\"Affine\", PARAMETER[\"num_row\", 3], PARAMETER[\"num_col\", 3], "
		"PARAMETER[\"elt_0_0\", 1], PARAMETER[\"elt_0_1\", 0], PARAMETER[\"elt_0_2\", 0], "
		"PARAMETER[\"elt_1_0\", 0], PARAMETER[\"elt_1_1\", 0], PARAMETER[\"elt_1_2\", 0], "
		"PARAMETER[\"elt_2_0\", 0], PARAMETER[\"elt_2_1\", 0], PARAMETER[\"elt_2_2\", 1]]");
	EXPECT_THROW((void)forward->GetInverse(), OperationNotSupportedException);
}

// A scale of 1e-9 with a translation of 5e6 is regular: the pivot is small only relative to the translation column.
TEST(AffineInverse, InverseMtOfAffineWithScale1eMinus9AndTranslation5e6Inverts)
{
	auto const inverse = GetMathTransformFactory()->CreateFromWkt(
		"INVERSE_MT[PARAM_MT[\"Affine\", PARAMETER[\"num_row\", 3], PARAMETER[\"num_col\", 3], "
		"PARAMETER[\"elt_0_0\", 1e-9], PARAMETER[\"elt_0_1\", 0], PARAMETER[\"elt_0_2\", 5e6], "
		"PARAMETER[\"elt_1_0\", 0], PARAMETER[\"elt_1_1\", 1e-9], PARAMETER[\"elt_1_2\", 5e6], "
		"PARAMETER[\"elt_2_0\", 0], PARAMETER[\"elt_2_1\", 0], PARAMETER[\"elt_2_2\", 1]]]");
	auto const result = inverse->Transform({ 5e6 + 3, 5e6 + 4 });
	EXPECT_NEAR(3e9, result[0], 10.0);
	EXPECT_NEAR(4e9, result[1], 10.0);
}