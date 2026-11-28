// NTv2 grids loaded from memory through the C API; Ntv2GridBuilder.h builds them.

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Ntv2GridBuilder.h"
#include "TestSupport.h"

using namespace CrsKitCTests;

namespace
{
	auto LoadGrid(Bytes const& bytes, crskit_ntv2_limits const* limits, crskit_status& status) -> Grid
	{
		crskit_ntv2_grid* grid{};
		status = crskit_ntv2_grid_load(bytes.data(), bytes.size(), "synthetic.gsb", limits, &grid);
		return Grid{ grid };
	}

	auto CreateGridLimits(std::int32_t maximumSubgridCount, std::int64_t maximumNodeCount) -> crskit_ntv2_limits
	{
		crskit_ntv2_limits limits{};
		limits.struct_size = sizeof(limits);
		limits.maximum_subgrid_count = maximumSubgridCount;
		limits.maximum_node_count = maximumNodeCount;
		return limits;
	}
}

TEST(CApiNtv2, ConstantShiftAndInverse)
{
	crskit_status status{};
	auto const grid = LoadGrid(BuildGrid({}), nullptr, status);
	ASSERT_EQ(CRSKIT_OK, status) << LastErrorMessage();

	double const point[]{ 40.02, 0.14 };
	double shifted[2]{};
	ASSERT_EQ(CRSKIT_OK, crskit_ntv2_grid_apply(grid.get(), 0, point, shifted, 1, nullptr)) << LastErrorMessage();
	// +1" in latitude; 2" positive west is -2" in east-positive longitude.
	EXPECT_NEAR(40.02 + 1.0 / 3600.0, shifted[0], 1e-12);
	EXPECT_NEAR(0.14 - 2.0 / 3600.0, shifted[1], 1e-12);

	double back[2]{};
	ASSERT_EQ(CRSKIT_OK, crskit_ntv2_grid_apply(grid.get(), 1, shifted, back, 1, nullptr)) << LastErrorMessage();
	EXPECT_NEAR(point[0], back[0], 1e-10);
	EXPECT_NEAR(point[1], back[1], 1e-10);

	double inPlace[]{ 40.02, 0.14 };
	ASSERT_EQ(CRSKIT_OK, crskit_ntv2_grid_apply(grid.get(), 0, inPlace, inPlace, 1, nullptr));
	EXPECT_EQ(shifted[0], inPlace[0]);
	EXPECT_EQ(shifted[1], inPlace[1]);
}

TEST(CApiNtv2, GridInformation)
{
	crskit_status status{};
	GridSpec spec;
	auto child = SubgridSpec{};
	child.name = "CHILD";
	child.parent = "SUB";
	child.southLatitudeArcSeconds = 144060.0;
	child.northLatitudeArcSeconds = 144120.0;
	child.eastLongitudeArcSeconds = -540.0;
	child.westLongitudeArcSeconds = -480.0;
	child.latitudeIncrementArcSeconds = 30.0;
	child.longitudeIncrementArcSeconds = 30.0;
	child.shift = [](int, int) { return Shift{ 5.0f, 0.0f }; };
	spec.subgrids.push_back(child);
	auto const grid = LoadGrid(BuildGrid(spec), nullptr, status);
	ASSERT_EQ(CRSKIT_OK, status) << LastErrorMessage();

	crskit_ntv2_grid_info info{};
	info.struct_size = sizeof(info);
	ASSERT_EQ(CRSKIT_OK, crskit_ntv2_grid_get_info(grid.get(), &info));
	EXPECT_EQ(2, info.subgrid_count);
	EXPECT_STREQ("FROM", info.system_from);
	EXPECT_STREQ("TO", info.system_to);
	EXPECT_DOUBLE_EQ(40.0, info.south_latitude);
	EXPECT_DOUBLE_EQ(40.05, info.north_latitude);
	EXPECT_DOUBLE_EQ(420.0 / 3600.0, info.west_longitude);
	EXPECT_DOUBLE_EQ(600.0 / 3600.0, info.east_longitude);

	// A point inside the child, which has the smaller increment, takes the shift of the child.
	double const point[]{ 40.025, 0.1417 };
	double shifted[2]{};
	ASSERT_EQ(CRSKIT_OK, crskit_ntv2_grid_apply(grid.get(), 0, point, shifted, 1, nullptr));
	EXPECT_NEAR(point[0] + 5.0 / 3600.0, shifted[0], 1e-12);
	EXPECT_NEAR(point[1], shifted[1], 1e-12);

	info.struct_size = 8;
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_ntv2_grid_get_info(grid.get(), &info));
}

