// These tests check that INVERSE_MT reverses CONCAT_MT child order, inverts the PASSTHROUGH_MT child transform, and
// cancels a nested INVERSE_MT.

#include "TestBase.h"

#include <string>
#include <vector>

using namespace CrsKit;
using namespace CrsKit::CoordinateTransformations;

namespace
{
	// (x, y, z) -> (x + 10, y, z).
	constexpr char const* kTranslateX =
		"PARAM_MT[\"geocentric_translations\", PARAMETER[\"x_axis_translation\", 10], PARAMETER[\"y_axis_translation\", 0], "
		"PARAMETER[\"z_axis_translation\", 0]]";

	// (x, y, z) -> (2 * x, y, z).
	constexpr char const* kScaleX =
		"PARAM_MT[\"Affine\", PARAMETER[\"num_row\", 4], PARAMETER[\"num_col\", 4], "
		"PARAMETER[\"elt_0_0\", 2], PARAMETER[\"elt_0_1\", 0], PARAMETER[\"elt_0_2\", 0], PARAMETER[\"elt_0_3\", 0], "
		"PARAMETER[\"elt_1_0\", 0], PARAMETER[\"elt_1_1\", 1], PARAMETER[\"elt_1_2\", 0], PARAMETER[\"elt_1_3\", 0], "
		"PARAMETER[\"elt_2_0\", 0], PARAMETER[\"elt_2_1\", 0], PARAMETER[\"elt_2_2\", 1], PARAMETER[\"elt_2_3\", 0], "
		"PARAMETER[\"elt_3_0\", 0], PARAMETER[\"elt_3_1\", 0], PARAMETER[\"elt_3_2\", 0], PARAMETER[\"elt_3_3\", 1]]";

	// (x, y, z) -> (y, x, z).
	constexpr char const* kSwapXy =
		"PARAM_MT[\"Affine\", PARAMETER[\"num_row\", 4], PARAMETER[\"num_col\", 4], "
		"PARAMETER[\"elt_0_0\", 0], PARAMETER[\"elt_0_1\", 1], PARAMETER[\"elt_0_2\", 0], PARAMETER[\"elt_0_3\", 0], "
		"PARAMETER[\"elt_1_0\", 1], PARAMETER[\"elt_1_1\", 0], PARAMETER[\"elt_1_2\", 0], PARAMETER[\"elt_1_3\", 0], "
		"PARAMETER[\"elt_2_0\", 0], PARAMETER[\"elt_2_1\", 0], PARAMETER[\"elt_2_2\", 1], PARAMETER[\"elt_2_3\", 0], "
		"PARAMETER[\"elt_3_0\", 0], PARAMETER[\"elt_3_1\", 0], PARAMETER[\"elt_3_2\", 0], PARAMETER[\"elt_3_3\", 1]]";

	// x -> 2 * x + 3.
	constexpr char const* kScaleAndShift1D =
		"PARAM_MT[\"Affine\", PARAMETER[\"num_row\", 2], PARAMETER[\"num_col\", 2], "
		"PARAMETER[\"elt_0_0\", 2], PARAMETER[\"elt_0_1\", 3], PARAMETER[\"elt_1_0\", 0], PARAMETER[\"elt_1_1\", 1]]";

	// x -> x + 100.
	constexpr char const* kShift1D =
		"PARAM_MT[\"Affine\", PARAMETER[\"num_row\", 2], PARAMETER[\"num_col\", 2], "
		"PARAMETER[\"elt_0_0\", 1], PARAMETER[\"elt_0_1\", 100], PARAMETER[\"elt_1_0\", 0], PARAMETER[\"elt_1_1\", 1]]";

	auto CreateTransformFromWkt(std::string const& wkt) -> std::shared_ptr<IMathTransform>
	{
		return GetMathTransformFactory()->CreateFromWkt(wkt);
	}

	auto CreateConcatenatedTransformWkt(std::vector<std::string> const& children) -> std::string
	{
		std::string wkt{ "CONCAT_MT[" };
		for (auto childIndex = 0u; childIndex < children.size(); ++childIndex)
			wkt += (0 == childIndex ? "" : ",") + children[childIndex];
		return wkt + "]";
	}

	auto CreateInverseTransformWkt(std::string const& wkt) -> std::string
	{
		return "INVERSE_MT[" + wkt + "]";
	}

	void ExpectNear(std::vector<double> const& expected, std::vector<double> const& actual, double tolerance = 1e-12)
	{
		ASSERT_EQ(expected.size(), actual.size());
		for (size_t componentIndex = 0; componentIndex < expected.size(); ++componentIndex)
			EXPECT_NEAR(expected[componentIndex], actual[componentIndex], tolerance) << "component " << componentIndex;
	}

	const std::vector<double> kPoint{ 1.0, 2.0, 3.0 };
}

TEST(InverseComposition, InverseMtOfConcatMtAppliesTheInversesInReverseOrder)
{
	auto const forward = CreateTransformFromWkt(CreateConcatenatedTransformWkt({ kTranslateX, kScaleX }));
	auto const transformed = forward->Transform(kPoint);
	ExpectNear({ 22.0, 2.0, 3.0 }, transformed);

	auto const inverse = CreateTransformFromWkt(CreateInverseTransformWkt(CreateConcatenatedTransformWkt({ kTranslateX, kScaleX })));
	ExpectNear(kPoint, inverse->Transform(transformed));
	ExpectNear(forward->GetInverse()->Transform(transformed), inverse->Transform(transformed));
}

