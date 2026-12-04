// EPSG catalogue functions of ABI 1.1 (crskit_catalog_list, crskit_catalog_get_name, crskit_catalog_get_area_of_use),
// crskit_crs_get_projection_parameters, and the point scale factor and meridian convergence of conformal methods without a
// formula. The expected catalogue rows are read from the same EPSG database with SQL.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "sqlite3.h"
#include "TestSupport.h"

using namespace CrsKitCTests;

namespace
{
	constexpr unsigned char kGuardByte = 0xA5;

	auto GetCatalogCrsName(int32_t code) -> std::string
	{
		std::size_t required{};
		if (CRSKIT_E_BUFFER_TOO_SMALL != crskit_catalog_get_name(code, nullptr, 0, &required))
			return {};
		std::string name(required, '\0');
		EXPECT_EQ(CRSKIT_OK, crskit_catalog_get_name(code, name.data(), name.size(), &required)) << LastErrorMessage();
		name.resize(required - 1);
		return name;
	}

	auto GetCatalogCrsAreaOfUseDescription(int32_t code) -> std::string
	{
		std::size_t required{};
		if (CRSKIT_E_BUFFER_TOO_SMALL != crskit_catalog_get_area_of_use(code, nullptr, 0, &required))
			return {};
		std::string description(required, '\0');
		EXPECT_EQ(CRSKIT_OK, crskit_catalog_get_area_of_use(code, description.data(), description.size(), &required)) << LastErrorMessage();
		description.resize(required - 1);
		return description;
	}

	auto ListCatalog(int32_t kind) -> std::vector<crskit_catalog_entry>
	{
		std::size_t count{};
		EXPECT_EQ(CRSKIT_OK, crskit_catalog_list(kind, nullptr, 0, &count)) << LastErrorMessage();
		std::vector<crskit_catalog_entry> entries(count);
		if (0 == count)
			return entries;
		entries[0].struct_size = sizeof(crskit_catalog_entry);
		std::size_t matchingCrsCount{};
		EXPECT_EQ(CRSKIT_OK, crskit_catalog_list(kind, entries.data(), entries.size(), &matchingCrsCount)) << LastErrorMessage();
		EXPECT_EQ(count, matchingCrsCount);
		return entries;
	}

	auto FindEntry(std::vector<crskit_catalog_entry> const& entries, int32_t code) -> crskit_catalog_entry const*
	{
		auto const it = std::ranges::find(entries, code, &crskit_catalog_entry::epsg_code);
		return it == entries.end() ? nullptr : &*it;
	}

	// Read-only connection to the EPSG database of the tests (DIGI21_EPSG_SQLITE, set by main()).
	class EpsgDatabase
	{
		sqlite3* _db{};

	public:
		EpsgDatabase()
		{
			auto const* path = std::getenv("DIGI21_EPSG_SQLITE");
			EXPECT_NE(nullptr, path);
			if (nullptr != path && SQLITE_OK != sqlite3_open_v2(path, &_db, SQLITE_OPEN_READONLY, nullptr))
				ADD_FAILURE() << "cannot open " << path;
		}
		~EpsgDatabase() { sqlite3_close(_db); }
		EpsgDatabase(EpsgDatabase const&) = delete;
		EpsgDatabase& operator=(EpsgDatabase const&) = delete;

		// Rows of a query, each column as text ("" for NULL).
		auto Query(std::string const& sql) const -> std::vector<std::vector<std::string>>
		{
			std::vector<std::vector<std::string>> rows;
			sqlite3_stmt* statement{};
			if (SQLITE_OK != sqlite3_prepare_v2(_db, sql.c_str(), -1, &statement, nullptr))
			{
				ADD_FAILURE() << sqlite3_errmsg(_db) << ": " << sql;
				return rows;
			}
			while (SQLITE_ROW == sqlite3_step(statement))
			{
				std::vector<std::string> row;
				for (auto column = 0; column < sqlite3_column_count(statement); ++column)
				{
					auto const* text = reinterpret_cast<char const*>(sqlite3_column_text(statement, column));
					row.emplace_back(nullptr == text ? "" : text);
				}
				rows.push_back(std::move(row));
			}
			sqlite3_finalize(statement);
			return rows;
		}
	};

