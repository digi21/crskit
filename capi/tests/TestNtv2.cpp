// NTv2 grids loaded from memory through the C API. The grids are built with the layout of tests/TestNtv2FromMemory.cpp:
// 11-record overview header, 11-record subgrid headers and 16-byte nodes, little-endian; latitudes and longitudes in
// seconds, longitudes positive west.

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "TestSupport.h"

using namespace CrsKitCTests;

static_assert(std::endian::native == std::endian::little, "the synthetic NTv2 builder writes little-endian values");

namespace
{
	using Bytes = std::vector<std::uint8_t>;

	struct Shift
	{
		float latitudeSeconds;
		float longitudeSeconds;  // positive west
	};

	template <typename T>
	void AppendValue(Bytes& bytes, T value)
	{
		auto const offset = bytes.size();
		bytes.resize(offset + sizeof(T));
		std::memcpy(bytes.data() + offset, &value, sizeof(T));
	}

	void AppendText(Bytes& bytes, std::string text)
	{
		text.resize(8, ' ');
		bytes.insert(bytes.end(), text.begin(), text.end());
	}

	struct SubgridSpec
	{
		std::string name{ "SUB" };
		std::string parent{ "NONE" };
		double southLatitudeArcSeconds{ 144000.0 };   // 40 N
		double northLatitudeArcSeconds{ 144180.0 };   // 40.05 N
		double eastLongitudeArcSeconds{ -600.0 };     // 0.1667 E
		double westLongitudeArcSeconds{ -420.0 };     // 0.1167 E
		double latitudeIncrementArcSeconds{ 60.0 };
		double longitudeIncrementArcSeconds{ 60.0 };
		std::function<Shift(int, int)> shift{ [](int, int) { return Shift{ 1.0f, 2.0f }; } };
	};

	struct GridSpec
	{
		std::int32_t overviewRecordCount{ 11 };
		std::vector<SubgridSpec> subgrids{ SubgridSpec{} };
	};

	auto RowCount(SubgridSpec const& s) -> int { return 1 + static_cast<int>(std::lround((s.northLatitudeArcSeconds - s.southLatitudeArcSeconds) / s.latitudeIncrementArcSeconds)); }
	auto ColumnCount(SubgridSpec const& s) -> int { return 1 + static_cast<int>(std::lround((s.westLongitudeArcSeconds - s.eastLongitudeArcSeconds) / s.longitudeIncrementArcSeconds)); }

	auto BuildGrid(GridSpec const& spec) -> Bytes
	{
		Bytes gridFileBytes;
		AppendText(gridFileBytes, "NUM_OREC"); AppendValue<std::int32_t>(gridFileBytes, spec.overviewRecordCount); AppendValue<std::int32_t>(gridFileBytes, 0);
		AppendText(gridFileBytes, "NUM_SREC"); AppendValue<std::int32_t>(gridFileBytes, 11); AppendValue<std::int32_t>(gridFileBytes, 0);
		AppendText(gridFileBytes, "NUM_FILE"); AppendValue<std::int32_t>(gridFileBytes, static_cast<std::int32_t>(spec.subgrids.size())); AppendValue<std::int32_t>(gridFileBytes, 0);
		AppendText(gridFileBytes, "GS_TYPE "); AppendText(gridFileBytes, "SECONDS ");
		AppendText(gridFileBytes, "VERSION "); AppendText(gridFileBytes, "SYNTH   ");
		AppendText(gridFileBytes, "SYSTEM_F"); AppendText(gridFileBytes, "FROM    ");
		AppendText(gridFileBytes, "SYSTEM_T"); AppendText(gridFileBytes, "TO      ");
		AppendText(gridFileBytes, "MAJOR_F "); AppendValue<double>(gridFileBytes, 6378388.0);
		AppendText(gridFileBytes, "MINOR_F "); AppendValue<double>(gridFileBytes, 6356911.946);
		AppendText(gridFileBytes, "MAJOR_T "); AppendValue<double>(gridFileBytes, 6378137.0);
		AppendText(gridFileBytes, "MINOR_T "); AppendValue<double>(gridFileBytes, 6356752.314);
		for (auto const& s : spec.subgrids)
		{
			auto const rows = RowCount(s), columns = ColumnCount(s);
			AppendText(gridFileBytes, "SUB_NAME"); AppendText(gridFileBytes, s.name);
			AppendText(gridFileBytes, "PARENT  "); AppendText(gridFileBytes, s.parent);
			AppendText(gridFileBytes, "CREATED "); AppendText(gridFileBytes, "20260101");
			AppendText(gridFileBytes, "UPDATED "); AppendText(gridFileBytes, "20260101");
			AppendText(gridFileBytes, "S_LAT   "); AppendValue<double>(gridFileBytes, s.southLatitudeArcSeconds);
			AppendText(gridFileBytes, "N_LAT   "); AppendValue<double>(gridFileBytes, s.northLatitudeArcSeconds);
			AppendText(gridFileBytes, "E_LONG  "); AppendValue<double>(gridFileBytes, s.eastLongitudeArcSeconds);
			AppendText(gridFileBytes, "W_LONG  "); AppendValue<double>(gridFileBytes, s.westLongitudeArcSeconds);
			AppendText(gridFileBytes, "LAT_INC "); AppendValue<double>(gridFileBytes, s.latitudeIncrementArcSeconds);
			AppendText(gridFileBytes, "LONG_INC"); AppendValue<double>(gridFileBytes, s.longitudeIncrementArcSeconds);
			AppendText(gridFileBytes, "GS_COUNT"); AppendValue<std::int32_t>(gridFileBytes, rows * columns); AppendValue<std::int32_t>(gridFileBytes, 0);
			for (auto row = 0; row < rows; ++row)
				for (auto column = 0; column < columns; ++column)
				{
					auto const shift = s.shift(row, column);
					AppendValue<float>(gridFileBytes, shift.latitudeSeconds);
					AppendValue<float>(gridFileBytes, shift.longitudeSeconds);
					AppendValue<float>(gridFileBytes, 0.0f);
					AppendValue<float>(gridFileBytes, 0.0f);
				}
		}
		AppendText(gridFileBytes, "END     "); AppendValue<std::int64_t>(gridFileBytes, 0);
		return gridFileBytes;
	}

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
