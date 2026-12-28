// Verifies that a missing grid file (geoid/NTv2/NADCON) raises a typed GridFileNotFoundException
// carrying enough information to locate the file (name, searched path, and, when reached through an
// EPSG operation, the operation metadata + INFORMATION_SOURCE).

#include "TestBase.h"
#include "../crskit/CoordinateTransformations/Algorithms/GridFiles/GridGravsoft.h"
#include "../crskit/CoordinateTransformations/Algorithms/GridFiles/Inflate.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>

using namespace CrsKit;

namespace
{
	// Write `value` big-endian to the stream (GTX is big-endian).
	template <typename T>
	void writeBigEndian(std::ostream& os, T value)
	{
		char bytes[sizeof(T)];
		std::memcpy(bytes, &value, sizeof(T));
		if constexpr (std::endian::native == std::endian::little)
			std::reverse(std::begin(bytes), std::end(bytes));
		os.write(bytes, sizeof(T));
	}

	// Write `value` little-endian to the stream (the EGM2008 "_SE" grids are little-endian).
	template <typename T>
	void writeLittleEndian(std::ostream& os, T value)
	{
		char bytes[sizeof(T)];
		std::memcpy(bytes, &value, sizeof(T));
		if constexpr (std::endian::native == std::endian::big)
			std::reverse(std::begin(bytes), std::end(bytes));
		os.write(bytes, sizeof(T));
	}

	// Writes `text` to `filePath` in binary mode, which keeps its line ends.
	void writeTextFile(std::filesystem::path const& filePath, std::string const& text)
	{
		std::ofstream os{ filePath, std::ios::binary };
		os << text;
	}

	// Text of a GRAVSOFT grid: the header line and, for each grid row (north row first), a blank line and its
	// heights (west first) with at most three per line. Lines end in `lineEnd`.
	auto gravsoftText(std::string const& header, int rowCount, int columnCount, auto const& getNodeHeightMetres, std::string const& lineEnd = "\r\n") -> std::string
	{
		auto text = header + lineEnd;
		for (int row = 0; row < rowCount; ++row)
			for (int column = 0; column < columnCount; ++column)
			{
				if (0 == column)
					text += lineEnd;
				text += std::format("  {:.3f}", getNodeHeightMetres(row, column));
				if (2 == column % 3 || column == columnCount - 1)
					text += lineEnd;
			}
		return text;
	}

	auto createGravsoftTransform(std::string const& gridFileName)
	{
		return CrsKit::GetMathTransformFactory()->CreateFromWkt(std::format(
			R"WKT(PARAM_MT["Geographic3DToGravityRelatedHeightGravsoft",PARAMETER["geoid_model_file","{}"]])WKT", gridFileName));
	}

	// Geoid undulation N at a position: H = h - N, so N = -H when h = 0.
	auto undulationAt(auto const& transform, double longitude, double latitude) -> double
	{
		return -transform->Transform(std::vector<double>{ longitude, latitude, 0.0 }).at(0);
	}

	// Writes an AUSGeoid (NTv2) grid of 3 x 3 nodes with a spacing of 1 degree, latitudes from 0 to 2 degrees
	// and longitudes from 0 to 2 degrees. `heightsNorthToSouth` holds the rows from north to south, each from west to east.
	void writeAusGeoidGrid(std::filesystem::path const& gridFilePath, std::array<float, 9> const& heightsNorthToSouth)
	{
		std::ofstream os{ gridFilePath, std::ios::binary };
		auto const writeRecord = [&](std::string_view name, auto value)
		{
			char record[16]{};
			std::memcpy(record, name.data(), name.size());
			std::memcpy(record + 8, &value, sizeof value);
			os.write(record, sizeof record);
		};
		writeRecord("NUM_OREC", std::int32_t{ 11 });
		for (int recordIndex = 1; recordIndex < 11; ++recordIndex)
			writeRecord("UNUSED", std::int32_t{});
		// Subgrid header: four unused records, south and north latitude, east and west longitude (positive west) and the
		// latitude and longitude steps, in seconds of arc, and the node count.
		for (auto const value : { 0.0, 0.0, 0.0, 0.0, 0.0, 7200.0, -7200.0, 0.0, 3600.0, 3600.0 })
			writeRecord("SUBGRID", value);
		writeRecord("GS_COUNT", std::int32_t{ 9 });
		// The nodes go from south to north and from east to west; the first of their four values is the height.
		for (auto nodeIndex = heightsNorthToSouth.size(); nodeIndex-- > 0;)
		{
			float const values[4]{ heightsNorthToSouth[nodeIndex] };
			os.write(reinterpret_cast<char const*>(values), sizeof values);
		}
	}

	// Writes a little-endian GeoTIFF of 3 x 3 nodes in one uncompressed tile, latitudes from 40 to 42 degrees and
	// longitudes from 0 to 2 degrees. `heightsNorthToSouth` holds the rows from north to south; -999 marks a node without data.
	void writeGeoTiffGrid(std::filesystem::path const& gridFilePath, std::array<float, 9> const& heightsNorthToSouth)
	{
		constexpr std::uint16_t asciiType{ 2 }, shortType{ 3 }, longType{ 4 }, doubleType{ 12 };
		constexpr std::uint16_t tagCount{ 13 };
		constexpr std::uint32_t pixelScaleOffset{ 8 + 2 + tagCount * 12 + 4 };
		constexpr std::uint32_t tiePointOffset{ pixelScaleOffset + 3 * sizeof(double) };
		constexpr std::uint32_t noDataOffset{ tiePointOffset + 6 * sizeof(double) };
		constexpr std::uint32_t tileOffset{ noDataOffset + 5 };

		std::ofstream os{ gridFilePath, std::ios::binary };
		auto const writeTag = [&](std::uint16_t tag, std::uint16_t type, std::uint32_t count, std::uint32_t valueOrOffset)
		{
			writeLittleEndian(os, tag);
			writeLittleEndian(os, type);
			writeLittleEndian(os, count);
			writeLittleEndian(os, valueOrOffset);
		};
		os.write("II", 2);
		writeLittleEndian<std::uint16_t>(os, 42);
		writeLittleEndian<std::uint32_t>(os, 8);                 // offset of the image file directory
		writeLittleEndian(os, tagCount);
		writeTag(256, shortType, 1, 3);                          // image width
		writeTag(257, shortType, 1, 3);                          // image length
		writeTag(258, shortType, 1, 32);                         // bits per sample
		writeTag(259, shortType, 1, 1);                          // no compression
		writeTag(277, shortType, 1, 1);                          // samples per pixel
		writeTag(322, shortType, 1, 3);                          // tile width
		writeTag(323, shortType, 1, 3);                          // tile length
		writeTag(324, longType, 1, tileOffset);
		writeTag(325, longType, 1, 9 * sizeof(float));           // tile byte count
		writeTag(339, shortType, 1, 3);                          // IEEE floating point
		writeTag(33550, doubleType, 3, pixelScaleOffset);
		writeTag(33922, doubleType, 6, tiePointOffset);
		writeTag(42113, asciiType, 5, noDataOffset);
		writeLittleEndian<std::uint32_t>(os, 0);                 // no further directory
		for (auto const value : { 1.0, 1.0, 0.0 })
			writeLittleEndian(os, value);
		for (auto const value : { 0.0, 0.0, 0.0, 0.0, 42.0, 0.0 })
			writeLittleEndian(os, value);
		os.write("-999", 5);
		for (auto const height : heightsNorthToSouth)
			writeLittleEndian(os, height);
	}

