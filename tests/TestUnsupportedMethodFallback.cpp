// Without selectOperation, an operation whose method crskit does not implement is excluded when an operation with an
// implemented method exists in either direction; target-to-source operations are applied inversely. With selectOperation,
// choosing such an operation throws UnsupportedFormatException. Not part of the GIGS suite (no "Test5xxx" prefix).

#include "TestBase.h"
#include "../crskit/SqliteProvider.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::CoordinateTransformations;

namespace
{
	auto CreateCoordinateSystem(int code) -> std::shared_ptr<CoordinateSystem>
	{
		return GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(code);
	}

	auto CreateTransformation(int sourceCode, int targetCode, CoordinateTransformationOptions const& options = {}) -> std::shared_ptr<ICoordinateTransformation>
	{
		return GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(CreateCoordinateSystem(sourceCode), CreateCoordinateSystem(targetCode), options);
	}

	auto CreateOperationSelectionOptions(int operationCode) -> CoordinateTransformationOptions
	{
		return { .selectOperation = [operationCode](std::string const&, std::string const&, std::vector<CoordinateOperation> const&) { return operationCode; } };
	}
}

// ED50 (EPSG 4230) to ED87 (EPSG 4231): the catalogue has the operations 1147 (Position Vector transformation, EPSG method 9606)
// and 15753 (Reversible polynomial of degree 4, EPSG method 9651, which crskit does not implement). Without selectOperation, the
// transformation uses 1147.
TEST(UnsupportedMethodFallback, UsesImplementedOperationWhenForwardCandidatesIncludeUnimplementedMethods)
{
	auto const transformation = CreateTransformation(4230, 4231);
	EXPECT_EQ("1147", transformation->GetAuthorityCode());
	std::vector<double> const point{ 40.0, -3.0 };
	EXPECT_EQ(CreateTransformation(4230, 4231, CreateOperationSelectionOptions(1147))->GetMathTransform()->Transform(point), transformation->GetMathTransform()->Transform(point));
}

// ED50 to ED87 choosing the operation 15753 throws UnsupportedFormatException: crskit does not replace the operation that the
// caller chose.
TEST(UnsupportedMethodFallback, ChosenUnimplementedOperationThrows)
{
	EXPECT_THROW(static_cast<void>(CreateTransformation(4230, 4231, CreateOperationSelectionOptions(15753))), UnsupportedFormatException);
}

// ETRS89-NOR [EUREF89] (EPSG 10875) to NGO 1948 (EPSG 4273): the only operation in that direction, 10854, uses Geographic2D
// Offsets by TIN Interpolation (JSON) (EPSG method 1145), which crskit does not implement. The transformation uses the inverse of
// the operation 1653, from NGO 1948 to ETRS89-NOR [EUREF89].
TEST(UnsupportedMethodFallback, UsesInverseOperationWhenNoForwardMethodIsImplemented)
{
	auto const transformation = CreateTransformation(10875, 4273);
	EXPECT_EQ("1653", transformation->GetAuthorityCode());
	std::vector<double> const point{ 60.0, 10.0 };
	auto const inverseOf1653 = CreateTransformation(4273, 10875)->GetMathTransform()->GetInverse();
	auto const expected = inverseOf1653->Transform(point);
	auto const transformed = transformation->GetMathTransform()->Transform(point);
	EXPECT_NEAR(expected[0], transformed[0], 1e-12);
	EXPECT_NEAR(expected[1], transformed[1], 1e-12);
}