	auto GetProjectionParameters(crskit_crs const* crs, crskit_status expectedStatus = CRSKIT_OK) -> crskit_projection_parameters
	{
		crskit_projection_parameters parameters{};
		parameters.struct_size = sizeof(parameters);
		EXPECT_EQ(expectedStatus, crskit_crs_get_projection_parameters(crs, &parameters)) << LastErrorMessage();
		return parameters;
	}
}

// Every kind lists as many CRSs as the database holds, sorted by code and with their deprecation flag.
TEST(CApiCatalog, ListCountsAndOrder)
{
	EpsgDatabase const database;
	std::map<int32_t, std::string> const kinds{ { CRSKIT_CRS_KIND_GEOGRAPHIC_2D, "geographic 2D" }, { CRSKIT_CRS_KIND_GEOGRAPHIC_3D, "geographic 3D" },
		{ CRSKIT_CRS_KIND_PROJECTED, "projected" }, { CRSKIT_CRS_KIND_GEOCENTRIC, "geocentric" }, { CRSKIT_CRS_KIND_VERTICAL, "vertical" }, { CRSKIT_CRS_KIND_COMPOUND, "compound" } };
	for (auto const& [kind, kindName] : kinds)
	{
		SCOPED_TRACE(kindName);
		auto const rows = database.Query("SELECT coord_ref_sys_code, deprecated FROM epsg_coordinatereferencesystem WHERE coord_ref_sys_kind = '" + kindName + "' ORDER BY coord_ref_sys_code");
		auto const entries = ListCatalog(kind);
		ASSERT_EQ(rows.size(), entries.size());
		for (std::size_t entryIndex = 0; entryIndex < entries.size(); ++entryIndex)
		{
			EXPECT_EQ(std::stoi(rows[entryIndex][0]), entries[entryIndex].epsg_code);
			EXPECT_EQ(std::stoi(rows[entryIndex][1]), entries[entryIndex].is_deprecated);
			EXPECT_EQ(kind, entries[entryIndex].kind);
			EXPECT_EQ(sizeof(crskit_catalog_entry), entries[entryIndex].struct_size);
		}
	}

	auto const projectedCrss = ListCatalog(CRSKIT_CRS_KIND_PROJECTED);
	auto const nonDeprecatedCrsCount = std::ranges::count(projectedCrss, 0, &crskit_catalog_entry::is_deprecated);
	auto const nonDeprecatedMetreEastNorthCrsCount = std::ranges::count_if(projectedCrss, [](auto const& e) { return 0 == e.is_deprecated && 1 == e.has_two_axes_in_metres && 1 == e.axes_are_east_north; });
	auto const nonDeprecatedMetreEastNorthCrsWithScaleFactorAndConvergenceCount = std::ranges::count_if(projectedCrss, [](auto const& e) { return 0 == e.is_deprecated && 1 == e.has_two_axes_in_metres && 1 == e.axes_are_east_north && 1 == e.supports_point_scale_factor_and_convergence; });
	std::cout << "[ INFO ] projected CRSs: " << projectedCrss.size() << ", not deprecated " << nonDeprecatedCrsCount << ", of which in metres with axes (east, north) "
		<< nonDeprecatedMetreEastNorthCrsCount << ", and of those with point scale factor and meridian convergence " << nonDeprecatedMetreEastNorthCrsWithScaleFactorAndConvergenceCount << "\n";
}