	// Writes `rowCount` rows of an EGM2008 grid. A FORTRAN record marker precedes and follows the nodes of each row.
	void writeEgm2008Rows(std::filesystem::path const& gridFilePath, int rowCount, int columnCount, auto const& computeNodeUndulation)
	{
		std::ofstream gridFileStream{ gridFilePath, std::ios::binary };
		for (int row = 0; row < rowCount; ++row)
		{
			writeLittleEndian(gridFileStream, 0.0f);
			for (int column = 0; column < columnCount; ++column)
				writeLittleEndian(gridFileStream, static_cast<float>(computeNodeUndulation(row, column)));
			writeLittleEndian(gridFileStream, 0.0f);
		}
	}

	// Point the ambient data directory at a folder for the duration of a test, then restore it.
	struct DataDirectoryGuard
	{
		std::shared_ptr<CrsContext> context{ GetDefaultContext() };
		std::string saved{ context->dataDirectory };
		explicit DataDirectoryGuard(std::string dir) { context->dataDirectory = std::move(dir); }
		~DataDirectoryGuard() { context->dataDirectory = saved; }
	};

	// Name of the 1 arc-minute Earth Gravitational Model 2008 (EGM2008) global grid file in the European Petroleum Survey
	// Group (EPSG) catalogue, used by operation 3859.
	constexpr char kEgm2008GridFileName[]{ "Und_min1x1_egm2008_isw=82_WGS84_TideFree" };

	// Creates an empty temporary directory and sets it as the data directory. On destruction, restores the previous data
	// directory and removes the temporary directory.
	struct TemporaryDataDirectory
	{
		std::filesystem::path directoryPath;
		std::unique_ptr<DataDirectoryGuard> dataDirectoryGuard;

		explicit TemporaryDataDirectory(std::string const& directoryName)
			: directoryPath{ std::filesystem::temp_directory_path() / directoryName }
		{
			std::filesystem::remove_all(directoryPath);
			std::filesystem::create_directories(directoryPath);
			auto directoryPathString = directoryPath.string();
			directoryPathString += '/';
			dataDirectoryGuard = std::make_unique<DataDirectoryGuard>(directoryPathString);
		}

		~TemporaryDataDirectory()
		{
			dataDirectoryGuard.reset();
			std::error_code directoryRemovalError;
			std::filesystem::remove_all(directoryPath, directoryRemovalError);
		}
	};
}
using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::CoordinateTransformations;

// Building an NTv2 transform from WKT that references a non-existent grid file must throw the typed
// exception with the grid file name and the path that was searched.
TEST(GridFile, MissingGridThrowsTypedException)
{
	try
	{
		static_cast<void>(GetMathTransformFactory()->CreateFromWkt(R"WKT(PARAM_MT["NTv2",PARAMETER["Latitude_and_longitude_difference_file","__does_not_exist__.gsb"]])WKT"));
		FAIL() << "expected GridFileNotFoundException";
	}
	catch (GridFileNotFoundException const& e)
	{
		EXPECT_EQ("__does_not_exist__.gsb", e.gridFileName);
		EXPECT_FALSE(e.searchedPath.empty());
	}
}

// The enriched form carries the EPSG operation metadata (code, name, area, information source) in its message.
TEST(GridFile, EnrichedFormCarriesOperationMetadata)
{
	GridFileNotFoundException const e{ "grid.gsb", "/data/grid.gsb", 1803, "OSGB36 to WGS 84 (NTv2)", "United Kingdom", "Ordnance Survey" };

	EXPECT_EQ(1803, e.operationCode);
	EXPECT_EQ("Ordnance Survey", e.informationSource);

	std::string const message = e.what();
	EXPECT_NE(std::string::npos, message.find("1803"));
	EXPECT_NE(std::string::npos, message.find("Ordnance Survey"));
	EXPECT_NE(std::string::npos, message.find("grid.gsb"));
}

// A compound CRS whose vertical is Alicante height (EPSG 5782, the Spanish mainland orthometric height)
// transformed to WGS 84 3D must succeed. Its geoid operation (EPSG 9410, EGM2008 / REDNAP) is catalogued
// with source ETRS89-ESP [REGENTE], not the generic ETRS89/WGS 84, so the datum-equivalent fallback must
// locate it. Before the fix this threw "No transformations between WGS 84 and Alicante height have been found".
// (Requires the REDNAP geoid grid EGM08_REDNAP.txt in the data directory.)
TEST(GridFile, CompoundAlicanteHeightToWgs84UsesRednapGeoid)
{
	auto const source = GetCoordinateSystemAuthorityFactory()->CreateCompoundCoordinateSystem(25830, 5782);
	auto const target = GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(4979);
	ASSERT_NE(nullptr, source);
	ASSERT_NE(nullptr, target);

	auto const ct = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(
		std::dynamic_pointer_cast<CoordinateSystem>(source),
		std::dynamic_pointer_cast<CoordinateSystem>(target));
	ASSERT_NE(nullptr, ct);

	// ETRS89 / UTM zone 30N easting/northing in central mainland Spain, orthometric height 0.
	auto const out = ct->GetMathTransform()->Transform(std::vector<double>{ 500000.0, 4400000.0, 0.0 });
	ASSERT_EQ(3u, out.size());

	// WGS 84 latitude / longitude / ellipsoidal height. With H = 0, h equals the geoid undulation
	// N (about +50 m in mainland Spain), so the geoid grid was actually applied.
	EXPECT_GT(out[0], 35.0);  EXPECT_LT(out[0], 44.0);   // latitude
	EXPECT_GT(out[1], -10.0); EXPECT_LT(out[1], 5.0);    // longitude
	EXPECT_GT(out[2], 30.0);  EXPECT_LT(out[2], 70.0);   // ellipsoidal height ~ geoid undulation
}

// ETRS89 / UTM zone 30N + Alicante height (EPSG 25830 + 5782) to ETRS89 geographic 3D (4937), WGS 84 geographic 3D (4979)
// and ETRS89 geocentric (4936), and Alicante height to ETRS89 geographic 3D, all need the REDNAP geoid grid of EPSG
// operation 9410. With the grid installed, the EPSG 4937 and 4979 results match within 1e-9 degrees for latitude and longitude
// and 1e-6 m for ellipsoidal height; the EPSG 4936 result matches the conversion of the EPSG 4937 result within 1e-6 m per coordinate.
TEST(GridFile, CompoundAlicanteHeightToGeographic3DAndGeocentricUseRednapGeoid)
{
	if (!IsGridFileInstalled("EGM08_REDNAP.txt"))
		GTEST_SKIP() << "EGM08_REDNAP.txt not installed in the data directory";

	auto const factory = GetCoordinateSystemAuthorityFactory();
	auto const source = std::dynamic_pointer_cast<CoordinateSystem>(factory->CreateCompoundCoordinateSystem(25830, 5782));
	auto const transform = [&](int targetCode)
	{
		return GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(source, factory->CreateCoordinateSystem(targetCode))
			->GetMathTransform()->Transform(std::vector<double>{ 500000.0, 4400000.0, 0.0 });
	};

	auto const etrs89GeographicCoordinates = transform(4937);
	auto const wgs84GeographicCoordinates = transform(4979);
	ASSERT_EQ(3u, etrs89GeographicCoordinates.size());
	EXPECT_NEAR(wgs84GeographicCoordinates[0], etrs89GeographicCoordinates[0], 1e-9);
	EXPECT_NEAR(wgs84GeographicCoordinates[1], etrs89GeographicCoordinates[1], 1e-9);
	EXPECT_NEAR(wgs84GeographicCoordinates[2], etrs89GeographicCoordinates[2], 1e-6);
	EXPECT_GT(etrs89GeographicCoordinates[2], 30.0);
	EXPECT_LT(etrs89GeographicCoordinates[2], 70.0);

	auto const geocentricCoordinates = transform(4936);
	auto const expectedGeocentricCoordinates = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(factory->CreateCoordinateSystem(4937), factory->CreateCoordinateSystem(4936))
		->GetMathTransform()->Transform(etrs89GeographicCoordinates);
	ASSERT_EQ(3u, geocentricCoordinates.size());
	for (std::size_t coordinateIndex = 0; coordinateIndex < 3; ++coordinateIndex)
		EXPECT_NEAR(expectedGeocentricCoordinates[coordinateIndex], geocentricCoordinates[coordinateIndex], 1e-6);

	// Alicante height to ETRS89 geographic 3D receives and returns three coordinates in the axes of EPSG 4937: latitude,
	// longitude and height.
	auto const geographicCoordinatesFromAlicanteHeight = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(factory->CreateCoordinateSystem(5782), factory->CreateCoordinateSystem(4937))
		->GetMathTransform()->Transform(std::vector<double>{ etrs89GeographicCoordinates[0], etrs89GeographicCoordinates[1], 0.0 });
	ASSERT_EQ(3u, geographicCoordinatesFromAlicanteHeight.size());
	EXPECT_NEAR(etrs89GeographicCoordinates[2], geographicCoordinatesFromAlicanteHeight[2], 1e-6);
}

