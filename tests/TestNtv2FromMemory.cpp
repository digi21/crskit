// NTv2 grids loaded from memory: parsing, header validation, limits and subgrid selection.
// The grids are built in memory with the layout the parser reads (11-record overview header,
// 11-record subgrid headers, 16-byte nodes, little-endian).

#include "TestBase.h"
#include "../crskit/CoordinateTransformations/Algorithms/Ntv2.h"
#include "../crskit/CrsContext.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <optional>
#include <utility>
#include <string>
#include <vector>

using namespace CrsKit;
using namespace CrsKit::CoordinateTransformations::Algorithms;

static_assert(std::endian::native == std::endian::little, "the synthetic NTv2 builder writes little-endian values");

namespace
{
	using Bytes = std::vector<std::byte>;
	using NodeFunction = std::function<Node(int row, int column)>;

	template <typename T>
	void appendValueBytes(Bytes& bytes, T value)
	{
		auto const offset = bytes.size();
		bytes.resize(offset + sizeof(T));
		std::memcpy(bytes.data() + offset, &value, sizeof(T));
	}

	// Writes an 8-byte label or text field, padded with spaces.
	void appendTextField(Bytes& bytes, std::string const& text)
	{
		std::string padded{ text };
		padded.resize(8, ' ');
		auto const offset = bytes.size();
		bytes.resize(offset + 8);
		std::memcpy(bytes.data() + offset, padded.data(), 8);
	}

	struct SubgridSpec
	{
		std::string name{ "SUB" };
		std::string parent{ "NONE" };
		double southLatitude{ 144000.0 };
		double northLatitude{ 144180.0 };
		double eastLongitude{ -600.0 };
		double westLongitude{ -420.0 };
		double latitudeIncrement{ 60.0 };
		double longitudeIncrement{ 60.0 };
		std::optional<std::int32_t> nodeCount{}; // overrides the consistent GS_COUNT
		NodeFunction generateNode{ [](int, int) { return Node{}; } };
	};

	struct GridSpec
	{
		std::int32_t overviewRecordCount{ 11 };
		std::int32_t subgridRecordCount{ 11 };
		std::optional<std::int32_t> subgridCount{}; // overrides NUM_FILE
		std::string shiftUnit{ "SECONDS " };
		std::vector<SubgridSpec> subgrids;
	};

	auto expectedRowCount(SubgridSpec const& s) -> int
	{
		return 1 + static_cast<int>(std::lround((s.northLatitude - s.southLatitude) / s.latitudeIncrement));
	}

	auto expectedColumnCount(SubgridSpec const& s) -> int
	{
		return 1 + static_cast<int>(std::lround((s.westLongitude - s.eastLongitude) / s.longitudeIncrement));
	}