// Projected CRSs of the database: method, units and axis order against SQL, and the extent of the usage with the lowest code.
TEST(CApiCatalog, ProjectedEntriesMatchTheDatabase)
{
	EpsgDatabase const database;
	auto const entries = ListCatalog(CRSKIT_CRS_KIND_PROJECTED);
	auto const rows = database.Query(
		"SELECT c.coord_ref_sys_code, o.coord_op_method_code, "
		"(SELECT COUNT(*) FROM epsg_coordinateaxis a WHERE a.coord_sys_code = c.coord_sys_code), "
		"(SELECT COUNT(*) FROM epsg_coordinateaxis a WHERE a.coord_sys_code = c.coord_sys_code AND a.uom_code = 9001), "
		"(SELECT group_concat(lower(coord_axis_orientation), ',') FROM (SELECT coord_axis_orientation FROM epsg_coordinateaxis a WHERE a.coord_sys_code = c.coord_sys_code ORDER BY coord_axis_order)) "
		"FROM epsg_coordinatereferencesystem c LEFT JOIN epsg_coordoperation o ON o.coord_op_code = c.projection_conv_code "
		"WHERE c.coord_ref_sys_kind = 'projected' ORDER BY c.coord_ref_sys_code");
	ASSERT_EQ(rows.size(), entries.size());
	for (std::size_t entryIndex = 0; entryIndex < entries.size(); ++entryIndex)
	{
		auto const& row = rows[entryIndex];
		auto const& entry = entries[entryIndex];
		SCOPED_TRACE(row[0]);
		EXPECT_EQ(row[1].empty() ? 0 : std::stoi(row[1]), entry.method_epsg_code);
		EXPECT_EQ("2" == row[2] && "2" == row[3] ? 1 : 0, entry.has_two_axes_in_metres);
		EXPECT_EQ("east,north" == row[4] ? 1 : 0, entry.axes_are_east_north);
	}

	auto const boxes = database.Query(
		"SELECT u.object_code, x.bbox_south_bound_lat, x.bbox_north_bound_lat, x.bbox_west_bound_lon, x.bbox_east_bound_lon FROM epsg_usage u "
		"JOIN epsg_extent x ON x.extent_code = u.extent_code WHERE u.object_table_name = 'epsg_coordinatereferencesystem' "
		"AND u.usage_code = (SELECT MIN(usage_code) FROM epsg_usage v WHERE v.object_table_name = 'epsg_coordinatereferencesystem' AND v.object_code = u.object_code) "
		"AND u.object_code IN (23030, 25830, 2062, 3035, 2393)");
	ASSERT_EQ(5u, boxes.size());
	for (auto const& box : boxes)
	{
		auto const* entry = FindEntry(entries, std::stoi(box[0]));
		ASSERT_NE(nullptr, entry) << box[0];
		EXPECT_EQ(std::stod(box[1]), entry->south_latitude) << box[0];
		EXPECT_EQ(std::stod(box[2]), entry->north_latitude) << box[0];
		EXPECT_EQ(std::stod(box[3]), entry->west_longitude) << box[0];
		EXPECT_EQ(std::stod(box[4]), entry->east_longitude) << box[0];
	}
}

// 23030 ED50 / UTM zone 30N, 25830 ETRS89 / UTM zone 30N, 2062 Madrid 1870 (Madrid) / Spain LCC and 3035 ETRS89-extended /
// LAEA Europe, whose axes are (northing, easting).
TEST(CApiCatalog, EntriesOfKnownCrss)
{
	auto const entries = ListCatalog(CRSKIT_CRS_KIND_PROJECTED);
	struct Expected { int32_t code; int32_t geographicEpsgCode; int32_t methodEpsgCode; int32_t hasTwoAxesInMetres; int32_t axesAreEastNorth; int32_t supportsPointScaleFactorAndConvergence; double west; double east; };
	for (auto const& expected : { Expected{ 23030, 4230, 9807, 1, 1, 1, -6.0, 0.01 }, Expected{ 25830, 4258, 9807, 1, 1, 1, -6.0, 0.01 },
		Expected{ 2062, 4903, 9801, 1, 1, 1, -9.37, 3.39 }, Expected{ 3035, 4258, 9820, 1, 0, 0, -35.58, 44.83 } })
	{
		SCOPED_TRACE(expected.code);
		auto const* entry = FindEntry(entries, expected.code);
		ASSERT_NE(nullptr, entry);
		EXPECT_EQ(CRSKIT_CRS_KIND_PROJECTED, entry->kind);
		EXPECT_EQ(expected.geographicEpsgCode, entry->geographic_epsg_code);
		EXPECT_EQ(expected.methodEpsgCode, entry->method_epsg_code);
		EXPECT_EQ(0, entry->is_deprecated);
		EXPECT_EQ(expected.hasTwoAxesInMetres, entry->has_two_axes_in_metres);
		EXPECT_EQ(expected.axesAreEastNorth, entry->axes_are_east_north);
		EXPECT_EQ(expected.supportsPointScaleFactorAndConvergence, entry->supports_point_scale_factor_and_convergence);
		EXPECT_NEAR(expected.west, entry->west_longitude, 0.01);
		EXPECT_NEAR(expected.east, entry->east_longitude, 0.01);
		EXPECT_LT(entry->south_latitude, entry->north_latitude);
	}

	EXPECT_EQ("ETRS89 / UTM zone 30N", GetCatalogCrsName(25830));
	EXPECT_EQ("ED50 / UTM zone 30N", GetCatalogCrsName(23030));
	EXPECT_EQ("Madrid 1870 (Madrid) / Spain LCC", GetCatalogCrsName(2062));
	EXPECT_NE(std::string::npos, GetCatalogCrsAreaOfUseDescription(25830).find("Spain"));
	EXPECT_FALSE(GetCatalogCrsAreaOfUseDescription(3035).empty());
}