// Without the REDNAP geoid grid in the data directory, creating a transformation from EPSG 25830 + 5782 to EPSG 4937, 4979 or 4936, or
// from EPSG 5782 to EPSG 4937, throws GridFileNotFoundException with the grid file name and the EPSG operation that needs it.
TEST(GridFile, CompoundAlicanteHeightWithoutTheRednapGridThrowsGridFileNotFoundException)
{
	TemporaryDataDirectory const directory{ "crskit_grid_rednap_missing" };

	auto const factory = GetCoordinateSystemAuthorityFactory();
	auto const compound = std::dynamic_pointer_cast<CoordinateSystem>(factory->CreateCompoundCoordinateSystem(25830, 5782));
	std::vector<std::pair<std::shared_ptr<CoordinateSystem>, int>> const transformationCrsPairs{ { compound, 4937 }, { compound, 4979 }, { compound, 4936 }, { factory->CreateCoordinateSystem(5782), 4937 } };
	for (auto const& [source, targetCode] : transformationCrsPairs)
	{
		try
		{
			static_cast<void>(GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(source, factory->CreateCoordinateSystem(targetCode)));
			ADD_FAILURE() << source->GetName() << " to " << targetCode << ": expected GridFileNotFoundException";
		}
		catch (GridFileNotFoundException const& e)
		{
			EXPECT_EQ("EGM08_REDNAP.txt", e.gridFileName) << targetCode;
			EXPECT_EQ(9410, e.operationCode) << targetCode;
			EXPECT_NE(std::string::npos, std::string{ e.what() }.find("EGM08_REDNAP.txt")) << targetCode;
		}
	}
}

// The EGM2008 global geoid grids are named in the EPSG catalogue with or without the ".gz" download
// suffix (e.g. "Und_min1x1_egm2008_isw=82_WGS84_TideFree"), and come in several arc-minute
// resolutions. The loader must recognise all of these, deriving the grid size from the resolution in
// the name. "Recognised" here means it does NOT reject the name as an unsupported format: it either
// builds (grid installed) or reports the grid missing (GridFileNotFoundException).
TEST(GridFile, Egm2008GlobalGridNamesAreRecognized)
{
	for (auto const* const name : { "Und_min1x1_egm2008_isw=82_WGS84_TideFree",
	                                "Und_min1x1_egm2008_isw=82_WGS84_TideFree.gz",
	                                "Und_min2.5x2.5_egm2008_isw=82_WGS84_TideFree" })
	{
		auto const wkt = std::format(
			R"WKT(PARAM_MT["Geographic3DToGravityRelatedHeightEGM2008",PARAMETER["geoid_model_file","{}"]])WKT", name);
		try
		{
			static_cast<void>(GetMathTransformFactory()->CreateFromWkt(wkt));
			// Built successfully: the grid is installed. Fine — the name was recognised.
		}
		catch (GridFileNotFoundException const&) { /* recognised, grid not installed: fine */ }
		catch (UnsupportedFormatException const&) { FAIL() << "EGM2008 name not recognised: " << name; }
	}
}

// A synthetic EGM2008 global grid must be read and applied. The file is a FORTRAN unformatted
// sequential binary: each of the `rows` records is `cols` little-endian floats bracketed by a 4-byte
// record-length marker at each end (cols+2 floats per row, which the reader skips), so the byte size
// is rows*(cols+2)*4 == 8*rows². Regression guard: the size gate once assumed rows*cols*4 (no markers)
// while the reader skipped them, so a real NGA grid was rejected before it could ever be read.
TEST(GridFile, Egm2008SyntheticGridIsReadAndApplied)
{
	namespace fs = std::filesystem;
	auto const dir = fs::temp_directory_path() / "crskit_egm2008_test";
	fs::create_directories(dir);
	// rows=101, cols=2*(rows-1)=200 -> 8*rows² = 81608 bytes. Large enough for the reader's 100-wide
	// tile cache. Constant undulation 50 m, so any interpolation yields exactly 50.
	auto const name = std::string{ "Und_min1x1_egm2008_isw=82_WGS84_TideFree" };
	auto const file = dir / name;
	{
		std::ofstream os{ file, std::ios::binary };
		for (int r = 0; r < 101; ++r)
		{
			writeLittleEndian<float>(os, 0.0f);                        // leading FORTRAN record marker (skipped)
			for (int c = 0; c < 200; ++c) writeLittleEndian<float>(os, 50.0f);
			writeLittleEndian<float>(os, 0.0f);                        // trailing FORTRAN record marker (skipped)
		}
	}
	ASSERT_EQ(81608u, fs::file_size(file));

	auto dirStr = dir.string();
	dirStr += '/';
	DataDirectoryGuard guard{ dirStr };

	auto const mt = GetMathTransformFactory()->CreateFromWkt(std::format(
		R"WKT(PARAM_MT["Geographic3DToGravityRelatedHeightEGM2008",PARAMETER["geoid_model_file","{}"]])WKT", name));
	ASSERT_NE(nullptr, mt);

	// Input {longitude, latitude, ellipsoidal height}; N = 50 everywhere, so H = h - N = 100 - 50 = 50.
	auto const out = mt->Transform(std::vector<double>{ 0.0, 0.0, 100.0 });
	ASSERT_EQ(1u, out.size());
	EXPECT_NEAR(50.0, out[0], 1e-3);

	std::error_code ec;
	fs::remove(file, ec);
	fs::remove(dir, ec);
}