	auto buildNtv2GridBytes(GridSpec const& spec, bool writeNodes = true) -> Bytes
	{
		Bytes b;
		appendTextField(b, "NUM_OREC"); appendValueBytes<std::int32_t>(b, spec.overviewRecordCount); appendValueBytes<std::int32_t>(b, 0);
		appendTextField(b, "NUM_SREC"); appendValueBytes<std::int32_t>(b, spec.subgridRecordCount); appendValueBytes<std::int32_t>(b, 0);
		appendTextField(b, "NUM_FILE"); appendValueBytes<std::int32_t>(b, spec.subgridCount.value_or(static_cast<std::int32_t>(spec.subgrids.size()))); appendValueBytes<std::int32_t>(b, 0);
		appendTextField(b, "GS_TYPE "); appendTextField(b, spec.shiftUnit);
		appendTextField(b, "VERSION "); appendTextField(b, "SYNTH   ");
		appendTextField(b, "SYSTEM_F"); appendTextField(b, "FROM    ");
		appendTextField(b, "SYSTEM_T"); appendTextField(b, "TO      ");
		appendTextField(b, "MAJOR_F "); appendValueBytes<double>(b, 6378137.0);
		appendTextField(b, "MINOR_F "); appendValueBytes<double>(b, 6356752.3);
		appendTextField(b, "MAJOR_T "); appendValueBytes<double>(b, 6378137.0);
		appendTextField(b, "MINOR_T "); appendValueBytes<double>(b, 6356752.3);

		for (auto const& s : spec.subgrids)
		{
			// The node layout is derived from the extent only when it is needed; a corrupted header may not allow it.
			auto const layoutKnown = writeNodes || !s.nodeCount;
			auto const rowCount = layoutKnown ? expectedRowCount(s) : 0;
			auto const columnCount = layoutKnown ? expectedColumnCount(s) : 0;
			appendTextField(b, "SUB_NAME"); appendTextField(b, s.name);
			appendTextField(b, "PARENT  "); appendTextField(b, s.parent);
			appendTextField(b, "CREATED "); appendTextField(b, "20260101");
			appendTextField(b, "UPDATED "); appendTextField(b, "20260101");
			appendTextField(b, "S_LAT   "); appendValueBytes<double>(b, s.southLatitude);
			appendTextField(b, "N_LAT   "); appendValueBytes<double>(b, s.northLatitude);
			appendTextField(b, "E_LONG  "); appendValueBytes<double>(b, s.eastLongitude);
			appendTextField(b, "W_LONG  "); appendValueBytes<double>(b, s.westLongitude);
			appendTextField(b, "LAT_INC "); appendValueBytes<double>(b, s.latitudeIncrement);
			appendTextField(b, "LONG_INC"); appendValueBytes<double>(b, s.longitudeIncrement);
			appendTextField(b, "GS_COUNT"); appendValueBytes<std::int32_t>(b, s.nodeCount.value_or(rowCount * columnCount)); appendValueBytes<std::int32_t>(b, 0);
			if (writeNodes)
				for (auto row = 0; row < rowCount; row++)
					for (auto column = 0; column < columnCount; column++)
					{
						auto const node = s.generateNode(row, column);
						appendValueBytes<float>(b, node.ilat);
						appendValueBytes<float>(b, node.ilon);
						appendValueBytes<float>(b, node.plat);
						appendValueBytes<float>(b, node.plon);
					}
		}
		appendTextField(b, "END     "); appendValueBytes<std::int64_t>(b, 0);
		return b;
	}

	auto makeConstantNodeGenerator(float latitudeShift, float longitudeShift = 0.0f) -> NodeFunction
	{
		return [=](int, int) { return Node{ latitudeShift, longitudeShift, 0.0f, 0.0f }; };
	}

	// Values that are not a plane, so that bilinear interpolation is distinguishable from nearest-node and linear fits.
	auto tableNode(int row, int column) -> Node
	{
		return Node{
			static_cast<float>((row * 7 + column * 3) % 5) * 0.5f + static_cast<float>(row * column) * 0.25f,
			static_cast<float>((row * 5 + column * 11) % 7) * 0.25f - static_cast<float>(row + column) * 0.125f,
			0.0f, 0.0f };
	}

	auto makeGridSpecWithOneSubgrid() -> GridSpec
	{
		GridSpec grid;
		grid.subgrids.push_back(SubgridSpec{});
		grid.subgrids[0].generateNode = tableNode;
		return grid;
	}

	// Geographic degrees (longitude, latitude) of the node (row, column) of a subgrid; NTv2 longitudes are positive west.
	auto nodeLongitude(SubgridSpec const& s, double column) -> double { return -(s.eastLongitude + column * s.longitudeIncrement) / 3600.0; }
	auto nodeLatitude(SubgridSpec const& s, double row) -> double { return (s.southLatitude + row * s.latitudeIncrement) / 3600.0; }

	auto asSpan(Bytes const& bytes) -> std::span<std::byte const> { return bytes; }

	constexpr auto toleranceDegrees = 1e-9;

	// Expects `buildNtv2GridBytes` output to be rejected with UnsupportedFormatException whose message names the grid and `field`.
	void expectMalformed(Bytes const& bytes, std::string const& field, Ntv2Limits limits = {})
	{
		try
		{
			Ntv2Grid const grid{ asSpan(bytes), "synthetic.gsb", limits };
			FAIL() << "expected UnsupportedFormatException for " << field;
		}
		catch (UnsupportedFormatException const& e)
		{
			EXPECT_NE(std::string::npos, std::string{ e.what() }.find("synthetic.gsb")) << e.what();
			EXPECT_NE(std::string::npos, std::string{ e.what() }.find(field)) << e.what();
		}
	}

	struct DataDirectoryGuard
	{
		std::shared_ptr<CrsContext> context{ GetDefaultContext() };
		std::string originalDataDirectoryPath{ context->dataDirectory };
		std::filesystem::path temporaryDirectoryPath;

