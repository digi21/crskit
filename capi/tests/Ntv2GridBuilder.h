#pragma once

// Builds synthetic NTv2 grids in memory with the layout of tests/TestNtv2FromMemory.cpp: 11-record overview header,
// 11-record subgrid headers and 16-byte nodes, little-endian; latitudes and longitudes in seconds, longitudes positive west.

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace CrsKitCTests
{
	static_assert(std::endian::native == std::endian::little, "the synthetic NTv2 builder writes little-endian values");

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

	inline void AppendText(Bytes& bytes, std::string text)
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
		// Shift of the node at (row, column); row 0 is the south edge and column 0 the east edge.
		std::function<Shift(int, int)> shift{ [](int, int) { return Shift{ 1.0f, 2.0f }; } };
	};

	struct GridSpec
	{
		std::int32_t overviewRecordCount{ 11 };
		std::vector<SubgridSpec> subgrids{ SubgridSpec{} };
	};

	inline auto RowCount(SubgridSpec const& s) -> int { return 1 + static_cast<int>(std::lround((s.northLatitudeArcSeconds - s.southLatitudeArcSeconds) / s.latitudeIncrementArcSeconds)); }
	inline auto ColumnCount(SubgridSpec const& s) -> int { return 1 + static_cast<int>(std::lround((s.westLongitudeArcSeconds - s.eastLongitudeArcSeconds) / s.longitudeIncrementArcSeconds)); }

	inline auto BuildGrid(GridSpec const& spec) -> Bytes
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
}