// The EGM2008 reader caches a block of 100 x 100 nodes around the first point. A second point whose cell lies on a limit of that
// block, or outside it, must be interpolated from the four nodes of its own cell.
TEST(GridFile, Egm2008CellsOnTheLimitsOfTheCachedBlockUseTheirOwnNodes)
{
	constexpr int kRowCount{ 361 };
	constexpr int kColumnCount{ 720 };
	constexpr double kNodeSpacingDegrees{ 0.5 };
	TemporaryDataDirectory const dataDirectory{ "crskit_egm2008_cached_block_test" };
	auto const computeNodeUndulation = [](int row, int column) { return 10.0f * row + column % kColumnCount; };
	writeEgm2008Rows(dataDirectory.directoryPath / kEgm2008GridFileName, kRowCount, kColumnCount, computeNodeUndulation);

	struct Cell { int row, column; };
	// Undulation at the centre of a cell: the mean of its four nodes. The last cell of a row uses the first column.
	auto const computeExpectedCellCentreUndulation = [&](Cell const& cell)
	{
		return (computeNodeUndulation(cell.row, cell.column) + computeNodeUndulation(cell.row, cell.column + 1)
			+ computeNodeUndulation(cell.row + 1, cell.column) + computeNodeUndulation(cell.row + 1, cell.column + 1)) / 4.0;
	};
	auto const computeUndulationAtCellCentre = [&](auto const& transform, Cell const& cell)
	{
		return undulationAt(transform, (cell.column + 0.5) * kNodeSpacingDegrees, 90.0 - (cell.row + 0.5) * kNodeSpacingDegrees);
	};

	std::vector<int> offsets;
	for (int offset = -101; offset <= 101; ++offset)
		if (std::abs(offset) < 2 || (std::abs(offset) > 47 && std::abs(offset) < 53) || std::abs(offset) > 97)
			offsets.push_back(offset);

	for (auto const& firstCell : { Cell{ 180, 300 }, Cell{ 0, 0 }, Cell{ 0, 719 }, Cell{ 359, 0 }, Cell{ 359, 719 } })
		for (auto const rowOffset : offsets)
			for (auto const columnOffset : offsets)
			{
				Cell const secondCell{ firstCell.row + rowOffset, firstCell.column + columnOffset };
				if (secondCell.row < 0 || secondCell.row >= kRowCount - 1 || secondCell.column < 0 || secondCell.column >= kColumnCount)
					continue;

				// Each transform has its own cache.
				auto const transform = GetMathTransformFactory()->CreateFromWkt(std::format(
					R"WKT(PARAM_MT["Geographic3DToGravityRelatedHeightEGM2008",PARAMETER["geoid_model_file","{}"]])WKT", kEgm2008GridFileName));
				ASSERT_NEAR(computeExpectedCellCentreUndulation(firstCell), computeUndulationAtCellCentre(transform, firstCell), 0.01);
				ASSERT_NEAR(computeExpectedCellCentreUndulation(secondCell), computeUndulationAtCellCentre(transform, secondCell), 0.01)
					<< "first cell: row " << firstCell.row << ", column " << firstCell.column
					<< "; second cell: row " << secondCell.row << ", column " << secondCell.column;
			}
}

// The size of a truncated EGM2008 file matches no grid, so the reader takes the grid dimensions from the file name. Each call to
// undulationAt whose cached block includes a missing row must throw UnsupportedFormatException, without changing the undulations
// returned for other points.
TEST(GridFile, Egm2008TruncatedGridThrowsWhenTheCachedBlockIncludesMissingRows)
{
	constexpr char kGridFileName[]{ "Und_min30x30_egm2008_isw=82_WGS84_TideFree" };   // 361 rows and 720 columns
	constexpr int kColumnCount{ 720 };
	constexpr int kWrittenRowCount{ 200 };
	TemporaryDataDirectory const dataDirectory{ "crskit_egm2008_truncated_test" };
	writeEgm2008Rows(dataDirectory.directoryPath / kGridFileName, kWrittenRowCount, kColumnCount, [](int row, int column) { return 10 * row + column; });

	auto const transform = GetMathTransformFactory()->CreateFromWkt(std::format(
		R"WKT(PARAM_MT["Geographic3DToGravityRelatedHeightEGM2008",PARAMETER["geoid_model_file","{}"]])WKT", kGridFileName));
	EXPECT_NEAR(120.0, undulationAt(transform, 10.0, 85.0), 0.01);                                                      // row 10
	for (int attempt = 0; attempt < 2; ++attempt)
	{
		EXPECT_THROW(static_cast<void>(undulationAt(transform, 10.0, 5.0)), UnsupportedFormatException) << attempt;     // row 170
		EXPECT_THROW(static_cast<void>(undulationAt(transform, 10.0, -60.0)), UnsupportedFormatException) << attempt;   // row 300
	}
	EXPECT_NEAR(120.0, undulationAt(transform, 10.0, 85.0), 0.01);
}

// Transforming a geographic 3D CRS to a vertical one (a geoid model) must honour the axis order the
// CRS declares. The geoid interpolates its grid at (longitude, latitude), but EPSG 4979 declares its
// axes as (Lat, Lon, h), so the coordinates have to be swapped on the way in. They were not: the EPSG
// shortcut in the factory handed back the geoid operation raw, sampling the geoid at the transposed
// point -- over Madrid that is an undulation of -32 m instead of +52 m, an 84 m error in the height.
//
// The grid here varies with longitude and is flat in latitude, so a transposed sample gives a
// different answer and the test can tell. The expected height comes from the algorithm itself, fed
// explicitly in (longitude, latitude) order: what is asserted is that the CRS-level transformation
// agrees with it when fed in the order the CRS declares.
TEST(GridFile, Geographic3DToVerticalHonoursTheDeclaredAxisOrder)
{
	namespace fs = std::filesystem;
	auto const dir = fs::temp_directory_path() / "crskit_geoid_axis_test";
	fs::create_directories(dir);

	// EPSG operation 3859 ("WGS 84 to EGM2008 height (2)") names this grid; the reader takes the
	// geometry from the file size (rows=101, cols=200), not from the name.
	auto const name = std::string{ "Und_min1x1_egm2008_isw=82_WGS84_TideFree" };
	auto const file = dir / name;
	{
		std::ofstream os{ file, std::ios::binary };
		for (int r = 0; r < 101; ++r)
		{
			writeLittleEndian<float>(os, 0.0f);
			for (int c = 0; c < 200; ++c)
				writeLittleEndian<float>(os, static_cast<float>(c));  // undulation varies along longitude only
			writeLittleEndian<float>(os, 0.0f);
		}
	}
	ASSERT_EQ(81608u, fs::file_size(file));

	auto directory = dir.string();
	directory += '/';
	DataDirectoryGuard const guard{ directory };

	constexpr auto latitude = 40.416775;   // Madrid
	constexpr auto longitude = -3.703790;
	constexpr auto ellipsoidal = 700.0;

	auto const geoid = GetMathTransformFactory()->CreateFromWkt(std::format(
		R"WKT(PARAM_MT["Geographic3DToGravityRelatedHeightEGM2008",PARAMETER["geoid_model_file","{}"]])WKT", name));
	ASSERT_NE(nullptr, geoid);

	auto const expected = geoid->Transform({ longitude, latitude, ellipsoidal }).at(0);
	auto const transposed = geoid->Transform({ latitude, longitude, ellipsoidal }).at(0);
	ASSERT_GT(std::fabs(expected - transposed), 1.0) << "the grid must not be flat in longitude, or the test proves nothing";

	CoordinateTransformationOptions options;
	options.selectOperation = [](std::string const&, std::string const&, std::vector<CoordinateOperation> const&) { return 3859; };

	auto const source = GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(4979);  // (Lat, Lon, h)
	auto const target = GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(3855);  // EGM2008 height
	auto const transformation = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(source, target, options);

	// A 3D point comes back 3D: the horizontal coordinates carried through, the height converted.
	auto const result = transformation->GetMathTransform()->Transform({ latitude, longitude, ellipsoidal });
	ASSERT_EQ(3u, result.size());
	EXPECT_NEAR(latitude, result[0], 1e-9);
	EXPECT_NEAR(longitude, result[1], 1e-9);
	EXPECT_NEAR(expected, result[2], 1e-6);

	std::error_code ec;
	fs::remove(file, ec);
	fs::remove(dir, ec);
}