// FindDatumOperationCandidates chooses the direction with implemented operations, and returns every operation of that direction,
// implemented or not.
TEST(UnsupportedMethodFallback, FindDatumOperationCandidatesChoosesTheDirectionWithImplementedOperations)
{
	Epsg::SQliteProvider provider{ std::getenv("DIGI21_EPSG_SQLITE") };
	auto const GetCandidateOperationCodes = [](Epsg::DatumOperationCandidates const& candidates)
	{
		std::vector<int> operationCodes;
		for (auto const& operation : candidates.Operations)
			operationCodes.push_back(operation.Code);
		return operationCodes;
	};
	auto const contains = [](std::vector<int> const& operationCodes, int code) { return std::ranges::find(operationCodes, code) != operationCodes.end(); };

	// 10875 to 4273: the only operation, 10854, is not implemented; the operations from 4273 to 10875 include 1653.
	auto const inverseCandidates = Epsg::FindDatumOperationCandidates(provider, 10875, 4273);
	EXPECT_TRUE(inverseCandidates.Inverse);
	EXPECT_TRUE(contains(GetCandidateOperationCodes(inverseCandidates), 1653));
	EXPECT_FALSE(contains(GetCandidateOperationCodes(inverseCandidates), 10854));

	auto const forwardCandidates = Epsg::FindDatumOperationCandidates(provider, 4273, 10875);
	EXPECT_FALSE(forwardCandidates.Inverse);
	EXPECT_EQ(GetCandidateOperationCodes(inverseCandidates), GetCandidateOperationCodes(forwardCandidates));

	// ED50 to ED87: 1147 is implemented and 15753 is not; both are in the result.
	auto const sameDirectionCandidates = Epsg::FindDatumOperationCandidates(provider, 4230, 4231);
	EXPECT_FALSE(sameDirectionCandidates.Inverse);
	EXPECT_TRUE(contains(GetCandidateOperationCodes(sameDirectionCandidates), 1147));
	EXPECT_TRUE(contains(GetCandidateOperationCodes(sameDirectionCandidates), 15753));
	EXPECT_TRUE(std::ranges::any_of(sameDirectionCandidates.Operations, [](CoordinateOperation const& operation) { return !Epsg::IsOperationImplemented(operation); }));

	// Anguilla 1957 to WGS 84: 1447 is not implemented and the other direction has none; the result is that operation.
	auto const unimplementedCandidates = Epsg::FindDatumOperationCandidates(provider, 4600, 4326);
	EXPECT_FALSE(unimplementedCandidates.Inverse);
	EXPECT_EQ((std::vector<int>{ 1447 }), GetCandidateOperationCodes(unimplementedCandidates));
}

// ETRS89-NOR [EUREF89] 2D (EPSG 10875) and EUREF89 / NTM zone 5 (EPSG 5105) to NGO 1948 (EPSG 4273): the transformation,
// including the one through a projected CRS, reports the operation 1653 that it applies and its accuracy.
TEST(UnsupportedMethodFallback, ProjectedChainReportsTheOperationAppliedInTheOtherDirection)
{
	auto const geographic = CreateTransformation(10875, 4273);
	ASSERT_EQ("1653", geographic->GetAuthorityCode());
	ASSERT_TRUE(geographic->GetAccuracy().has_value());

	auto const projected = CreateTransformation(5105, 4273);
	EXPECT_EQ("EPSG", projected->GetAuthority());
	EXPECT_EQ("1653", projected->GetAuthorityCode());
	EXPECT_EQ(geographic->GetAccuracy(), projected->GetAccuracy());

	auto const geographicToProjectedTransformation = CreateTransformation(4273, 5105);
	EXPECT_EQ("1653", geographicToProjectedTransformation->GetAuthorityCode());
}

// IGS08 geocentric (EPSG 6934) to IGRS (EPSG 3887): the catalogue has the operations 6935 (EPSG method 1061, which crskit does
// not implement) and 6936 (EPSG method 1033, implemented). Without selectOperation, the transformation uses 6936 instead of
// throwing MultipleTransformationsFoundException; with selectOperation, choosing 6935 throws UnsupportedFormatException.
TEST(UnsupportedMethodFallback, GeocentricSystemsUseTheImplementedOperation)
{
	auto const transformation = CreateTransformation(6934, 3887);
	EXPECT_EQ("6936", transformation->GetAuthorityCode());
	std::vector<double> const point{ 4800000.0, 700000.0, 4100000.0 };
	EXPECT_EQ(CreateTransformation(6934, 3887, CreateOperationSelectionOptions(6936))->GetMathTransform()->Transform(point), transformation->GetMathTransform()->Transform(point));
	EXPECT_THROW(static_cast<void>(CreateTransformation(6934, 3887, CreateOperationSelectionOptions(6935))), UnsupportedFormatException);
}

// Anguilla 1957 (EPSG 4600) to WGS 84 (EPSG 4326): the only operation, 1447, uses Geographic2D offsets (EPSG method 9619), which
// crskit does not implement, and the other direction has none. The exception names the method.
TEST(UnsupportedMethodFallback, NoImplementedOperationThrowsNamingTheMethods)
{
	try
	{
		static_cast<void>(CreateTransformation(4600, 4326));
		FAIL() << "expected UnsupportedFormatException";
	}
	catch (UnsupportedFormatException const& exception)
	{
		std::string const message{ exception.what() };
		EXPECT_NE(std::string::npos, message.find("EPSG 9619 'Geographic2D offsets'")) << message;
	}
}