// For sampled geographic 2D, geographic 3D, projected, geocentric and compound CRSs that crskit_crs_create_from_epsg can create, geographic_epsg_code equals geographic_epsg_code of crskit_crs_info and, for projected
// CRSs, supports_point_scale_factor_and_convergence equals crskit_projection_get_point_scale_factor_and_convergence_support of the created CRS.
TEST(CApiCatalog, EntriesAgreeWithCreatedCrss)
{
	auto checkedCrsCount = 0;
	for (auto const kind : { CRSKIT_CRS_KIND_GEOGRAPHIC_2D, CRSKIT_CRS_KIND_GEOGRAPHIC_3D, CRSKIT_CRS_KIND_PROJECTED, CRSKIT_CRS_KIND_GEOCENTRIC, CRSKIT_CRS_KIND_COMPOUND })
	{
		auto const entries = ListCatalog(kind);
		auto const step = std::max<std::size_t>(1, entries.size() / 50);
		for (std::size_t entryIndex = 0; entryIndex < entries.size(); entryIndex += step)
		{
			auto const& entry = entries[entryIndex];
			crskit_crs* created{};
			if (CRSKIT_OK != crskit_crs_create_from_epsg(entry.epsg_code, &created))
				continue;
			Crs const crs{ created };
			SCOPED_TRACE(entry.epsg_code);
			EXPECT_EQ(CrsInfo(crs.get()).geographic_epsg_code, entry.geographic_epsg_code);
			if (CRSKIT_CRS_KIND_PROJECTED == kind)
			{
				int32_t supported{};
				ASSERT_EQ(CRSKIT_OK, crskit_projection_get_point_scale_factor_and_convergence_support(crs.get(), &supported));
				EXPECT_EQ(supported, entry.supports_point_scale_factor_and_convergence);
			}
			++checkedCrsCount;
		}
	}
	EXPECT_GT(checkedCrsCount, 200);
}

