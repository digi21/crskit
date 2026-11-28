// Library functions: versions, initialisation, the last error message per thread, output strings and NULL arguments.

#include <cstring>
#include <string>
#include <thread>

#include "TestSupport.h"

using namespace CrsKitCTests;

extern "C"
{
	uint32_t crskit_c_tests_abi_version_from_c(void);
	size_t crskit_c_tests_crs_info_size_from_c(void);
	crskit_status crskit_c_tests_geodesic_inverse_from_c(double* distance);
}

TEST(CApiLibrary, AbiVersionIsOnePointZero)
{
	EXPECT_EQ(0x00010000u, crskit_abi_version());
	EXPECT_EQ((static_cast<uint32_t>(CRSKIT_C_ABI_VERSION_MAJOR) << 16) | CRSKIT_C_ABI_VERSION_MINOR, crskit_abi_version());
}

TEST(CApiLibrary, HeaderCompilesAsC)
{
	EXPECT_EQ(crskit_abi_version(), crskit_c_tests_abi_version_from_c());
	EXPECT_EQ(sizeof(crskit_crs_info), crskit_c_tests_crs_info_size_from_c());
	double distance{};
	ASSERT_EQ(CRSKIT_OK, crskit_c_tests_geodesic_inverse_from_c(&distance));
	EXPECT_NEAR(111319.49079327357, distance, 1e-6);
}

TEST(CApiLibrary, LibraryVersionIsNotEmpty)
{
	std::size_t required{};
	ASSERT_EQ(CRSKIT_E_BUFFER_TOO_SMALL, crskit_get_library_version(nullptr, 0, &required));
	ASSERT_GT(required, 1u);
	std::string version(required, '\0');
	ASSERT_EQ(CRSKIT_OK, crskit_get_library_version(version.data(), version.size(), &required));
	version.resize(required - 1);
	EXPECT_NE(std::string::npos, version.find('.')) << version;
}

TEST(CApiLibrary, EpsgVersionAfterInitialize)
{
	char buffer[32]{};
	std::size_t required{};
	ASSERT_EQ(CRSKIT_OK, crskit_get_epsg_version(buffer, sizeof(buffer), &required));
	EXPECT_EQ(std::strlen(buffer) + 1, required);
	EXPECT_NE(nullptr, std::strchr(buffer, '.')) << buffer;
}

TEST(CApiLibrary, FunctionsThatUseTheDatabaseRequireInitialize)
{
	auto const& results = GetInitializationResults();
	EXPECT_EQ(CRSKIT_E_NOT_INITIALIZED, results.createBeforeInitialize);
	EXPECT_TRUE(results.crsIsNullAfterCreateBeforeInitialize);
	EXPECT_EQ(CRSKIT_E_NOT_INITIALIZED, results.epsgVersionBeforeInitialize);
	// The geodesic and NTv2 functions do not use the database.
	EXPECT_EQ(CRSKIT_OK, results.geodesicBeforeInitialize);
	EXPECT_EQ(CRSKIT_E_UNSUPPORTED_FORMAT, results.ntv2LoadBeforeInitialize);
}

TEST(CApiLibrary, InitializeChecksTheDatabaseAndCanBeRepeatedAfterAFailure)
{
	auto const& results = GetInitializationResults();
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, results.initializeWithMissingDatabase);
	EXPECT_NE(std::string::npos, results.initializeWithMissingDatabaseMessage.find("crskit_c_tests_missing.sqlite")) << results.initializeWithMissingDatabaseMessage;
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, results.initializeWithNullPathWithoutEnvironment);
	// DIGI21_EPSG_SQLITE replaces the missing path of the argument.
	EXPECT_EQ(CRSKIT_OK, results.initializeWithEnvironmentPriority);
	EXPECT_EQ(CRSKIT_E_ALREADY_INITIALIZED, results.secondInitialize);
	EXPECT_EQ(CRSKIT_E_ALREADY_INITIALIZED, crskit_initialize(nullptr, nullptr));
}

