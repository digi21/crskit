// main() of crskit_c_tests: records what the C API does before and during crskit_initialize, initialises it with an empty
// grid directory and initialises the crskit C++ library that TestAgainstCppApi.cpp uses as the reference.

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>

#include "TestSupport.h"

#include "CrsKit.h"
#include "SqliteProvider.h"

namespace
{
	CrsKitCTests::InitializationResults gInitializationResults;
	std::string gEmptyGridDirectoryPath;

	constexpr char const* kEnvironmentVariable = "DIGI21_EPSG_SQLITE";

	auto SetEpsgDatabaseEnvironmentVariable(std::string const& value) -> void
	{
#ifdef _WIN32
		(void)_putenv_s(kEnvironmentVariable, value.c_str());
#else
		if (value.empty())
			(void)unsetenv(kEnvironmentVariable);
		else
			(void)setenv(kEnvironmentVariable, value.c_str(), 1);
#endif
	}

	auto ReadEpsgDatabaseEnvironmentVariable() -> std::string
	{
#ifdef _WIN32
		char* value{};
		std::size_t length{};
		if (0 != _dupenv_s(&value, &length, kEnvironmentVariable) || nullptr == value)
			return {};
		std::string result{ value };
		std::free(value);
		return result;
#else
		auto const* value = std::getenv(kEnvironmentVariable);
		return nullptr == value ? std::string{} : std::string{ value };
#endif
	}

	auto RecordInitialization(std::string const& databasePath) -> void
	{
		auto& results = gInitializationResults;

		crskit_crs* crs{ reinterpret_cast<crskit_crs*>(&results) };
		results.createBeforeInitialize = crskit_crs_create_from_epsg(4258, &crs);
		results.crsIsNullAfterCreateBeforeInitialize = nullptr == crs;

		std::size_t required{};
		results.epsgVersionBeforeInitialize = crskit_get_epsg_version(nullptr, 0, &required);

		double const points[]{ 40.0, -3.0, 41.0, -3.0 };
		double distance{}, azimuth{};
		results.geodesicBeforeInitialize = crskit_geodesic_inverse(6378137.0, 1.0 / 298.257222101, points, &distance, &azimuth, 1, nullptr);

		crskit_ntv2_grid* grid{};
		std::uint8_t const bytes[16]{};
		results.ntv2LoadBeforeInitialize = crskit_ntv2_grid_load(bytes, sizeof(bytes), "empty", nullptr, &grid);
		crskit_ntv2_grid_release(grid);

		// Without the environment variable, the path of the argument is used.
		SetEpsgDatabaseEnvironmentVariable({});
		auto const missingDatabase = (std::filesystem::temp_directory_path() / "crskit_c_tests_missing.sqlite").string();
		results.initializeWithMissingDatabase = crskit_initialize(missingDatabase.c_str(), nullptr);
		results.initializeWithMissingDatabaseMessage = CrsKitCTests::LastErrorMessage();
		results.initializeWithNullPathWithoutEnvironment = crskit_initialize(nullptr, nullptr);

		// With the environment variable, its value replaces the path of the argument.
		SetEpsgDatabaseEnvironmentVariable(databasePath);
		results.initializeWithEnvironmentPriority = crskit_initialize(missingDatabase.c_str(), gEmptyGridDirectoryPath.c_str());
		results.secondInitialize = crskit_initialize(databasePath.c_str(), nullptr);
	}

	auto InitializeCppLibrary(std::string const& databasePath) -> void
	{
		CrsKit::Initialize(std::make_shared<CrsKit::Epsg::SQliteProvider>(databasePath));
	}
}

namespace CrsKitCTests
{
	auto GetInitializationResults() -> InitializationResults const&
	{
		return gInitializationResults;
	}

	auto GetEmptyGridDirectoryPath() -> std::string const&
	{
		return gEmptyGridDirectoryPath;
	}
}

int main(int argc, char** argv)
{
	::testing::InitGoogleTest(&argc, argv);

	auto databasePath = ReadEpsgDatabaseEnvironmentVariable();
	if (databasePath.empty())
		databasePath = "C:/ProgramData/Digi3D.NET/OpenGis/epsg-fiel.sqlite";
	if (!std::filesystem::is_regular_file(databasePath))
	{
		std::cerr << "EPSG database not found: '" << databasePath << "'. Set " << kEnvironmentVariable << ".\n";
		return 1;
	}

	auto const emptyGridDirectory = std::filesystem::temp_directory_path() / "crskit_c_tests_empty_grid_directory";
	std::filesystem::remove_all(emptyGridDirectory);
	std::filesystem::create_directories(emptyGridDirectory);
	gEmptyGridDirectoryPath = CrsKit::ConvertPathToUtf8String(emptyGridDirectory / "");

	RecordInitialization(databasePath);
	InitializeCppLibrary(databasePath);
	return RUN_ALL_TESTS();
}