// struct_size, stride, capacity and arguments of crskit_catalog_list.
TEST(CApiCatalog, ListArguments)
{
	std::size_t count{};
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_catalog_list(CRSKIT_CRS_KIND_PROJECTED, nullptr, 0, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_catalog_list(0, nullptr, 0, &count));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_catalog_list(CRSKIT_CRS_KIND_OTHER, nullptr, 0, &count));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_catalog_list(CRSKIT_CRS_KIND_PROJECTED, nullptr, 1, &count));

	crskit_catalog_entry small{};
	small.struct_size = sizeof(crskit_catalog_entry) - 8;
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_catalog_list(CRSKIT_CRS_KIND_PROJECTED, &small, 1, &count));
	crskit_catalog_entry misaligned[2]{};
	misaligned[0].struct_size = sizeof(crskit_catalog_entry) + 1;
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_catalog_list(CRSKIT_CRS_KIND_PROJECTED, misaligned, 1, &count));

	// A stride 16 bytes longer than the structure: the bytes after each entry are not written.
	constexpr std::size_t stride = sizeof(crskit_catalog_entry) + 16;
	constexpr std::size_t capacity = 3;
	alignas(crskit_catalog_entry) unsigned char bytes[stride * capacity];
	std::memset(bytes, kGuardByte, sizeof(bytes));
	reinterpret_cast<crskit_catalog_entry*>(bytes)->struct_size = static_cast<uint32_t>(stride);
	ASSERT_EQ(CRSKIT_OK, crskit_catalog_list(CRSKIT_CRS_KIND_PROJECTED, reinterpret_cast<crskit_catalog_entry*>(bytes), capacity, &count)) << LastErrorMessage();
	EXPECT_GT(count, capacity);
	auto const entries = ListCatalog(CRSKIT_CRS_KIND_PROJECTED);
	for (std::size_t entryIndex = 0; entryIndex < capacity; ++entryIndex)
	{
		crskit_catalog_entry entry{};
		std::memcpy(&entry, bytes + entryIndex * stride, sizeof(entry));
		EXPECT_EQ(sizeof(crskit_catalog_entry), entry.struct_size);
		EXPECT_EQ(entries[entryIndex].epsg_code, entry.epsg_code);
		for (auto guardIndex = sizeof(crskit_catalog_entry); guardIndex < stride; ++guardIndex)
			EXPECT_EQ(kGuardByte, bytes[entryIndex * stride + guardIndex]);
	}
}

// Name and area of use: unknown code, buffer too small.
TEST(CApiCatalog, NameAndAreaOfUseArguments)
{
	std::size_t required{};
	EXPECT_EQ(CRSKIT_E_AUTHORITY_CODE_NOT_FOUND, crskit_catalog_get_name(999999, nullptr, 0, &required));
	EXPECT_EQ(CRSKIT_E_AUTHORITY_CODE_NOT_FOUND, crskit_catalog_get_area_of_use(999999, nullptr, 0, &required));
	char buffer[4]{};
	EXPECT_EQ(CRSKIT_E_BUFFER_TOO_SMALL, crskit_catalog_get_name(25830, buffer, sizeof(buffer), &required));
	EXPECT_EQ(std::string{ "ETRS89 / UTM zone 30N" }.size() + 1, required);
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_catalog_get_name(25830, nullptr, 0, nullptr));
}

// The time of crskit_catalog_list for the projected CRSs. Calls with capacity greater than zero check uncached projection methods and store their support results in the library state.
// Later calls reuse the stored results.
TEST(CApiCatalog, ListTime)
{
	auto const firstStart = std::chrono::steady_clock::now();
	(void)ListCatalog(CRSKIT_CRS_KIND_PROJECTED);
	auto const firstSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - firstStart).count();
	std::cout << "[ INFO ] crskit_catalog_list(CRSKIT_CRS_KIND_PROJECTED), first two calls of this test: " << firstSeconds << " s\n";
	auto const start = std::chrono::steady_clock::now();
	auto const entries = ListCatalog(CRSKIT_CRS_KIND_PROJECTED);
	auto const seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
	std::cout << "[ INFO ] crskit_catalog_list(CRSKIT_CRS_KIND_PROJECTED), two calls (count and entries): " << seconds << " s for " << entries.size() << " entries\n";
}

