#pragma once

#include <cmath>
#include <algorithm>
#include <array>
#include <optional>
#include <utility>
#include <vector>

#include "Concepts.h"
#include "Interpolation.h"

namespace CrsKit::Math
{
	// Helpers for locating the lower-left node of the cell used in bilinear grid interpolation.
	// Extracted so the (historically bug-prone) boundary handling is unit-tested in isolation,
	// independently of the file readers (NadCon / NTv2 / geoid grids).

	// Tolerance of a position in grid units, as a fraction of a cell: accounts for the floating-point rounding
	// errors in the coordinates of points on nodes and sides.
	inline constexpr double CellFractionTolerance{ 1e-6 };

	// Lower node index of the bilinear cell containing a coordinate expressed in grid units
	// ((value - axisOrigin) / cellSize), or std::nullopt if the coordinate is non-finite (NaN/Inf,
	// e.g. a NaN input or a zero cell size) or lies outside the axis [0, nodeCount-1].
	//
	// - Uses floor (not truncation toward zero), so a point west/north of the origin is rejected
	//   rather than silently extrapolated.
	// - Clamps the result to [0, nodeCount-2], so a point sitting exactly on (or within a tiny
	//   floating-point tolerance of) a far/near edge node is accepted -- it interpolates the edge
	//   cell with a fractional position of 0 or 1 -- instead of being rejected for lacking an upper
	//   neighbour. Without this, whether an edge point is accepted depended on FP rounding noise.
	[[nodiscard]] inline auto cellLocate(double gridCoordinate, int nodeCount) -> std::optional<int>
	{
		if (nodeCount < 2 || !std::isfinite(gridCoordinate))
			return std::nullopt;

		if (gridCoordinate < -CellFractionTolerance || gridCoordinate >(nodeCount - 1) + CellFractionTolerance)
			return std::nullopt;

		return std::clamp(static_cast<int>(std::floor(gridCoordinate)), 0, nodeCount - 2);
	}

	// Upper neighbour clamped into the grid, for points sitting on the last node:
	// min(lower+1, nodeCount-1). Used by grids that clamp the edge instead of rejecting it.
	[[nodiscard]] inline auto cellUpperClamped(int lower, int nodeCount) -> int
	{
		return std::min(lower + 1, nodeCount - 1);
	}

	// Bilinear interpolation over a flat, row-major grid of width x height nodes (one value per node),
	// with the query already expressed in grid units ((value - axisOrigin) / cellSize). Returns
	// std::nullopt when the point falls outside the grid or is non-finite (see cellLocate), and when a node
	// without data (NaN) has a weight greater than 0. The flat single-value grids (geoid grids, NadCon) share
	// this evaluator. The interpolation is done in index space, which is equivalent to doing it in world
	// coordinates.
	template <Arithmetic T>
	[[nodiscard]] auto sampleBilinear(std::vector<T> const& data, int width, int height,
	                                  double gridX, double gridY) -> std::optional<double>
	{
		auto const xLoOpt = cellLocate(gridX, width);
		auto const yLoOpt = cellLocate(gridY, height);
		if (!xLoOpt || !yLoOpt)
			return std::nullopt;

		auto const xLo = *xLoOpt;
		auto const yLo = *yLoOpt;
		auto const xHi = xLo + 1;
		auto const yHi = yLo + 1;

		auto const a = data[static_cast<std::size_t>(yLo) * width + xLo];
		auto const b = data[static_cast<std::size_t>(yLo) * width + xHi];
		auto const c = data[static_cast<std::size_t>(yHi) * width + xLo];
		auto const d = data[static_cast<std::size_t>(yHi) * width + xHi];

		auto const value = Interpolations<double>::BilinearInterpolation(a, b, c, d, xLo, xHi, yLo, yHi, gridX, gridY);
		if (!std::isnan(value))
			return value;

		// 0 * NaN is NaN: the value is computed again without the nodes of weight 0, taking a position within the
		// tolerance of a side of the cell as on it.
		auto const snapToSide = [](double cellFraction)
		{
			if (cellFraction <= CellFractionTolerance)
				return 0.0;
			return cellFraction >= 1.0 - CellFractionTolerance ? 1.0 : cellFraction;
		};
		auto const xFraction = snapToSide(gridX - xLo);
		auto const yFraction = snapToSide(gridY - yLo);
		std::array const weightedNodes{
			std::pair{ (1.0 - xFraction) * (1.0 - yFraction), static_cast<double>(a) },
			std::pair{ xFraction * (1.0 - yFraction), static_cast<double>(b) },
			std::pair{ (1.0 - xFraction) * yFraction, static_cast<double>(c) },
			std::pair{ xFraction * yFraction, static_cast<double>(d) } };

		double weightedSum{};
		for (auto const& [weight, nodeValue] : weightedNodes)
			if (weight > 0.0)
				weightedSum += weight * nodeValue;
		if (std::isnan(weightedSum))
			return std::nullopt;
		return weightedSum;
	}
}