		explicit DataDirectoryGuard(std::string const& name)
			: temporaryDirectoryPath{ std::filesystem::temp_directory_path() / name }
		{
			std::filesystem::remove_all(temporaryDirectoryPath);
			std::filesystem::create_directories(temporaryDirectoryPath);
			context->dataDirectory = temporaryDirectoryPath.string() + '/';
		}

		~DataDirectoryGuard()
		{
			context->dataDirectory = originalDataDirectoryPath;
			std::error_code ignored;
			std::filesystem::remove_all(temporaryDirectoryPath, ignored);
		}
	};
}

// ---------------------------------------------------------------- one subgrid

TEST(Ntv2FromMemory, ShiftAtNodeEqualsStoredValue)
{
	auto const spec = makeGridSpecWithOneSubgrid();
	auto const bytes = buildNtv2GridBytes(spec);
	Ntv2Grid const grid{ asSpan(bytes), "synthetic.gsb" };
	auto const& s = spec.subgrids[0];

	// Interior nodes only: a node on the border may fall outside the grid by one unit in the last place.
	for (auto row = 1; row < 3; row++)
		for (auto column = 1; column < 3; column++)
		{
			auto const lon = nodeLongitude(s, column);
			auto const lat = nodeLatitude(s, row);
			auto const node = tableNode(row, column);
			auto const result = grid.Direct(std::vector<double>{ lon, lat });
			EXPECT_NEAR(lat + node.ilat / 3600.0, result[1], toleranceDegrees) << row << "," << column;
			EXPECT_NEAR(lon - node.ilon / 3600.0, result[0], toleranceDegrees) << row << "," << column;
		}
}

TEST(Ntv2FromMemory, ShiftAtCellCentreEqualsMeanOfFourNodeShifts)
{
	auto const spec = makeGridSpecWithOneSubgrid();
	auto const bytes = buildNtv2GridBytes(spec);
	Ntv2Grid const grid{ asSpan(bytes), "synthetic.gsb" };
	auto const& s = spec.subgrids[0];

	auto const lon = nodeLongitude(s, 1.5);
	auto const lat = nodeLatitude(s, 1.5);
	auto const result = grid.Direct(std::vector<double>{ lon, lat });

	double meanLatitudeShiftSeconds{};
	double meanLongitudeShiftSeconds{};
	for (auto row : { 1, 2 })
		for (auto column : { 1, 2 })
		{
			meanLatitudeShiftSeconds += tableNode(row, column).ilat / 4.0;
			meanLongitudeShiftSeconds += tableNode(row, column).ilon / 4.0;
		}
	EXPECT_NEAR(lat + meanLatitudeShiftSeconds / 3600.0, result[1], toleranceDegrees);
	EXPECT_NEAR(lon - meanLongitudeShiftSeconds / 3600.0, result[0], toleranceDegrees);
}

TEST(Ntv2FromMemory, InteriorPointIsInterpolatedBilinearlyAndKeepsTheHeight)
{
	auto const spec = makeGridSpecWithOneSubgrid();
	auto const bytes = buildNtv2GridBytes(spec);
	Ntv2Grid const grid{ asSpan(bytes), "synthetic.gsb" };
	auto const& s = spec.subgrids[0];

	// Cell (row 1, column 0); x runs along the columns (westwards), y along the rows (northwards).
	auto const x = 0.25;
	auto const y = 0.75;
	auto const lon = nodeLongitude(s, 0.0 + x);
	auto const lat = nodeLatitude(s, 1.0 + y);
	auto const bilinear = [&](auto field)
	{
		auto const n00 = field(tableNode(1, 0));
		auto const n01 = field(tableNode(1, 1));
		auto const n10 = field(tableNode(2, 0));
		auto const n11 = field(tableNode(2, 1));
		return (1 - y) * ((1 - x) * n00 + x * n01) + y * ((1 - x) * n10 + x * n11);
	};

	auto const result = grid.Direct(Math::Point3D<double>{ lon, lat, 42.0 });
	EXPECT_NEAR(lat + bilinear([](Node n) { return static_cast<double>(n.ilat); }) / 3600.0, result.y, toleranceDegrees);
	EXPECT_NEAR(lon - bilinear([](Node n) { return static_cast<double>(n.ilon); }) / 3600.0, result.x, toleranceDegrees);
	EXPECT_EQ(42.0, result.z);
}