// Parameters of 25830 (Transverse Mercator), 2062 (LCC 1SP, prime meridian Madrid), 27572 (LCC 1SP, grads, prime meridian
// Paris), 2154 (LCC 2SP), 2227 (LCC 2SP in US survey feet: false easting 6 561 666.667 ftUS), 5041 (Polar Stereographic A) and 3032
// (Polar Stereographic B, point scale factor at the pole of the example of EPSG Guidance Note 7-2, section 3.6.1.2). Angles converted from the units of the EPSG database
// differ from the decimal value by up to 1e-13 degrees.
TEST(CApiCatalog, ProjectionParameters)
{
	auto const utm = CreateFromEpsg(25830);
	auto const p25830 = GetProjectionParameters(utm.get());
	EXPECT_EQ(CRSKIT_METHOD_TRANSVERSE_MERCATOR, p25830.method_epsg_code);
	EXPECT_EQ(0.0, p25830.latitude_of_origin);
	EXPECT_NEAR(-3.0, p25830.central_meridian, 1e-12);
	EXPECT_EQ(0.9996, p25830.scale_factor);
	EXPECT_EQ(500000.0, p25830.false_easting);
	EXPECT_EQ(0.0, p25830.false_northing);
	EXPECT_EQ(0.0, p25830.standard_parallel_1);
	EXPECT_EQ(0.0, p25830.standard_parallel_2);

	auto const madrid = CreateFromEpsg(2062);
	auto const p2062 = GetProjectionParameters(madrid.get());
	EXPECT_EQ(CRSKIT_METHOD_LCC_1SP, p2062.method_epsg_code);
	EXPECT_NEAR(40.0, p2062.latitude_of_origin, 1e-12);
	EXPECT_NEAR(0.0, p2062.central_meridian, 1e-12);
	EXPECT_NEAR(0.9988085293, p2062.scale_factor, 1e-15);
	EXPECT_NEAR(600000.0, p2062.false_easting, 1e-9);
	EXPECT_NEAR(600000.0, p2062.false_northing, 1e-9);

	auto const paris = CreateFromEpsg(27572);
	auto const p27572 = GetProjectionParameters(paris.get());
	EXPECT_EQ(CRSKIT_METHOD_LCC_1SP, p27572.method_epsg_code);
	EXPECT_NEAR(46.8, p27572.latitude_of_origin, 1e-12);
	EXPECT_NEAR(0.0, p27572.central_meridian, 1e-12);
	EXPECT_NEAR(0.99987742, p27572.scale_factor, 1e-15);
	EXPECT_NEAR(600000.0, p27572.false_easting, 1e-9);
	EXPECT_NEAR(2200000.0, p27572.false_northing, 1e-9);

	auto const lambert93 = CreateFromEpsg(2154);
	auto const p2154 = GetProjectionParameters(lambert93.get());
	EXPECT_EQ(CRSKIT_METHOD_LCC_2SP, p2154.method_epsg_code);
	EXPECT_NEAR(46.5, p2154.latitude_of_origin, 1e-12);
	EXPECT_NEAR(3.0, p2154.central_meridian, 1e-12);
	EXPECT_NEAR(49.0, p2154.standard_parallel_1, 1e-12);
	EXPECT_NEAR(44.0, p2154.standard_parallel_2, 1e-12);
	EXPECT_EQ(0.0, p2154.scale_factor);
	EXPECT_NEAR(700000.0, p2154.false_easting, 1e-9);
	EXPECT_NEAR(6600000.0, p2154.false_northing, 1e-9);

	auto const california = CreateFromEpsg(2227);
	EXPECT_NEAR(6561666.667 * 1200.0 / 3937.0, GetProjectionParameters(california.get()).false_easting, 1e-6);

	auto const upsNorth = CreateFromEpsg(5041);
	auto const p5041 = GetProjectionParameters(upsNorth.get());
	EXPECT_EQ(CRSKIT_METHOD_POLAR_STEREOGRAPHIC_A, p5041.method_epsg_code);
	EXPECT_NEAR(90.0, p5041.latitude_of_origin, 1e-12);
	EXPECT_EQ(0.0, p5041.central_meridian);
	EXPECT_EQ(0.994, p5041.scale_factor);
	EXPECT_EQ(2000000.0, p5041.false_easting);
	EXPECT_EQ(2000000.0, p5041.false_northing);

	auto const antarctic = CreateFromEpsg(3032);
	auto const p3032 = GetProjectionParameters(antarctic.get());
	EXPECT_EQ(CRSKIT_METHOD_POLAR_STEREOGRAPHIC_B, p3032.method_epsg_code);
	EXPECT_EQ(-90.0, p3032.latitude_of_origin);
	EXPECT_NEAR(-71.0, p3032.standard_parallel_1, 1e-12);
	EXPECT_NEAR(70.0, p3032.central_meridian, 1e-12);
	EXPECT_NEAR(0.97276901, p3032.scale_factor, 5e-9);
	EXPECT_EQ(6000000.0, p3032.false_easting);
	EXPECT_EQ(6000000.0, p3032.false_northing);
}