// A synthetic ".gtx" geoid grid must be read (big-endian header + data, stored south-to-north) and
// bilinearly interpolated, then applied by the (gtx) geoid method to convert ellipsoidal to
// orthometric height. Exercises the whole gtx path: method registration, content/name recognition,
// the binary reader (endianness + row orientation) and the interpolation.
TEST(GridFile, GtxSyntheticGridIsReadAndInterpolated)
{
	namespace fs = std::filesystem;
	auto const dir = fs::temp_directory_path() / "crskit_gtx_test";
	fs::create_directories(dir);
	auto const file = dir / "synthetic.gtx";
	{
		std::ofstream os{ file, std::ios::binary };
		writeBigEndian<double>(os, 40.0);       // south-edge latitude
		writeBigEndian<double>(os, -4.0);       // west-edge longitude
		writeBigEndian<double>(os, 1.0);        // latitude step
		writeBigEndian<double>(os, 1.0);        // longitude step
		writeBigEndian<std::int32_t>(os, 2);    // rows
		writeBigEndian<std::int32_t>(os, 2);    // columns
		writeBigEndian<float>(os, 10.0f); writeBigEndian<float>(os, 20.0f);  // south row (lat 40): W, E
		writeBigEndian<float>(os, 30.0f); writeBigEndian<float>(os, 40.0f);  // north row (lat 41): W, E
	}

	auto dirStr = dir.string();
	dirStr += '/';
	DataDirectoryGuard guard{ dirStr };

	auto const mt = GetMathTransformFactory()->CreateFromWkt(
		R"WKT(PARAM_MT["Geographic3DToGravityRelatedHeightGtx",PARAMETER["geoid_model_file","synthetic.gtx"]])WKT");
	ASSERT_NE(nullptr, mt);

	// Grid centre (lon -3.5, lat 40.5): bilinear of {10,20,30,40} = 25. So H = h - N = 100 - 25 = 75.
	auto const out = mt->Transform(std::vector<double>{ -3.5, 40.5, 100.0 });
	ASSERT_EQ(1u, out.size());
	EXPECT_NEAR(75.0, out[0], 1e-6);

	std::error_code ec;
	fs::remove(file, ec);
	fs::remove(dir, ec);
}

// A GTX node with the value -88.8888 or with a magnitude greater than 1000 m has no data: where it has a weight
// greater than 0 the transform throws, and it does not take part in the undulation of a point on another node.
TEST(GridFile, GtxThrowsWhereANodeWithoutDataHasPositiveWeight)
{
	TemporaryDataDirectory const directory{ "crskit_no_data_gtx" };

	for (float const noDataUndulation : { -88.8888f, -2147479936.0f, 1e30f })
	{
		{
			std::ofstream os{ directory.directoryPath / "nodata.gtx", std::ios::binary };
			for (double const headerValue : { 40.0, 0.0, 1.0, 1.0 })         // south latitude, west longitude and the two steps
				writeBigEndian(os, headerValue);
			writeBigEndian<std::int32_t>(os, 2);                             // rows
			writeBigEndian<std::int32_t>(os, 3);                             // columns
			for (float const undulation : { 10.0f, -88.8887f, 30.0f })       // row of latitude 40 degrees, west to east
				writeBigEndian(os, undulation);
			for (float const undulation : { 40.0f, 50.0f, noDataUndulation })  // row of latitude 41 degrees, west to east
				writeBigEndian(os, undulation);
		}
		auto const gtxTransform = GetMathTransformFactory()->CreateFromWkt(
			R"WKT(PARAM_MT["Geographic3DToGravityRelatedHeightGtx",PARAMETER["geoid_model_file","nodata.gtx"]])WKT");

		EXPECT_THROW(static_cast<void>(undulationAt(gtxTransform, 1.5, 40.5)), CoordinateOutsideDomainException) << noDataUndulation;
		EXPECT_NEAR(50.0, undulationAt(gtxTransform, 1.0, 41.0), 1e-5) << noDataUndulation;
		EXPECT_NEAR(-88.8887, undulationAt(gtxTransform, 1.0, 40.0), 1e-5) << noDataUndulation;
	}
}

// A GRAVSOFT text grid is read north row first and west to east, whatever its line structure, and is bilinearly
// interpolated. Every node has a different height, so a flipped or transposed grid gives other values.
TEST(GridFile, GravsoftSyntheticGridIsReadAndInterpolated)
{
	TemporaryDataDirectory const directory{ "crskit_gravsoft_synthetic" };

	// Latitudes 40 to 43 and longitudes -4 to 0 with a step of 1 degree: 4 rows and 5 columns.
	auto const height = [](int row, int column) { return 10.0 + 7.0 * row + 1.3 * column + 0.11 * row * column; };
	writeTextFile(directory.directoryPath / "synthetic.gri", gravsoftText("   40.000000   43.000000   -4.000000    0.000000    1.000000    1.000000", 4, 5, height));
	auto const mt = createGravsoftTransform("synthetic.gri");
	ASSERT_NE(nullptr, mt);

	EXPECT_NEAR(height(0, 0), undulationAt(mt, -4.0, 43.0), 1e-5);   // north-west
	EXPECT_NEAR(height(0, 4), undulationAt(mt, 0.0, 43.0), 1e-5);    // north-east
	EXPECT_NEAR(height(3, 0), undulationAt(mt, -4.0, 40.0), 1e-5);   // south-west
	EXPECT_NEAR(height(3, 4), undulationAt(mt, 0.0, 40.0), 1e-5);    // south-east
	EXPECT_NEAR(height(1, 2), undulationAt(mt, -2.0, 42.0), 1e-5);   // interior node
	EXPECT_NEAR((height(1, 2) + height(1, 3) + height(2, 2) + height(2, 3)) / 4.0, undulationAt(mt, -1.5, 41.5), 1e-5);
}

// The header steps may be rounded (0.333 for a third of a degree): the node spacing comes from the limits and the
// node counts. With the header step, the south row would be outside the grid and the other rows displaced.
TEST(GridFile, GravsoftRoundedHeaderStepKeepsTheNodesOnTheLimits)
{
	TemporaryDataDirectory const directory{ "crskit_gravsoft_rounded_step" };

	auto const height = [](int row, int column) { return 100.0 * row + column; };
	writeTextFile(directory.directoryPath / "rounded.gri", gravsoftText("0 3 0 3 0.333 0.333", 10, 10, height, "\n"));
	auto const mt = createGravsoftTransform("rounded.gri");

	EXPECT_NEAR(900.0, undulationAt(mt, 0.0, 0.0), 1e-4);                 // south-west node
	EXPECT_NEAR(909.0, undulationAt(mt, 3.0, 0.0), 1e-4);                 // south-east node
	EXPECT_NEAR(9.0, undulationAt(mt, 3.0, 3.0), 1e-4);                   // north-east node
	EXPECT_NEAR(805.0, undulationAt(mt, 5.0 / 3.0, 1.0 / 3.0), 1e-4);     // row 8, column 5
}

// A height of 9999 marks a node without data: a point where such a node has a weight greater than 0 cannot be
// converted.
TEST(GridFile, GravsoftNodeWithoutDataIsOutsideTheDomain)
{
	TemporaryDataDirectory const directory{ "crskit_gravsoft_no_data" };

	auto const height = [](int row, int column) { return 0 == row && 0 == column ? 9999.0 : 20.0; };
	writeTextFile(directory.directoryPath / "nodata.gri", gravsoftText("40 42 0 2 1 1", 3, 3, height));
	auto const mt = createGravsoftTransform("nodata.gri");

	EXPECT_THROW(static_cast<void>(undulationAt(mt, 0.5, 41.5)), CoordinateOutsideDomainException);   // north-west cell
	EXPECT_NEAR(20.0, undulationAt(mt, 1.5, 41.5), 1e-5);
	EXPECT_NEAR(20.0, undulationAt(mt, 0.5, 40.5), 1e-5);
}