TEST(Ntv2FromMemory, PointOutsideTheGridThrowsCoordinateOutsideDomain)
{
	auto const spec = makeGridSpecWithOneSubgrid();
	auto const bytes = buildNtv2GridBytes(spec);
	Ntv2Grid const grid{ asSpan(bytes), "synthetic.gsb" };
	auto const& s = spec.subgrids[0];

	EXPECT_THROW(static_cast<void>(grid.Direct(std::vector<double>{ nodeLongitude(s, 1.0), nodeLatitude(s, -0.5) })), CoordinateOutsideDomainException);
	EXPECT_THROW(static_cast<void>(grid.Direct(std::vector<double>{ nodeLongitude(s, 3.5), nodeLatitude(s, 1.0) })), CoordinateOutsideDomainException);
	EXPECT_THROW(static_cast<void>(grid.Direct(std::vector<double>{ nodeLongitude(s, -0.5), nodeLatitude(s, 1.0) })), CoordinateOutsideDomainException);
	EXPECT_THROW(static_cast<void>(grid.Direct(std::vector<double>{ std::nan(""), nodeLatitude(s, 1.0) })), CoordinateOutsideDomainException);
}

TEST(Ntv2FromMemory, InverseRecoversTheOriginalPoint)
{
	auto const spec = makeGridSpecWithOneSubgrid();
	auto const bytes = buildNtv2GridBytes(spec);
	Ntv2Grid const grid{ asSpan(bytes), "synthetic.gsb" };
	auto const& s = spec.subgrids[0];

	for (auto const& [column, row] : { std::pair{ 1.3, 1.4 }, std::pair{ 1.5, 1.5 }, std::pair{ 2.2, 1.9 } })
	{
		auto const lon = nodeLongitude(s, column);
		auto const lat = nodeLatitude(s, row);
		auto const shifted = grid.Direct(std::vector<double>{ lon, lat });
		auto const recovered = grid.Inverse(shifted);
		EXPECT_NEAR(lon, recovered[0], toleranceDegrees);
		EXPECT_NEAR(lat, recovered[1], toleranceDegrees);
	}
}

TEST(Ntv2FromMemory, GridDoesNotKeepReferencesToTheInputBytes)
{
	auto spec = makeGridSpecWithOneSubgrid();
	auto bytes = buildNtv2GridBytes(spec);
	std::vector<double> const point{ nodeLongitude(spec.subgrids[0], 1.5), nodeLatitude(spec.subgrids[0], 1.5) };

	std::optional<Ntv2Grid> grid;
	grid.emplace(asSpan(bytes), std::string{ "synthetic.gsb" });
	auto const expected = grid->Direct(point);

	std::ranges::fill(bytes, std::byte{ 0xFF });
	bytes.clear();
	bytes.shrink_to_fit();

	auto const actual = grid->Direct(point);
	EXPECT_EQ(expected, actual);
	EXPECT_EQ("synthetic.gsb", grid->GetFileName());
}

// ------------------------------------------------------------ subgrid selection

namespace
{
	// Subgrid with inclusive latitude bounds [144000, 144480] arcseconds and positive-west longitude bounds [-840, -360] arcseconds;
	// increment and latitudeShift are also in arcseconds.
	auto coveringSubgrid(std::string name, double increment, float latitudeShift) -> SubgridSpec
	{
		SubgridSpec s;
		s.name = std::move(name);
		s.southLatitude = 144000.0;
		s.northLatitude = 144480.0;
		s.eastLongitude = -840.0;
		s.westLongitude = -360.0;
		s.latitudeIncrement = increment;
		s.longitudeIncrement = increment;
		s.generateNode = makeConstantNodeGenerator(latitudeShift);
		return s;
	}

	// Latitude shift in seconds applied by the grid at the centre of coveringSubgrid.
	auto calculateLatitudeShiftAtCoveringSubgridCentreSeconds(Ntv2Grid const& grid) -> double
	{
		constexpr auto latitude = 144240.0 / 3600.0;
		constexpr auto longitude = 600.0 / 3600.0;
		return (grid.Direct(std::vector<double>{ longitude, latitude })[1] - latitude) * 3600.0;
	}
}