TEST(CApiNtv2, PointOutsideTheGridFailsOnlyThatPoint)
{
	crskit_status status{};
	auto const grid = LoadGrid(BuildGrid({}), nullptr, status);
	ASSERT_EQ(CRSKIT_OK, status);
	double const points[]{ 40.02, 0.14, 45.0, 0.14, std::nan(""), 0.14 };
	double shifted[6]{};
	int32_t pointStatus[3]{};
	ASSERT_EQ(CRSKIT_SOME_POINTS_FAILED, crskit_ntv2_grid_apply(grid.get(), 0, points, shifted, 3, pointStatus));
	EXPECT_EQ(CRSKIT_OK, pointStatus[0]);
	EXPECT_EQ(CRSKIT_E_COORDINATE_OUTSIDE_DOMAIN, pointStatus[1]);
	EXPECT_EQ(CRSKIT_E_COORDINATE_OUTSIDE_DOMAIN, pointStatus[2]);
	EXPECT_TRUE(std::isnan(shifted[2]));
	EXPECT_TRUE(std::isnan(shifted[5]));
	EXPECT_NE(std::string::npos, LastErrorMessage().find("Point 1")) << LastErrorMessage();
}

TEST(CApiNtv2, LimitsAreApplied)
{
	auto const bytes = BuildGrid({});
	crskit_status status{};

	auto const subgrids = CreateGridLimits(0, 1000);
	EXPECT_EQ(nullptr, LoadGrid(bytes, &subgrids, status));
	EXPECT_EQ(CRSKIT_E_LIMIT_EXCEEDED, status);
	EXPECT_NE(std::string::npos, LastErrorMessage().find("synthetic.gsb")) << LastErrorMessage();

	// The subgrid has 4 x 4 = 16 nodes.
	auto const nodes = CreateGridLimits(1024, 15);
	EXPECT_EQ(nullptr, LoadGrid(bytes, &nodes, status));
	EXPECT_EQ(CRSKIT_E_LIMIT_EXCEEDED, status);

	auto const enough = CreateGridLimits(1, 16);
	EXPECT_NE(nullptr, LoadGrid(bytes, &enough, status));
	EXPECT_EQ(CRSKIT_OK, status);

	auto const negative = CreateGridLimits(-1, 16);
	EXPECT_EQ(nullptr, LoadGrid(bytes, &negative, status));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, status);
}

TEST(CApiNtv2, MalformedGridsAreUnsupportedFormat)
{
	crskit_status status{};
	GridSpec wrongHeader;
	wrongHeader.overviewRecordCount = 10;
	EXPECT_EQ(nullptr, LoadGrid(BuildGrid(wrongHeader), nullptr, status));
	EXPECT_EQ(CRSKIT_E_UNSUPPORTED_FORMAT, status);
	EXPECT_NE(std::string::npos, LastErrorMessage().find("NUM_OREC")) << LastErrorMessage();

	auto truncated = BuildGrid({});
	truncated.resize(truncated.size() - 100);
	EXPECT_EQ(nullptr, LoadGrid(truncated, nullptr, status));
	EXPECT_EQ(CRSKIT_E_UNSUPPORTED_FORMAT, status);

	EXPECT_EQ(nullptr, LoadGrid(Bytes{}, nullptr, status));
	EXPECT_EQ(CRSKIT_E_UNSUPPORTED_FORMAT, status);
}