// Methods without parameters in crskit_projection_parameters, a CRS that is not projected and a short struct_size.
TEST(CApiCatalog, ProjectionParametersErrors)
{
	// 3035 LAEA Europe, 28992 Amersfoort / RD New (Oblique Stereographic), 2985 Petrels 1972 / Terre Adelie Polar
	// Stereographic (variant C).
	for (auto const code : { 3035, 28992, 2985 })
	{
		auto const crs = CreateFromEpsg(code);
		(void)GetProjectionParameters(crs.get(), CRSKIT_E_NOT_SUPPORTED);
		EXPECT_FALSE(LastErrorMessage().empty()) << code;
	}
	auto const geographic = CreateFromEpsg(4258);
	(void)GetProjectionParameters(geographic.get(), CRSKIT_E_INVALID_ARGUMENT);

	auto const utm = CreateFromEpsg(25830);
	crskit_projection_parameters parameters{};
	parameters.struct_size = sizeof(parameters) - 8;
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_get_projection_parameters(utm.get(), &parameters));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_get_projection_parameters(utm.get(), nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_get_projection_parameters(nullptr, &parameters));
}

// k and gamma of conformal methods added in ABI 1.1 through the C API: 28992 Amersfoort / RD New (9809, formula), 2048
// Hartebeesthoek94 / Lo19 (9808, south orientated, formula) and 5514 S-JTSK / Krovak East North (1041, central differences),
// against PROJ 9.8.1 (see tests/TestPointScaleFactorFormulas.cpp and tests/TestNumericalPointScaleFactor.cpp). For 5041 WGS 84
// / UPS North, a latitude beyond the pole fails, and k at the pole is the scale factor at the natural origin.
TEST(CApiCatalog, ScaleFactorAndConvergenceOfConformalMethodsAddedInAbi11)
{
	struct Case { int32_t code; double latitude; double longitude; double scaleFactor; double convergenceDegrees; };
	for (auto const& c : { Case{ 28992, 53.4, 7.2, 1.000117175721069, 1.443310970543195 }, Case{ 5514, 48.5, 21.0, 0.9999001646144686, -2.863116423813033 },
		Case{ 2048, -30.0, 20.0, 1.0001148169752807, -0.5000386595702193 } })
	{
		SCOPED_TRACE(c.code);
		auto const crs = CreateFromEpsg(c.code);
		int32_t supported{};
		ASSERT_EQ(CRSKIT_OK, crskit_projection_get_point_scale_factor_and_convergence_support(crs.get(), &supported));
		EXPECT_EQ(1, supported);
		double const point[]{ c.latitude, c.longitude };
		double k{}, gamma{};
		ASSERT_EQ(CRSKIT_OK, crskit_projection_get_point_scale_factor_and_convergence(crs.get(), point, &k, &gamma, 1, nullptr)) << LastErrorMessage();
		EXPECT_NEAR(c.scaleFactor, k, 2e-10);
		EXPECT_NEAR(c.convergenceDegrees, gamma, 1e-8);
	}

	auto const ups = CreateFromEpsg(5041);
	double const points[]{ 90.5, 0.0, 90.0, 10.0 };
	double k[2]{}, gamma[2]{};
	int32_t status[2]{};
	ASSERT_EQ(CRSKIT_SOME_POINTS_FAILED, crskit_projection_get_point_scale_factor_and_convergence(ups.get(), points, k, gamma, 2, status));
	EXPECT_EQ(CRSKIT_E_COORDINATE_OUTSIDE_DOMAIN, status[0]);
	EXPECT_TRUE(std::isnan(k[0]));
	EXPECT_EQ(CRSKIT_OK, status[1]);
	EXPECT_NEAR(0.994, k[1], 1e-12);
	EXPECT_NEAR(10.0, gamma[1], 1e-12);
}