TEST(Ntv2FromMemory, ChildWithFinerIncrementIsUsedInsideItsParent)
{
	GridSpec spec;
	SubgridSpec parent;
	parent.name = "PARENT";
	parent.southLatitude = 144000.0; parent.northLatitude = 144720.0;
	parent.eastLongitude = -1200.0; parent.westLongitude = -480.0;
	parent.latitudeIncrement = 240.0; parent.longitudeIncrement = 240.0;
	parent.generateNode = makeConstantNodeGenerator(100.0f);
	SubgridSpec child;
	child.name = "CHILD";
	child.parent = "PARENT";
	child.southLatitude = 144240.0; child.northLatitude = 144480.0;
	child.eastLongitude = -840.0; child.westLongitude = -600.0;
	child.latitudeIncrement = 60.0; child.longitudeIncrement = 60.0;
	child.generateNode = makeConstantNodeGenerator(1.0f);
	spec.subgrids = { parent, child };

	auto const bytes = buildNtv2GridBytes(spec);
	Ntv2Grid const grid{ asSpan(bytes), "synthetic.gsb" };

	auto const shift = [&](double lonSeconds, double latSeconds)
	{
		return (grid.Direct(std::vector<double>{ lonSeconds / 3600.0, latSeconds / 3600.0 })[1] - latSeconds / 3600.0) * 3600.0;
	};
	EXPECT_NEAR(1.0, shift(700.0, 144300.0), 1e-6);   // inside the child
	EXPECT_NEAR(100.0, shift(1100.0, 144100.0), 1e-6); // inside the parent only
}

// The first subgrid has the smallest LAT_INC but does not contain the point: the finest of the subgrids that do contain it is used.
TEST(Ntv2FromMemory, FinestContainingSubgridIsUsedWhenAnotherSubgridWithASmallerIncrementIsElsewhere)
{
	GridSpec spec;
	SubgridSpec elsewhere;
	elsewhere.name = "FARAWAY";
	elsewhere.southLatitude = 100000.0; elsewhere.northLatitude = 100030.0;
	elsewhere.eastLongitude = -100.0; elsewhere.westLongitude = -70.0;
	elsewhere.latitudeIncrement = 10.0; elsewhere.longitudeIncrement = 10.0;
	elsewhere.generateNode = makeConstantNodeGenerator(500.0f);
	spec.subgrids = { elsewhere, coveringSubgrid("COARSE", 120.0, 7.0f), coveringSubgrid("MEDIUM", 60.0, 3.0f) };

	auto const bytes = buildNtv2GridBytes(spec);
	Ntv2Grid const grid{ asSpan(bytes), "synthetic.gsb" };
	EXPECT_NEAR(3.0, calculateLatitudeShiftAtCoveringSubgridCentreSeconds(grid), 1e-6);
}

TEST(Ntv2FromMemory, FinestContainingSubgridIsUsedWhateverTheOrder)
{
	for (auto fineFirst : { true, false })
	{
		GridSpec spec;
		auto fine = coveringSubgrid("FINE", 60.0, 3.0f);
		auto coarse = coveringSubgrid("COARSE", 120.0, 7.0f);
		spec.subgrids = fineFirst ? std::vector{ fine, coarse } : std::vector{ coarse, fine };

		auto const bytes = buildNtv2GridBytes(spec);
		Ntv2Grid const grid{ asSpan(bytes), "synthetic.gsb" };
		EXPECT_NEAR(3.0, calculateLatitudeShiftAtCoveringSubgridCentreSeconds(grid), 1e-6) << "fineFirst=" << fineFirst;
	}
}

TEST(Ntv2FromMemory, SubgridsWithTheSameIncrementSelectTheLowestIndex)
{
	GridSpec spec;
	spec.subgrids = { coveringSubgrid("FIRST", 60.0, 1.0f), coveringSubgrid("SECOND", 60.0, 2.0f), coveringSubgrid("THIRD", 60.0, 4.0f) };

	auto const bytes = buildNtv2GridBytes(spec);
	Ntv2Grid const grid{ asSpan(bytes), "synthetic.gsb" };
	EXPECT_NEAR(1.0, calculateLatitudeShiftAtCoveringSubgridCentreSeconds(grid), 1e-6);
}

// ------------------------------------------------------------- corrupt headers

TEST(Ntv2FromMemory, EmptyAndTruncatedOverviewHeaderAreRejected)
{
	auto const bytes = buildNtv2GridBytes(makeGridSpecWithOneSubgrid());
	expectMalformed({}, "overview header");
	expectMalformed(Bytes(bytes.begin(), bytes.begin() + 100), "overview header");
	expectMalformed(Bytes(bytes.begin(), bytes.begin() + 175), "overview header");
}