TEST(CApiLibrary, BufferTooSmallReportsTheExactSizeAndDoesNotWrite)
{
	auto const crs = CreateFromEpsg(4258);
	ASSERT_NE(nullptr, crs);

	std::size_t required{};
	ASSERT_EQ(CRSKIT_E_BUFFER_TOO_SMALL, crskit_crs_get_name(crs.get(), nullptr, 0, &required));
	ASSERT_EQ(std::string{ "ETRS89" }.size() + 1, required);

	char buffer[8];
	std::memset(buffer, 'x', sizeof(buffer));
	ASSERT_EQ(CRSKIT_E_BUFFER_TOO_SMALL, crskit_crs_get_name(crs.get(), buffer, required - 1, &required));
	EXPECT_EQ(7u, required);
	for (auto const c : buffer)
		EXPECT_EQ('x', c);
	EXPECT_NE(std::string::npos, LastErrorMessage().find("7")) << LastErrorMessage();

	ASSERT_EQ(CRSKIT_OK, crskit_crs_get_name(crs.get(), buffer, required, &required));
	EXPECT_STREQ("ETRS89", buffer);
}

TEST(CApiLibrary, LastErrorIsKeptUntilTheNextFailureAndReadingItDoesNotChangeIt)
{
	crskit_crs* crs{};
	ASSERT_EQ(CRSKIT_E_AUTHORITY_CODE_NOT_FOUND, crskit_crs_create_from_epsg(999999, &crs));
	EXPECT_EQ(nullptr, crs);
	auto const message = LastErrorMessage();
	EXPECT_NE(std::string::npos, message.find("999999")) << message;

	// A call that succeeds does not change the last error.
	auto const etrs89 = CreateFromEpsg(4258);
	EXPECT_EQ(message, LastErrorMessage());

	// A buffer too small for the last error message returns CRSKIT_E_BUFFER_TOO_SMALL and keeps the message.
	char small[2]{};
	std::size_t required{};
	EXPECT_EQ(CRSKIT_E_BUFFER_TOO_SMALL, crskit_get_last_error_message(small, sizeof(small), &required));
	EXPECT_EQ(message.size() + 1, required);
	EXPECT_EQ(message, LastErrorMessage());
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_get_last_error_message(nullptr, 0, nullptr));
	EXPECT_EQ(message, LastErrorMessage());
}

TEST(CApiLibrary, LastErrorIsPerThread)
{
	std::string firstThreadMessage, secondThreadMessage;
	crskit_status firstThreadStatus{}, secondThreadStatus{};

	std::thread first{ [&]
	{
		crskit_crs* crs{};
		firstThreadStatus = crskit_crs_create_from_epsg(999998, &crs);
		firstThreadMessage = LastErrorMessage();
	} };
	first.join();

	std::thread second{ [&]
	{
		crskit_crs* crs{};
		secondThreadStatus = crskit_crs_create_from_wkt("GEOGCS[", &crs);
		// After the WKT call fails, this thread's last error message describes the WKT error.
		secondThreadMessage = LastErrorMessage();
	} };
	second.join();

	EXPECT_EQ(CRSKIT_E_AUTHORITY_CODE_NOT_FOUND, firstThreadStatus);
	EXPECT_EQ(CRSKIT_E_WKT_PARSE, secondThreadStatus);
	EXPECT_NE(std::string::npos, firstThreadMessage.find("999998")) << firstThreadMessage;
	EXPECT_EQ(std::string::npos, secondThreadMessage.find("999998")) << secondThreadMessage;
	EXPECT_FALSE(secondThreadMessage.empty());

	// A thread that has not failed has an empty message.
	std::string freshThreadMessage{ "not read" };
	std::thread fresh{ [&] { freshThreadMessage = LastErrorMessage(); } };
	fresh.join();
	EXPECT_EQ("", freshThreadMessage);
}