// The header must be followed by exactly rows * columns numbers.
TEST(GridFile, GravsoftMalformedGridIsUnsupported)
{
	TemporaryDataDirectory const directory{ "crskit_gravsoft_malformed" };

	std::string const header{ "40 42 0 2 1 1\n" };
	std::vector<std::pair<std::string, std::string>> const files{
		{ "truncated.gri", header + "1 2 3 4 5 6 7 8\n" },
		{ "header_only.gri", header },
		{ "extra_value.gri", header + "1 2 3 4 5 6 7 8 9 10\n" },
		{ "not_a_number.gri", header + "1 2 3 4 abc 6 7 8 9\n" },
		{ "number_with_suffix.gri", header + "1 2 3 4 5 6 7 8 9x\n" },
		{ "not_finite.gri", header + "1 2 3 4 nan 6 7 8 9\n" },
		{ "south_above_north.gri", "42.0 40.0 0.0 2.0 1.0 1.0\n1 2 3 4 5 6 7 8 9\n" },
		{ "step_does_not_fit.gri", "40.0 42.0 0.0 2.0 0.8 1.0\n1 2 3 4 5 6 7 8 9\n" },
		{ "too_many_nodes.gri", "40.0 42.0 0.0 2.0 0.00001 0.00001\n1 2 3 4 5 6 7 8 9\n" },
	};
	// The same header with its nine heights is accepted.
	writeTextFile(directory.directoryPath / "complete.gri", header + "1 2 3 4 5 6 7 8 9\n");
	EXPECT_NO_THROW(static_cast<void>(createGravsoftTransform("complete.gri")));

	for (auto const& [fileName, text] : files)
	{
		writeTextFile(directory.directoryPath / fileName, text);
		EXPECT_THROW(static_cast<void>(createGravsoftTransform(fileName)), UnsupportedFormatException) << fileName;
	}
}

TEST(GridFile, GravsoftAbsentGridIsReportedMissing)
{
	TemporaryDataDirectory const directory{ "crskit_gravsoft_absent" };

	for (std::string const fileName : { "absent.gri", "ABSENT.GRA" })
	{
		try
		{
			static_cast<void>(createGravsoftTransform(fileName));
			ADD_FAILURE() << fileName << ": expected GridFileNotFoundException";
		}
		catch (GridFileNotFoundException const& e)
		{
			EXPECT_EQ(fileName, e.gridFileName);
		}
	}
}

// A longitude outside the limits of the grid is shifted by 360 degrees when the shifted longitude is inside them: some
// GRAVSOFT grids give longitudes from 0 to 360 degrees.
TEST(GridFile, GravsoftLongitudeIsShiftedByAWholeTurnIntoTheGrid)
{
	TemporaryDataDirectory const directory{ "crskit_gravsoft_longitude" };

	auto const height = [](int, int column) { return 30.0 + column; };
	writeTextFile(directory.directoryPath / "east.gra", gravsoftText("40 42 350 354 1 1", 3, 5, height));
	writeTextFile(directory.directoryPath / "west.gri", gravsoftText("40 42 -10 -6 1 1", 3, 5, height));

	auto const east = createGravsoftTransform("east.gra");
	EXPECT_NEAR(32.0, undulationAt(east, -8.0, 41.0), 1e-5);
	EXPECT_NEAR(32.0, undulationAt(east, 352.0, 41.0), 1e-5);
	EXPECT_THROW(static_cast<void>(undulationAt(east, -20.0, 41.0)), CoordinateOutsideDomainException);

	auto const west = createGravsoftTransform("west.gri");
	EXPECT_NEAR(32.0, undulationAt(west, 352.0, 41.0), 1e-5);
}

// GravsoftFactory is consulted before RednapFactory, so looksLikeGravsoft must reject the headers of the REDNAP grids,
// which give the origin, the cell size in minutes and the node counts.
TEST(GridFile, GravsoftRecognitionRejectsRednapHeaders)
{
	using CrsKit::CoordinateTransformations::Algorithms::GravityRelatedHeightEGM2008GridFiles::GridGravsoft;
	TemporaryDataDirectory const directory{ "crskit_gravsoft_recognition" };

	auto const filePath = directory.directoryPath / "header.txt";
	for (auto const* const rednapHeader : { "      44.000000   350.500000    1.000    1.000    541    841\r\n 48.381\r\n",
	                                        "      29.500000   341.500000    1.000    1.000    121    331\r\n 35.211\r\n" })
	{
		writeTextFile(filePath, rednapHeader);
		EXPECT_FALSE(GridGravsoft::looksLikeGravsoft(filePath)) << rednapHeader;
	}
	writeTextFile(filePath, "51 56 -11 -5 1 1\n");
	EXPECT_TRUE(GridGravsoft::looksLikeGravsoft(filePath));
}

// EPSG operation 7959, ETRS89-IRE [ETRF2000] (EPSG 4943) to Malin Head height (EPSG 5731), uses the method OSGM15-Ire
// (EPSG 1072) with the GRAVSOFT grid OSGM15_Malin.gri. The synthetic grid varies with latitude and longitude.
TEST(GridFile, GravsoftOsgm15IreOperationConvertsEllipsoidalToMalinHeadHeight)
{
	TemporaryDataDirectory const directory{ "crskit_gravsoft_malin" };

	auto const undulation = [](double latitude, double longitude) { return 55.0 + 0.8 * (latitude - 51.0) - 0.6 * (longitude + 11.5); };
	auto const height = [&](int row, int column) { return undulation(56.0 - 0.5 * row, -11.5 + 0.5 * column); };
	writeTextFile(directory.directoryPath / "OSGM15_Malin.gri", gravsoftText("51.000000 56.000000 -11.500000 -5.000000 0.500000 0.500000", 11, 14, height));

	auto const factory = GetCoordinateSystemAuthorityFactory();
	auto const transformation = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(
		factory->CreateCoordinateSystem(4943), factory->CreateCoordinateSystem(5731));
	ASSERT_NE(nullptr, transformation);

	constexpr auto latitude = 53.35;
	constexpr auto longitude = -6.26;
	constexpr auto ellipsoidalHeight = 100.0;

	auto const mt = transformation->GetMathTransform();
	EXPECT_NE(std::string::npos, mt->GetWkt().find("Geographic3DToGravityRelatedHeightOSGM15Ire")) << mt->GetWkt();
	auto const result = mt->Transform({ latitude, longitude, ellipsoidalHeight });
	ASSERT_EQ(3u, result.size());
	EXPECT_NEAR(latitude, result[0], 1e-9);
	EXPECT_NEAR(longitude, result[1], 1e-9);
	EXPECT_NEAR(ellipsoidalHeight - undulation(latitude, longitude), result[2], 1e-3);

	auto const inverseResult = mt->GetInverse()->Transform(result);
	ASSERT_EQ(3u, inverseResult.size());
	EXPECT_NEAR(latitude, inverseResult[0], 1e-9);
	EXPECT_NEAR(longitude, inverseResult[1], 1e-9);
	EXPECT_NEAR(ellipsoidalHeight, inverseResult[2], 1e-9);
}

// The Ordnance Survey grid OSGM15_Malin.gri against the undulations interpolated in its PROJ GeoTIFF conversion
// (uk_os_OSGM15_Malin.tif), decoded independently of crskit. Skipped when the grid is not installed (not versioned).
TEST(GridFile, GravsoftMalinHeadGridMatchesTheProjGeoTiff)
{
	if (!IsGridFileInstalled("OSGM15_Malin.gri"))
		GTEST_SKIP() << "OSGM15_Malin.gri not installed in the data directory";

	auto const mt = createGravsoftTransform("OSGM15_Malin.gri");
	ASSERT_NE(nullptr, mt);

	EXPECT_NEAR(56.1266, undulationAt(mt, -6.26, 53.35), 0.002);
	EXPECT_NEAR(57.2010, undulationAt(mt, -8.48, 51.90), 0.002);
	EXPECT_NEAR(57.3877, undulationAt(mt, -9.05, 53.27), 0.002);
	EXPECT_NEAR(57.3159, undulationAt(mt, -7.32, 55.00), 0.002);
	EXPECT_NEAR(58.5649, undulationAt(mt, -10.0, 52.00), 0.002);
}