TEST(Ntv2FromMemory, WrongRecordCountsAreRejected)
{
	auto overview = makeGridSpecWithOneSubgrid();
	overview.overviewRecordCount = 10;
	expectMalformed(buildNtv2GridBytes(overview), "NUM_OREC");

	auto subgrid = makeGridSpecWithOneSubgrid();
	subgrid.subgridRecordCount = 12;
	expectMalformed(buildNtv2GridBytes(subgrid), "NUM_SREC");
}

TEST(Ntv2FromMemory, SubgridCountBelowOneOrAboveTheDataIsRejected)
{
	auto zero = makeGridSpecWithOneSubgrid();
	zero.subgridCount = 0;
	expectMalformed(buildNtv2GridBytes(zero), "NUM_FILE");

	auto negative = makeGridSpecWithOneSubgrid();
	negative.subgridCount = -3;
	expectMalformed(buildNtv2GridBytes(negative), "NUM_FILE");

	auto two = makeGridSpecWithOneSubgrid();
	two.subgridCount = 2;
	expectMalformed(buildNtv2GridBytes(two), "subgrid 1");

	// A huge count must be rejected from the size of the data, without reserving memory for it.
	auto huge = makeGridSpecWithOneSubgrid();
	huge.subgridCount = (std::numeric_limits<std::int32_t>::max)();
	expectMalformed(buildNtv2GridBytes(huge), "NUM_FILE");
}

TEST(Ntv2FromMemory, ShiftUnitOtherThanSecondsIsRejected)
{
	auto spec = makeGridSpecWithOneSubgrid();
	spec.shiftUnit = "RADIANS ";
	expectMalformed(buildNtv2GridBytes(spec), "GS_TYPE");
	spec.shiftUnit = "SECOND  ";
	expectMalformed(buildNtv2GridBytes(spec), "GS_TYPE");
}

TEST(Ntv2FromMemory, ShiftUnitPaddedWithNulIsAccepted)
{
	auto spec = makeGridSpecWithOneSubgrid();
	spec.shiftUnit = std::string("SECONDS\0", 8);
	auto const bytes = buildNtv2GridBytes(spec);
	EXPECT_NO_THROW((Ntv2Grid{ asSpan(bytes), "synthetic.gsb" }));
}

TEST(Ntv2FromMemory, InvalidIncrementsAreRejected)
{
	auto latitudeZero = makeGridSpecWithOneSubgrid();
	latitudeZero.subgrids[0].latitudeIncrement = 0.0;
	latitudeZero.subgrids[0].nodeCount = 16;
	expectMalformed(buildNtv2GridBytes(latitudeZero, false), "LAT_INC");

	auto latitudeNegative = makeGridSpecWithOneSubgrid();
	latitudeNegative.subgrids[0].latitudeIncrement = -60.0;
	latitudeNegative.subgrids[0].nodeCount = 16;
	expectMalformed(buildNtv2GridBytes(latitudeNegative, false), "LAT_INC");

	auto latitudeNan = makeGridSpecWithOneSubgrid();
	latitudeNan.subgrids[0].latitudeIncrement = std::nan("");
	latitudeNan.subgrids[0].nodeCount = 16;
	expectMalformed(buildNtv2GridBytes(latitudeNan, false), "LAT_INC");

	auto longitudeZero = makeGridSpecWithOneSubgrid();
	longitudeZero.subgrids[0].longitudeIncrement = 0.0;
	longitudeZero.subgrids[0].nodeCount = 16;
	expectMalformed(buildNtv2GridBytes(longitudeZero, false), "LONG_INC");
}

TEST(Ntv2FromMemory, InvertedExtentsAreRejected)
{
	auto latitude = makeGridSpecWithOneSubgrid();
	std::swap(latitude.subgrids[0].southLatitude, latitude.subgrids[0].northLatitude);
	latitude.subgrids[0].nodeCount = 16;
	expectMalformed(buildNtv2GridBytes(latitude, false), "S_LAT");

	auto longitude = makeGridSpecWithOneSubgrid();
	std::swap(longitude.subgrids[0].eastLongitude, longitude.subgrids[0].westLongitude);
	longitude.subgrids[0].nodeCount = 16;
	expectMalformed(buildNtv2GridBytes(longitude, false), "E_LONG");
}