TEST(InverseComposition, InverseMtOfConcatMtOfThreeTransformsAppliesTheInversesInReverseOrder)
{
	auto const forward = CreateTransformFromWkt(CreateConcatenatedTransformWkt({ kTranslateX, kScaleX, kSwapXy }));
	auto const transformed = forward->Transform(kPoint);
	ExpectNear({ 2.0, 22.0, 3.0 }, transformed);

	auto const inverse = CreateTransformFromWkt(CreateInverseTransformWkt(CreateConcatenatedTransformWkt({ kTranslateX, kScaleX, kSwapXy })));
	ExpectNear(kPoint, inverse->Transform(transformed));
	ExpectNear(forward->GetInverse()->Transform(transformed), inverse->Transform(transformed));
}

TEST(InverseComposition, InverseMtOfAConcatMtNestedInAConcatMtAppliesTheInversesInReverseOrder)
{
	auto const wkt = CreateConcatenatedTransformWkt({ kTranslateX, CreateConcatenatedTransformWkt({ kScaleX, kSwapXy }) });
	auto const forward = CreateTransformFromWkt(wkt);
	auto const transformed = forward->Transform(kPoint);
	ExpectNear({ 2.0, 22.0, 3.0 }, transformed);

	ExpectNear(kPoint, CreateTransformFromWkt(CreateInverseTransformWkt(wkt))->Transform(transformed));
	ExpectNear(kPoint, CreateTransformFromWkt(CreateConcatenatedTransformWkt({ CreateInverseTransformWkt(kSwapXy), CreateInverseTransformWkt(CreateConcatenatedTransformWkt({ kTranslateX, kScaleX })) }))->Transform(transformed));
}

TEST(InverseComposition, InverseMtOfInverseMtIsTheForwardTransform)
{
	ExpectNear(CreateTransformFromWkt(kTranslateX)->Transform(kPoint), CreateTransformFromWkt(CreateInverseTransformWkt(CreateInverseTransformWkt(kTranslateX)))->Transform(kPoint));
	ExpectNear(CreateTransformFromWkt(kScaleX)->Transform(kPoint), CreateTransformFromWkt(CreateInverseTransformWkt(CreateInverseTransformWkt(kScaleX)))->Transform(kPoint));

	auto const wkt = CreateConcatenatedTransformWkt({ kTranslateX, kScaleX, kSwapXy });
	ExpectNear(CreateTransformFromWkt(wkt)->Transform(kPoint), CreateTransformFromWkt(CreateInverseTransformWkt(CreateInverseTransformWkt(wkt)))->Transform(kPoint));
	ExpectNear(kPoint, CreateTransformFromWkt(CreateInverseTransformWkt(CreateInverseTransformWkt(CreateInverseTransformWkt(wkt))))->Transform(CreateTransformFromWkt(wkt)->Transform(kPoint)));
}

TEST(InverseComposition, InverseMtOfAConcatMtWithAnInverseMtChildInvertsThatChildBack)
{
	// Forward: p -> (translation inverse) -> scale. Inverse: scale inverse, then the translation.
	auto const wkt = CreateConcatenatedTransformWkt({ CreateInverseTransformWkt(kTranslateX), kScaleX });
	auto const forward = CreateTransformFromWkt(wkt);
	auto const transformed = forward->Transform(kPoint);
	ExpectNear({ -18.0, 2.0, 3.0 }, transformed);
	ExpectNear(kPoint, CreateTransformFromWkt(CreateInverseTransformWkt(wkt))->Transform(transformed));
}

TEST(InverseComposition, InverseMtOfPassthroughMtInvertsTheWrappedTransform)
{
	auto const wkt = "PASSTHROUGH_MT[1," + std::string{ kScaleAndShift1D } + "]";
	auto const forward = CreateTransformFromWkt(wkt);
	auto const transformed = forward->Transform({ 7.0, 5.0 });
	ExpectNear({ 7.0, 13.0 }, transformed);

	ExpectNear({ 7.0, 5.0 }, CreateTransformFromWkt(CreateInverseTransformWkt(wkt))->Transform(transformed));
	ExpectNear({ 7.0, 5.0 }, forward->GetInverse()->Transform(transformed));
	ExpectNear(transformed, CreateTransformFromWkt(CreateInverseTransformWkt(CreateInverseTransformWkt(wkt)))->Transform({ 7.0, 5.0 }));
}

TEST(InverseComposition, InverseMtOfPassthroughMtInsideConcatMtAppliesTheInversesInReverseOrder)
{
	auto const wkt = CreateConcatenatedTransformWkt({ "PASSTHROUGH_MT[1," + std::string{ kScaleAndShift1D } + "]", "PASSTHROUGH_MT[1," + std::string{ kShift1D } + "]" });
	auto const forward = CreateTransformFromWkt(wkt);
	auto const transformed = forward->Transform({ 7.0, 5.0 });
	ExpectNear({ 7.0, 113.0 }, transformed);
	ExpectNear({ 7.0, 5.0 }, CreateTransformFromWkt(CreateInverseTransformWkt(wkt))->Transform(transformed));
}

// Parsing an inverse transform's GetWkt output produces a transform whose output coordinates match the inverse
// transform's output coordinates for the tested point.
TEST(InverseComposition, GetWktOfTheInverseOfAConcatenatedTransformParsesToAnEquivalentTransform)
{
	auto const forwardWkt = CreateConcatenatedTransformWkt({ kTranslateX, kScaleX, kSwapXy });
	auto const forward = CreateTransformFromWkt(forwardWkt);
	auto const transformed = forward->Transform(kPoint);

	for (auto const& inverse : { CreateTransformFromWkt(CreateInverseTransformWkt(forwardWkt)), forward->GetInverse() })
	{
		auto const reparsed = CreateTransformFromWkt(inverse->GetWkt());
		ExpectNear(kPoint, reparsed->Transform(transformed));
		ExpectNear(inverse->Transform(transformed), reparsed->Transform(transformed));
	}
}