// A node without data does not take part in the value of a point on a node with data or on the side that joins two
// of them.
TEST(GridFile, PointOnNodesWithDataNextToANodeWithoutDataIsConverted)
{
	TemporaryDataDirectory const directory{ "crskit_no_data_zero_weight" };

	// Latitudes from 40 to 42 degrees and longitudes from 0 to 2 degrees; rows from north to south.
	std::string const header{ "40 42 0 2 1 1\n" };
	writeTextFile(directory.directoryPath / "north_east.gri", header + "11 12 9999\n21 22 23\n31 32 33\n");
	writeTextFile(directory.directoryPath / "south_west.gri", header + "11 12 13\n21 22 23\n9999 32 33\n");
	writeTextFile(directory.directoryPath / "south_east.gri", header + "11 12 13\n21 22 23\n31 32 9999\n");

	auto const northEast = createGravsoftTransform("north_east.gri");
	EXPECT_NO_THROW(EXPECT_NEAR(12.0, undulationAt(northEast, 1.0, 42.0), 1e-5));
	EXPECT_NO_THROW(EXPECT_NEAR(17.0, undulationAt(northEast, 1.0, 41.5), 1e-5));

	auto const southWest = createGravsoftTransform("south_west.gri");
	EXPECT_NO_THROW(EXPECT_NEAR(21.0, undulationAt(southWest, 0.0, 41.0), 1e-5));
	EXPECT_NO_THROW(EXPECT_NEAR(21.5, undulationAt(southWest, 0.5, 41.0), 1e-5));

	auto const southEast = createGravsoftTransform("south_east.gri");
	EXPECT_NO_THROW(EXPECT_NEAR(23.0, undulationAt(southEast, 2.0, 41.0), 1e-5));
	EXPECT_NO_THROW(EXPECT_NEAR(32.0, undulationAt(southEast, 1.0, 40.0), 1e-5));
}

TEST(GridFile, AusGeoidThrowsWhereANodeWithoutDataHasPositiveWeight)
{
	TemporaryDataDirectory const directory{ "crskit_no_data_ausgeoid" };

	writeAusGeoidGrid(directory.directoryPath / "nodata.gsb", { 11, 12, 13, 21, 22, 23, 31, 32, -999 });
	auto const ausGeoidTransform = GetMathTransformFactory()->CreateFromWkt(
		R"WKT(PARAM_MT["Geographic3DToGravityRelatedHeightAUSGeoidV2",PARAMETER["geoid_model_file","nodata.gsb"]])WKT");

	EXPECT_THROW(static_cast<void>(undulationAt(ausGeoidTransform, 1.5, 0.5)), CoordinateOutsideDomainException);
	EXPECT_NEAR(22.0, undulationAt(ausGeoidTransform, 1.0, 1.0), 1e-5);
}

TEST(GridFile, GtgThrowsWhereANodeWithoutDataHasPositiveWeight)
{
	TemporaryDataDirectory const directory{ "crskit_no_data_gtg" };

	writeGeoTiffGrid(directory.directoryPath / "nodata.tif", { 11, 12, 13, 21, 22, 23, 31, 32, -999 });
	auto const gtgTransform = GetMathTransformFactory()->CreateFromWkt(
		R"WKT(PARAM_MT["Geographic3DToGravityRelatedHeightGtg",PARAMETER["geoid_model_file","nodata.tif"]])WKT");

	EXPECT_THROW(static_cast<void>(undulationAt(gtgTransform, 1.5, 40.5)), CoordinateOutsideDomainException);
	EXPECT_NEAR(22.0, undulationAt(gtgTransform, 1.0, 41.0), 1e-5);
}

// A longitude that falls on the east or west limit of the grid after a shift of 360 degrees is inside it, although the
// shifted number differs from the limit in its last bits.
TEST(GridFile, GravsoftLongitudeOnTheGridLimitIsAcceptedAfterAWholeTurn)
{
	TemporaryDataDirectory const directory{ "crskit_gravsoft_longitude_limit" };

	auto const height = [](int, int column) { return 30.0 + column; };
	writeTextFile(directory.directoryPath / "east_limit.gri", gravsoftText("40 42 -9.7 -5.7 1 1", 3, 5, height));
	writeTextFile(directory.directoryPath / "west_limit.gri", gravsoftText("40 42 -0.1 3.9 1 1", 3, 5, height));

	auto const eastLimitTransform = createGravsoftTransform("east_limit.gri");
	EXPECT_NO_THROW(EXPECT_NEAR(34.0, undulationAt(eastLimitTransform, 354.3, 41.0), 1e-5));

	auto const westLimitTransform = createGravsoftTransform("west_limit.gri");
	EXPECT_NO_THROW(EXPECT_NEAR(30.0, undulationAt(westLimitTransform, 359.9, 41.0), 1e-5));
}

// An existing ".gri" or ".gra" file is read only as GRAVSOFT: an invalid header with integer steps, which also
// satisfies the REDNAP recognition, is unsupported.
TEST(GridFile, GravsoftFileWithAnInvalidHeaderIsNotReadAsRednap)
{
	TemporaryDataDirectory const directory{ "crskit_gravsoft_invalid_header" };

	for (std::string const fileName : { "invalid_header.gri", "INVALID_HEADER.GRA" })
	{
		writeTextFile(directory.directoryPath / fileName, "40 42.5 0 2 1 1\n1 2 3\n4 5 6\n7 8 9\n");
		EXPECT_THROW(static_cast<void>(createGravsoftTransform(fileName)), UnsupportedFormatException) << fileName;
	}
}

// The built-in raw-DEFLATE decoder (used to read compressed GeoTIFF grid tiles) must reproduce a
// stream compressed by zlib exactly. Vector: a reference string, raw-deflated (RFC 1951, no wrapper).
TEST(GridFile, InflateRawDecodesDeflateStream)
{
	static const unsigned char compressed[] = {
		0x73,0x2e,0x2a,0xf6,0xce,0x2c,0x51,0xc8,0xcc,0x4b,0xcb,0x49,0x2c,0x49,0x55,0x28,
		0x49,0x2d,0x2e,0xb1,0x52,0x28,0xc9,0x48,0x55,0x28,0x2c,0xcd,0x4c,0xce,0x56,0x48,
		0x2a,0xca,0x2f,0xcf,0x53,0x48,0xcb,0xaf,0x50,0xc8,0x2a,0xcd,0x2d,0x28,0x56,0xc8,
		0x2f,0x4b,0x2d,0x02,0x4b,0xe7,0x24,0x56,0x55,0x2a,0xa4,0xe4,0xa7,0xeb,0x29,0x38,
		0x0f,0x0b,0x13,0x00 };
	std::string const unit = "CrsKit inflate test: the quick brown fox jumps over the lazy dog. ";
	std::string const expected = unit + unit + unit + unit;

	std::vector<unsigned char> out(expected.size());
	ASSERT_TRUE(CrsKit::CoordinateTransformations::Algorithms::InflateRaw(
		compressed, sizeof(compressed), out.data(), out.size()));
	EXPECT_EQ(expected, std::string(out.begin(), out.end()));
}