TEST(Ntv2FromMemory, InconsistentNodeCountIsRejected)
{
	for (auto const count : { 15, 17, 0, -16 })
	{
		auto spec = makeGridSpecWithOneSubgrid();
		spec.subgrids[0].nodeCount = count;
		expectMalformed(buildNtv2GridBytes(spec, false), "GS_COUNT");
	}
}

TEST(Ntv2FromMemory, TruncatedSubgridHeaderOrNodesAreRejected)
{
	auto const bytes = buildNtv2GridBytes(makeGridSpecWithOneSubgrid());
	// The subgrid header ends at byte offset 352 from the start of the grid; node data starts at that offset.
	expectMalformed(Bytes(bytes.begin(), bytes.begin() + 176 + 100), "NUM_FILE");
	expectMalformed(Bytes(bytes.begin(), bytes.begin() + 176 + 176), "GS_COUNT");
	expectMalformed(Bytes(bytes.begin(), bytes.begin() + 176 + 176 + 16 * 16 - 1), "GS_COUNT");

	// With two subgrids, the second header is cut after the first subgrid is complete.
	GridSpec two;
	two.subgrids = { SubgridSpec{}, SubgridSpec{} };
	auto const twoBytes = buildNtv2GridBytes(two);
	expectMalformed(Bytes(twoBytes.begin(), twoBytes.begin() + 176 + 176 + 16 * 16 + 100), "subgrid 1");
}

namespace
{
	// One row of 2147483647 nodes: consistent with the extent and far larger than the data it comes with.
	auto makeGridSpecWithOneRowAndInt32MaxNodes() -> GridSpec
	{
		auto spec = makeGridSpecWithOneSubgrid();
		auto& s = spec.subgrids[0];
		s.northLatitude = s.southLatitude + 0.25;
		s.latitudeIncrement = 2.0;
		s.eastLongitude = -2147483647.0;
		s.westLongitude = -1.0;
		s.longitudeIncrement = 1.0;
		s.nodeCount = (std::numeric_limits<std::int32_t>::max)();
		return spec;
	}
}

TEST(Ntv2FromMemory, Int32MaxNodeCountWithMissingNodeDataIsRejected)
{
	auto const bytes = buildNtv2GridBytes(makeGridSpecWithOneRowAndInt32MaxNodes(), false);
	EXPECT_LT(bytes.size(), 1000u);
	expectMalformed(bytes, "GS_COUNT");
}

TEST(Ntv2FromMemory, NodeDataSmallerThanTheDeclaredCountIsRejected)
{
	auto const bytes = buildNtv2GridBytes(makeGridSpecWithOneSubgrid());
	expectMalformed(Bytes(bytes.begin(), bytes.end() - 16 - 17), "GS_COUNT");
}

// -------------------------------------------------------------------- limits

TEST(Ntv2FromMemory, SubgridCountAboveTheLimitThrowsLimitExceeded)
{
	GridSpec spec;
	spec.subgrids = { coveringSubgrid("A", 60.0, 1.0f), coveringSubgrid("B", 60.0, 2.0f), coveringSubgrid("C", 60.0, 3.0f) };
	auto const bytes = buildNtv2GridBytes(spec);

	EXPECT_NO_THROW((Ntv2Grid{ asSpan(bytes), "synthetic.gsb", Ntv2Limits{ 3, (std::numeric_limits<std::int64_t>::max)() } }));
	EXPECT_THROW((Ntv2Grid{ asSpan(bytes), "synthetic.gsb", Ntv2Limits{ 2, (std::numeric_limits<std::int64_t>::max)() } }), LimitExceededException);
}

TEST(Ntv2FromMemory, NodeSumAboveTheLimitThrowsLimitExceeded)
{
	// Two subgrids of 16 nodes each.
	GridSpec spec;
	spec.subgrids = { SubgridSpec{}, SubgridSpec{} };
	spec.subgrids[1].name = "SECOND";
	auto const bytes = buildNtv2GridBytes(spec);

	EXPECT_NO_THROW((Ntv2Grid{ asSpan(bytes), "synthetic.gsb", Ntv2Limits{ (std::numeric_limits<std::int32_t>::max)(), 32 } }));
	EXPECT_THROW((Ntv2Grid{ asSpan(bytes), "synthetic.gsb", Ntv2Limits{ (std::numeric_limits<std::int32_t>::max)(), 31 } }), LimitExceededException);
	EXPECT_THROW((Ntv2Grid{ asSpan(bytes), "synthetic.gsb", Ntv2Limits{ (std::numeric_limits<std::int32_t>::max)(), 15 } }), LimitExceededException);
}

