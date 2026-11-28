// Matrix::ComputeInverse rejects singular matrices and inverts the nonsingular matrices tested below.

#include "TestBase.h"

#include "../crskit/Mathematics/Matrix.h"

using namespace CrsKit;
using namespace CrsKit::Math;

namespace
{
	auto CreateSquareMatrix(int rowAndColumnCount, std::vector<double> const& rowMajorElements) -> Matrix
	{
		Matrix matrix{ rowAndColumnCount, rowAndColumnCount };
		for (auto row = 0; row < rowAndColumnCount; ++row)
			for (auto column = 0; column < rowAndColumnCount; ++column)
				matrix[row][column] = rowMajorElements[static_cast<size_t>(row) * rowAndColumnCount + column];
		return matrix;
	}

	void ExpectProductIsIdentity(Matrix const& matrix, Matrix const& inverse, double tolerance)
	{
		for (auto row = 0; row < matrix.GetRows(); ++row)
			for (auto column = 0; column < matrix.GetRows(); ++column)
			{
				auto sum = 0.0;
				for (auto innerDimensionIndex = 0; innerDimensionIndex < matrix.GetRows(); ++innerDimensionIndex)
					sum += matrix[row][innerDimensionIndex] * inverse[innerDimensionIndex][column];
				EXPECT_NEAR(row == column ? 1.0 : 0.0, sum, tolerance) << row << "," << column;
			}
	}
}

TEST(MatrixInverse, ZeroMatrixThrows)
{
	EXPECT_THROW((void)CreateSquareMatrix(2, { 0, 0, 0, 0 }).ComputeInverse(), OperationNotSupportedException);
}

TEST(MatrixInverse, MatrixWithProportionalRowsThrows)
{
	EXPECT_THROW((void)CreateSquareMatrix(3, { 1, 2, 0, 2, 4, 0, 0, 0, 1 }).ComputeInverse(), OperationNotSupportedException);
}

// The elimination can leave a nonzero pivot because of rounding for these singular 2 x 2 and 3 x 3 matrices.
TEST(MatrixInverse, RankDeficientMatrixWhoseEliminationLeavesARoundingResidueThrows)
{
	EXPECT_THROW((void)CreateSquareMatrix(3, { 1, 2, 3, 4, 5, 6, 7, 8, 9 }).ComputeInverse(), OperationNotSupportedException);
	EXPECT_THROW((void)CreateSquareMatrix(3, { 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9 }).ComputeInverse(), OperationNotSupportedException);
	EXPECT_THROW((void)CreateSquareMatrix(2, { 0.1, 0.7, 0.3, 2.1 }).ComputeInverse(), OperationNotSupportedException);
}

TEST(MatrixInverse, WellConditionedMatrixInverts)
{
	auto const matrix = CreateSquareMatrix(3, { 4, 1, 2, 1, 5, 3, 2, 3, 6 });
	ExpectProductIsIdentity(matrix, matrix.ComputeInverse(), 1e-14);
}

TEST(MatrixInverse, IllConditionedButRegularMatrixInverts)
{
	// Condition number of about 4e10.
	auto const matrix = CreateSquareMatrix(2, { 1, 1, 1, 1 + 1e-10 });
	ExpectProductIsIdentity(matrix, matrix.ComputeInverse(), 1e-4);
}

TEST(MatrixInverse, MatrixWithTwo1eMinus9DiagonalEntriesAnd5e6TranslationInverts)
{
	auto const matrix = CreateSquareMatrix(3, { 1e-9, 0, 5e6, 0, 1e-9, 5e6, 0, 0, 1 });
	auto const inverse = matrix.ComputeInverse();
	EXPECT_NEAR(1e9, inverse[0][0], 1e-3);
	EXPECT_NEAR(-5e15, inverse[0][2], 16.0);
}