// A geodetic GeoTIFF (".tif") geoid grid must be read — TIFF tiles, DEFLATE, the floating-point
// predictor and PixelIsPoint georeferencing — and produce the reference undulations at known nodes.
// Verified against the values GDAL/PROJ read from the same file. Skipped when the grid is not
// installed (it is not versioned). Input is {longitude, latitude, ellipsoidal height}; the result is
// the gravity-related height H = h - N, so at h = 0 the output equals -N.
TEST(GridFile, GtgGeoTiffGridMatchesReference)
{
	namespace fs = std::filesystem;
	auto const dir = GetDefaultContext()->dataDirectory;
	if (!fs::exists(fs::path(dir) / "mx_inegi_GGM10.tif"))
		GTEST_SKIP() << "mx_inegi_GGM10.tif not installed in the data directory";

	auto const mt = GetMathTransformFactory()->CreateFromWkt(
		R"WKT(PARAM_MT["Geographic3DToGravityRelatedHeightGtg",PARAMETER["geoid_model_file","mx_inegi_GGM10.tif"]])WKT");
	ASSERT_NE(nullptr, mt);

	auto undulationAt = [&](double lon, double lat)
	{
		auto const out = mt->Transform(std::vector<double>{ lon, lat, 0.0 });
		return -out[0];   // H = h - N with h = 0  =>  N = -H
	};

	EXPECT_NEAR(-15.54, undulationAt(-102.4792, 23.4792), 0.05);
	EXPECT_NEAR(-33.77, undulationAt(-110.6458, 24.6458), 0.05);
	EXPECT_NEAR(-12.76, undulationAt(-102.3125, 20.4792), 0.05);
}

// An AUSGeoid NTv2 (".gsb") geoid grid: its first grid field holds the geoid separation N in metres,
// stored in NTv2's south-to-north, positive-west (east-to-west) node order. Verified against exact
// node values read from the same file. Skipped when the grid is not installed (not versioned).
TEST(GridFile, AusGeoidNtv2GridMatchesReference)
{
	namespace fs = std::filesystem;
	auto const dir = GetDefaultContext()->dataDirectory;
	if (!fs::exists(fs::path(dir) / "AUSGeoid2020_20180201.gsb"))
		GTEST_SKIP() << "AUSGeoid2020_20180201.gsb not installed in the data directory";

	auto const mt = GetMathTransformFactory()->CreateFromWkt(
		R"WKT(PARAM_MT["Geographic3DToGravityRelatedHeightAUSGeoidV2",PARAMETER["geoid_model_file","AUSGeoid2020_20180201.gsb"]])WKT");
	ASSERT_NE(nullptr, mt);

	auto undulationAt = [&](double lon, double lat)
	{
		return -mt->Transform(std::vector<double>{ lon, lat, 0.0 })[0];
	};

	EXPECT_NEAR(-32.8640, undulationAt(117.983333, -35.316667), 0.001);
	EXPECT_NEAR( 10.4110, undulationAt(133.150000, -24.150000), 0.001);
	EXPECT_NEAR( 29.8110, undulationAt(151.150000, -31.983333), 0.001);
}

// A geoid_model_file that is neither a REDNAP nor an EGM2008 grid name is rejected as unsupported.
TEST(GridFile, UnknownGeoidGridNameIsUnsupported)
{
	try
	{
		static_cast<void>(GetMathTransformFactory()->CreateFromWkt(
			R"WKT(PARAM_MT["Geographic3DToGravityRelatedHeightEGM2008",PARAMETER["geoid_model_file","totally_bogus_grid.dat"]])WKT"));
		FAIL() << "expected UnsupportedFormatException";
	}
	catch (UnsupportedFormatException const&) { /* as expected */ }
}

// Candidate operations now carry their EPSG area of use and the grid file(s) they require, so a caller
// (e.g. a transformation picker) can show both. The "WGS 84 to EGM2008 height" operations (EGM2008
// height = EPSG 3855) must report a non-empty area and the EGM2008 geoid grid as their required file.
TEST(GridFile, CandidateOperationsCarryAreaOfUseAndGridFile)
{
	auto const provider = GetCurrentEnvironment()->Provider;
	ASSERT_NE(provider, nullptr);

	auto const operations = provider->GeographicToVerticalOperationCodes(3855);
	ASSERT_FALSE(operations.empty());

	bool anyArea{ false };
	bool foundEgm2008Grid{ false };
	for (auto const& op : operations)
	{
		if (!op.AreaOfUse.empty())
			anyArea = true;
		for (auto const& file : op.GridFiles)
			if (file.find("egm2008") != std::string::npos)
				foundEgm2008Grid = true;
	}

	EXPECT_TRUE(anyArea) << "no candidate reported an area of use";
	EXPECT_TRUE(foundEgm2008Grid) << "no candidate reported an EGM2008 grid file";
}

// IsGridFileInstalled checks for regular files in the data directory and also tries the name without ".gz" when the
// name ends in ".gz"; GetMissingGridFiles returns the grid files of an operation that are not installed.
TEST(GridFile, IsGridFileInstalledChecksRegularFilesAndTheNameWithoutGz)
{
	TemporaryDataDirectory const directory{ "crskit_grid_installed" };

	auto const operations = GetCurrentEnvironment()->Provider->GeographicToVerticalOperationCodes(3855);
	auto const egm2008Operation = std::ranges::find(operations, 3859, &CoordinateOperation::Code);
	ASSERT_NE(operations.end(), egm2008Operation);
	ASSERT_EQ(std::vector<std::string>{ kEgm2008GridFileName }, egm2008Operation->GridFiles);

	EXPECT_FALSE(IsGridFileInstalled("synthetic.gsb"));
	EXPECT_FALSE(IsGridFileInstalled(kEgm2008GridFileName));
	EXPECT_EQ(std::vector<std::string>{ kEgm2008GridFileName }, GetMissingGridFiles(*egm2008Operation));

	std::ofstream{ directory.directoryPath / "synthetic.gsb" } << "x";
	EXPECT_TRUE(IsGridFileInstalled("synthetic.gsb"));
	EXPECT_FALSE(IsGridFileInstalled("other.gsb"));

	// The Earth Gravitational Model 2008 (EGM2008) reader opens the name without ".gz" for a name that ends in ".gz".
	std::ofstream{ directory.directoryPath / kEgm2008GridFileName } << "x";
	EXPECT_TRUE(IsGridFileInstalled(kEgm2008GridFileName));
	EXPECT_TRUE(IsGridFileInstalled(std::string{ kEgm2008GridFileName } + ".gz"));
	EXPECT_TRUE(GetMissingGridFiles(*egm2008Operation).empty());

	// A directory with the name of the grid file is not a grid file.
	std::filesystem::create_directory(directory.directoryPath / "directory.gsb");
	EXPECT_FALSE(IsGridFileInstalled("directory.gsb"));
}

// The operations of the method Norway Offshore Interpolation (code 9620 of the European Petroleum Survey Group (EPSG)
// catalogue) list names of coordinate operations in GridFiles; GetMissingGridFiles does not report them as missing files.
TEST(GridFile, GetMissingGridFilesReturnsEmptyForNorwayOffshoreInterpolation)
{
	TemporaryDataDirectory const directory{ "crskit_grid_norway" };

	auto const operations = GetCurrentEnvironment()->Provider->OperationCodesToTransformSystemAtoB(4230, 4326);
	for (auto const operationCode : { 1450, 1590 })
	{
		auto const operation = std::ranges::find(operations, operationCode, &CoordinateOperation::Code);
		ASSERT_NE(operations.end(), operation) << operationCode;
		EXPECT_EQ(9620, operation->MethodCode);
		EXPECT_FALSE(operation->GridFiles.empty());
		EXPECT_TRUE(GetMissingGridFiles(*operation).empty()) << operationCode;
	}
}

// The EPSG dataset version is read straight from the database's version history (e.g. "12.057").
TEST(EpsgCatalogue, GetEpsgVersionReturnsAVersion)
{
	auto const version = GetEpsgVersion();
	EXPECT_FALSE(version.empty()) << "no EPSG dataset version reported";
	EXPECT_NE(version.find('.'), std::string::npos) << "unexpected version format: " << version;
}