TEST(Ntv2FromMemory, NodeLimitIsCheckedBeforeTheNodeDataIsRequired)
{
	auto const bytes = buildNtv2GridBytes(makeGridSpecWithOneRowAndInt32MaxNodes(), false);

	EXPECT_THROW((Ntv2Grid{ asSpan(bytes), "synthetic.gsb", Ntv2Limits{ 10, 1000 } }), LimitExceededException);
	EXPECT_THROW((Ntv2Grid{ asSpan(bytes), "synthetic.gsb" }), UnsupportedFormatException);
}

TEST(Ntv2FromMemory, LimitExceededExceptionIsAnOpenGisException)
{
	GridSpec spec;
	spec.subgrids = { SubgridSpec{}, SubgridSpec{} };
	auto const bytes = buildNtv2GridBytes(spec);
	EXPECT_THROW((Ntv2Grid{ asSpan(bytes), "synthetic.gsb", Ntv2Limits{ 1, 100 } }), OpenGisException);
}

// ---------------------------------------------------------------- file loading

TEST(Ntv2FromMemory, FileConstructorLoadsTheSameGridAsTheSpanConstructor)
{
	DataDirectoryGuard const directory{ "crskit_ntv2_from_memory" };
	auto const spec = makeGridSpecWithOneSubgrid();
	auto const bytes = buildNtv2GridBytes(spec);
	{
		std::ofstream out{ directory.temporaryDirectoryPath / "synthetic.gsb", std::ios::binary };
		out.write(reinterpret_cast<char const*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	}

	Ntv2Grid const fromFile{ std::string{ "synthetic.gsb" } };
	Ntv2Grid const fromMemory{ asSpan(bytes), "synthetic.gsb" };
	EXPECT_EQ("synthetic.gsb", fromFile.GetFileName());

	auto const& s = spec.subgrids[0];
	std::vector<double> const point{ nodeLongitude(s, 1.3), nodeLatitude(s, 0.6) };
	EXPECT_EQ(fromMemory.Direct(point), fromFile.Direct(point));
}

TEST(Ntv2FromMemory, FileConstructorThrowsGridFileNotFoundForMissingFile)
{
	DataDirectoryGuard const directory{ "crskit_ntv2_from_memory_missing" };
	try
	{
		Ntv2Grid const grid{ std::string{ "__does_not_exist__.gsb" } };
		FAIL() << "expected GridFileNotFoundException";
	}
	catch (GridFileNotFoundException const& e)
	{
		EXPECT_EQ("__does_not_exist__.gsb", e.gridFileName);
	}
}

TEST(Ntv2FromMemory, FileConstructorRejectsAMalformedFile)
{
	DataDirectoryGuard const directory{ "crskit_ntv2_from_memory_malformed" };
	{
		std::ofstream out{ directory.temporaryDirectoryPath / "short.gsb", std::ios::binary };
		out << "not an NTv2 grid";
	}
	EXPECT_THROW(Ntv2Grid{ std::string{ "short.gsb" } }, UnsupportedFormatException);

	{
		std::ofstream out{ directory.temporaryDirectoryPath / "empty.gsb", std::ios::binary };
	}
	EXPECT_THROW(Ntv2Grid{ std::string{ "empty.gsb" } }, UnsupportedFormatException);
}

// NTv2 grids installed in the data directory (not versioned): each one that is present must parse.
TEST(Ntv2FromMemory, InstalledGridsParse)
{
	namespace fs = std::filesystem;
	auto const dataDirectoryPath = GetDefaultContext()->dataDirectory;
	auto presentGridCount = 0;
	for (auto const* name : { "BALR2009.gsb", "PENR2009.gsb", "NTv2_0.gsb", "A66 National (13.09.01).gsb" })
	{
		if (!fs::exists(fs::path(dataDirectoryPath) / name))
			continue;
		EXPECT_NO_THROW((Ntv2Grid{ std::string{ name } })) << name;
		presentGridCount++;
	}
	if (presentGridCount == 0)
		GTEST_SKIP() << "no NTv2 grid installed in the data directory";
}