TEST(CApiLibrary, NullArgumentsReturnInvalidArgument)
{
	auto const crs = CreateFromEpsg(25830);
	crskit_crs* created{};
	std::size_t size{};
	int32_t flag{};
	double value{};

	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_from_epsg(4258, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_from_wkt(nullptr, &created));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_geographic_from_ellipsoid(nullptr, 6378137.0, 298.0, &created));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_geocentric(nullptr, &created));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_utm(nullptr, 30, 0, &created));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_get_info(nullptr, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_get_info(crs.get(), nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_get_name(crs.get(), nullptr, 0, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_get_name(crs.get(), nullptr, 10, &size));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_are_equivalent(crs.get(), nullptr, &flag));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_are_equivalent(crs.get(), crs.get(), nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_find_geographic_crs_by_ellipsoid(6378137.0, 0.0067, 1.0, 1e-6, nullptr, 0, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_find_geographic_crs_by_ellipsoid(6378137.0, 0.0067, 1.0, 1e-6, nullptr, 4, &size));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_projection_forward(nullptr, &value, &value, 1, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_projection_forward(crs.get(), nullptr, &value, 1, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_projection_forward(crs.get(), &value, nullptr, 1, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_projection_get_point_scale_factor_and_convergence_support(crs.get(), nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_list_operations(crs.get(), nullptr, nullptr, 0, &size));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_transformation_create(crs.get(), crs.get(), 0, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_transformation_get_info(nullptr, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_transformation_transform(nullptr, &value, &value, 1, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_transformation_create_inverse(nullptr, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_ntv2_grid_load(nullptr, 10, "grid", nullptr, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_ntv2_grid_apply(nullptr, 0, &value, &value, 1, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_geodesic_inverse(6378137.0, 0.0, nullptr, &value, &value, 1, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_get_library_version(nullptr, 0, nullptr));

	// A batch of zero points accepts NULL arrays.
	EXPECT_EQ(CRSKIT_OK, crskit_projection_forward(crs.get(), nullptr, nullptr, 0, nullptr));
	EXPECT_EQ(CRSKIT_OK, crskit_geodesic_direct(6378137.0, 0.0, nullptr, nullptr, nullptr, 0, nullptr));
}

TEST(CApiLibrary, ReleaseAcceptsNull)
{
	crskit_crs_release(nullptr);
	crskit_crs_release(nullptr);
	crskit_transformation_release(nullptr);
	crskit_transformation_release(nullptr);
	crskit_ntv2_grid_release(nullptr);
	crskit_ntv2_grid_release(nullptr);
	SUCCEED();
}

TEST(CApiLibrary, WrongStructSizeReturnsInvalidArgument)
{
	auto const crs = CreateFromEpsg(4258);
	crskit_crs_info info{};
	info.struct_size = sizeof(info) - 1;
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_get_info(crs.get(), &info));
	EXPECT_NE(std::string::npos, LastErrorMessage().find("struct_size")) << LastErrorMessage();
	info.struct_size = 0;
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_get_info(crs.get(), &info));

	// A larger structure, from a newer header, is accepted; the library writes the fields it knows, sets struct_size to the
	// number of bytes written and does not modify the bytes after them.
	struct LargerInfo
	{
		crskit_crs_info info;
		double newField;
	} larger{};
	larger.info.struct_size = sizeof(larger);
	larger.newField = 123.0;
	ASSERT_EQ(CRSKIT_OK, crskit_crs_get_info(crs.get(), &larger.info));
	EXPECT_EQ(sizeof(crskit_crs_info), larger.info.struct_size);
	EXPECT_EQ(4258, larger.info.epsg_code);
	EXPECT_EQ(123.0, larger.newField);

	crskit_projection_parameters parameters{};
	parameters.struct_size = sizeof(parameters) - 8;
	parameters.method_epsg_code = CRSKIT_METHOD_TRANSVERSE_MERCATOR;
	parameters.scale_factor = 0.9996;
	crskit_crs* projected{};
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_projected("x", crs.get(), &parameters, &projected));
	EXPECT_EQ(nullptr, projected);

	crskit_ntv2_limits limits{};
	limits.struct_size = 4;
	crskit_ntv2_grid* grid{};
	std::uint8_t bytes[1]{};
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_ntv2_grid_load(bytes, sizeof(bytes), "grid", &limits, &grid));
}
