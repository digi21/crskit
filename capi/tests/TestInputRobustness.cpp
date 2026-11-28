// Tests the status returned for deeply nested WKT, numbers out of range in WKT, ellipsoids that WKT describes with invalid
// values, names that the C API rejects, and pairs of coordinate reference systems with no transformation.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#  define NOMINMAX
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#else
#  include <pthread.h>
#endif

#include "TestSupport.h"

using namespace CrsKitCTests;

namespace
{
	// Runs function on a new thread whose stack has stackBytes bytes and waits for that thread to finish.
	auto RunOnThreadWithStack(std::size_t stackBytes, std::function<void()> function) -> void
	{
#ifdef _WIN32
		auto const entry = [](void* parameter) -> DWORD
		{
			(*static_cast<std::function<void()>*>(parameter))();
			return 0;
		};
		auto* const thread = ::CreateThread(nullptr, stackBytes, entry, &function, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
		ASSERT_NE(nullptr, thread);
		::WaitForSingleObject(thread, INFINITE);
		::CloseHandle(thread);
#else
		pthread_attr_t attributes;
		ASSERT_EQ(0, pthread_attr_init(&attributes));
		ASSERT_EQ(0, pthread_attr_setstacksize(&attributes, stackBytes));
		pthread_t thread{};
		auto const entry = [](void* parameter) -> void*
		{
			(*static_cast<std::function<void()>*>(parameter))();
			return nullptr;
		};
		ASSERT_EQ(0, pthread_create(&thread, &attributes, entry, &function));
		pthread_join(thread, nullptr);
		pthread_attr_destroy(&attributes);
#endif
	}

	auto CreateFromWkt(std::string const& wkt, crskit_crs** crs) -> crskit_status
	{
		*crs = nullptr;
		return crskit_crs_create_from_wkt(wkt.c_str(), crs);
	}

	auto CreateGeographicWkt1(std::string const& semiMajorAxis, std::string const& inverseFlattening) -> std::string
	{
		return "GEOGCS[\"g\",DATUM[\"d\",SPHEROID[\"s\"," + semiMajorAxis + "," + inverseFlattening + "]],PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]";
	}

	auto CreateGeographicWkt2(std::string const& semiMajorAxis, std::string const& inverseFlattening) -> std::string
	{
		return "GEOGCRS[\"g\",DATUM[\"d\",ELLIPSOID[\"e\"," + semiMajorAxis + "," + inverseFlattening + ",LENGTHUNIT[\"metre\",1]]],PRIMEM[\"Greenwich\",0,ANGLEUNIT[\"degree\",0.0174532925199433]],"
			"CS[ellipsoidal,2],AXIS[\"latitude\",north,ORDER[1]],AXIS[\"longitude\",east,ORDER[2]],ANGLEUNIT[\"degree\",0.0174532925199433]]";
	}

	auto GetWkt(crskit_crs const* crs, int32_t version) -> std::string
	{
		std::size_t required{};
		if (CRSKIT_E_BUFFER_TOO_SMALL != crskit_crs_get_wkt(crs, version, nullptr, 0, &required))
			return {};
		std::string wkt(required, '\0');
		EXPECT_EQ(CRSKIT_OK, crskit_crs_get_wkt(crs, version, wkt.data(), wkt.size(), &required)) << LastErrorMessage();
		wkt.resize(required - 1);
		return wkt;
	}

	// Deepest nesting of square brackets.
	auto GetMaximumBracketNestingDepth(std::string const& wkt) -> int
	{
		auto depth = 0, deepest = 0;
		auto quoted = false;
		for (auto const character : wkt)
		{
			if ('"' == character)
				quoted = !quoted;
			else if (!quoted && '[' == character)
				deepest = std::max(deepest, ++depth);
			else if (!quoted && ']' == character)
				--depth;
		}
		return deepest;
	}

	auto CreateNestedWkt(std::size_t depth, std::string const& opening, bool close) -> std::string
	{
		std::string wkt;
		wkt.reserve(depth * (opening.size() + 1));
		for (std::size_t i = 0; i < depth; ++i)
			wkt += opening;
		if (close)
			wkt.append(depth, ']');
		return wkt;
	}
}

TEST(CApiWktRobustness, NestedBracketsAreLimitedInDepth)
{
	for (auto const depth : { std::size_t{ 2000 }, std::size_t{ 50000 }, std::size_t{ 200000 } })
		for (auto const close : { false, true })
		{
			SCOPED_TRACE("depth " + std::to_string(depth) + (close ? ", closed" : ", open"));
			auto const wkt = CreateNestedWkt(depth, "GEOGCS[", close);
			auto const start = std::chrono::steady_clock::now();
			crskit_crs* crs{};
			EXPECT_EQ(CRSKIT_E_WKT_PARSE, CreateFromWkt(wkt, &crs));
			EXPECT_EQ(nullptr, crs);
			EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds{ 2 });
		}
}

TEST(CApiWktRobustness, ExcessiveNestingReturnsParseErrorOnThreadWith256KiBStack)
{
	// Checks that parsing 50000 nested bracket levels returns CRSKIT_E_WKT_PARSE on a thread with a 256 KiB stack.
	auto const wkt = CreateNestedWkt(50000, "GEOGCS[", false);
	crskit_status status{};
	RunOnThreadWithStack(256 * 1024, [&]
	{
		crskit_crs* crs{};
		status = CreateFromWkt(wkt, &crs);
		crskit_crs_release(crs);
	});
	EXPECT_EQ(CRSKIT_E_WKT_PARSE, status);
}

TEST(CApiWktRobustness, SelectedCatalogueWktParsesWithAtMost16BracketLevels)
{
	// For each listed EPSG code successfully loaded, checks that each exported WKT version parses successfully and has at
	// most 16 nested square-bracket levels; the parser limit is 64.
	auto deepest = 0;
	for (auto const code : { 4258, 4326, 4979, 4936, 25830, 3035, 23030, 5782, 5703, 6340, 9518 })
	{
		crskit_crs* handle{};
		if (CRSKIT_OK != crskit_crs_create_from_epsg(code, &handle))
			continue;
		Crs const crs{ handle };
		for (auto version = CRSKIT_WKT1; version <= CRSKIT_WKT2_2019; ++version)
		{
			auto const wkt = GetWkt(crs.get(), version);
			deepest = std::max(deepest, GetMaximumBracketNestingDepth(wkt));
			crskit_crs* parsed{};
			EXPECT_EQ(CRSKIT_OK, CreateFromWkt(wkt, &parsed)) << code << ", version " << version << ": " << LastErrorMessage();
			crskit_crs_release(parsed);
		}
	}
	std::cout << "[ INFO ] maximum square-bracket nesting depth among the tested WKT strings, in levels: " << deepest << "\n";
	EXPECT_LE(deepest, 16);
}

TEST(CApiWktRobustness, CompoundCrsWithAProjectedCrsInWkt2StillParses)
{
	auto const wkt = CompoundProjectedAndVerticalWkt2();
	std::cout << "[ INFO ] bracket nesting of the compound CRS: " << GetMaximumBracketNestingDepth(wkt) << "\n";
	EXPECT_LE(GetMaximumBracketNestingDepth(wkt), 16);
	crskit_crs* handle{};
	ASSERT_EQ(CRSKIT_OK, CreateFromWkt(wkt, &handle)) << LastErrorMessage();
	Crs const crs{ handle };
	EXPECT_EQ(CRSKIT_CRS_KIND_COMPOUND, CrsInfo(crs.get()).kind);
	EXPECT_EQ(3, CrsInfo(crs.get()).dimension);
}
TEST(CApiWktRobustness, NumberOutOfRangeOrMalformedIsAWktParseError)
{
	crskit_crs* crs{};
	ASSERT_EQ(CRSKIT_OK, CreateFromWkt(CreateGeographicWkt1("6378137", "298.257222101"), &crs)) << LastErrorMessage();
	crskit_crs_release(crs);

	for (auto const* number : { "1e999999", "-1e999999", "1e-999999", "abc" })
	{
		SCOPED_TRACE(std::string{ "number '" } + number + "'");
		EXPECT_EQ(CRSKIT_E_WKT_PARSE, CreateFromWkt(CreateGeographicWkt1(number, "298"), &crs)) << LastErrorMessage();
		EXPECT_EQ(nullptr, crs);
		EXPECT_EQ(CRSKIT_E_WKT_PARSE, CreateFromWkt(CreateGeographicWkt1("6378137", number), &crs)) << LastErrorMessage();
		EXPECT_EQ(CRSKIT_E_WKT_PARSE, CreateFromWkt(CreateGeographicWkt2(number, "298"), &crs)) << LastErrorMessage();
	}
}

TEST(CApiWktRobustness, EllipsoidInWktIsValidatedAsInCreateGeographicFromEllipsoid)
{
	crskit_crs* crs{};
	// A sphere (inverse flattening 0) is valid.
	ASSERT_EQ(CRSKIT_OK, CreateFromWkt(CreateGeographicWkt1("6371000", "0"), &crs)) << LastErrorMessage();
	crskit_crs_release(crs);
	ASSERT_EQ(CRSKIT_OK, CreateFromWkt(CreateGeographicWkt2("6371000", "0"), &crs)) << LastErrorMessage();
	crskit_crs_release(crs);

	struct InvalidEllipsoidParameters { char const* semiMajorAxis; char const* inverseFlattening; };
	for (auto const& invalid : { InvalidEllipsoidParameters{ "nan", "298" }, InvalidEllipsoidParameters{ "6378137", "nan" }, InvalidEllipsoidParameters{ "inf", "298" }, InvalidEllipsoidParameters{ "6378137", "inf" }, InvalidEllipsoidParameters{ "0", "0" }, InvalidEllipsoidParameters{ "0", "298" },
		InvalidEllipsoidParameters{ "-6378137", "298" }, InvalidEllipsoidParameters{ "6378137", "-298" }, InvalidEllipsoidParameters{ "6378137", "1" }, InvalidEllipsoidParameters{ "6378137", "0.5" } })
	{
		SCOPED_TRACE(std::string{ "a " } + invalid.semiMajorAxis + ", 1/f " + invalid.inverseFlattening);
		EXPECT_EQ(CRSKIT_E_WKT_PARSE, CreateFromWkt(CreateGeographicWkt1(invalid.semiMajorAxis, invalid.inverseFlattening), &crs)) << LastErrorMessage();
		EXPECT_EQ(nullptr, crs);
		EXPECT_EQ(CRSKIT_E_WKT_PARSE, CreateFromWkt(CreateGeographicWkt2(invalid.semiMajorAxis, invalid.inverseFlattening), &crs)) << LastErrorMessage();
		EXPECT_EQ(nullptr, crs);

		// The function that takes the ellipsoid as arguments rejects the same values (nan and inf as numbers).
		auto const semiMajorAxis = std::string{ invalid.semiMajorAxis };
		auto const inverseFlattening = std::string{ invalid.inverseFlattening };
		EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_geographic_from_ellipsoid("e", std::stod(semiMajorAxis), std::stod(inverseFlattening), &crs));
	}
}

TEST(CApiWktRobustness, AvailableSelectedEpsgGeographicCrsSerializeAndParseSuccessfully)
{
	// WKT of EPSG CRSs with different ellipsoids (including a sphere and an ellipsoid given by its semi-minor axis) parse again.
	for (auto const code : { 4258, 4326, 4230, 4267, 4269, 4277, 4312, 4314, 4202, 4019, 4047, 4035, 4297, 4274 })
	{
		crskit_crs* handle{};
		if (CRSKIT_OK != crskit_crs_create_from_epsg(code, &handle))
			continue;
		Crs const crs{ handle };
		for (auto version = CRSKIT_WKT1; version <= CRSKIT_WKT2_2019; ++version)
		{
			crskit_crs* parsed{};
			EXPECT_EQ(CRSKIT_OK, CreateFromWkt(GetWkt(crs.get(), version), &parsed)) << code << ", version " << version << ": " << LastErrorMessage();
			crskit_crs_release(parsed);
		}
	}
}

TEST(CApiWktRobustness, NamesWithQuotesOrInvalidUtf8AreRejected)
{
	crskit_crs* crs{};
	for (auto const* name : { "a\"b", "\"", "a\xC3", "\xFF", "a\xC0\x80" "b", "a\xED\xA0\x80" "b", "a\xF4\x90\x80\x80" "b" })
	{
		SCOPED_TRACE(name);
		crs = reinterpret_cast<crskit_crs*>(&crs);
		EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_geographic_from_ellipsoid(name, 6378137.0, 298.257222101, &crs));
		EXPECT_EQ(nullptr, crs);
	}

	auto const geographic = CreateFromEpsg(4258);
	crskit_projection_parameters parameters{};
	parameters.struct_size = sizeof(parameters);
	parameters.method_epsg_code = CRSKIT_METHOD_TRANSVERSE_MERCATOR;
	parameters.scale_factor = 0.9996;
	for (auto const* name : { "a\"b", "a\xC3" })
	{
		crs = reinterpret_cast<crskit_crs*>(&crs);
		EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_projected(name, geographic.get(), &parameters, &crs));
		EXPECT_EQ(nullptr, crs);
	}
}

TEST(CApiWktRobustness, NamesThatWktCanRepresentRoundTrip)
{
	// Non-ASCII UTF-8, commas, brackets and a backslash are text inside the quotes of the WKT.
	std::string const name = "H\xC3\xA1yford, 1909 [a] \\ \xE2\x82\xAC";
	auto const geographic = CreateGeographicFromEllipsoid(name.c_str(), 6378388.0, 297.0);
	ASSERT_NE(nullptr, geographic);
	EXPECT_EQ(name, CrsName(geographic.get()));

	for (auto version = CRSKIT_WKT1; version <= CRSKIT_WKT2_2019; ++version)
	{
		auto const wkt = GetWkt(geographic.get(), version);
		crskit_crs* parsed{};
		ASSERT_EQ(CRSKIT_OK, CreateFromWkt(wkt, &parsed)) << version << ": " << LastErrorMessage() << "\n" << wkt;
		Crs const crs{ parsed };
		EXPECT_EQ(name, CrsName(crs.get())) << version;
		EXPECT_EQ(wkt, GetWkt(crs.get(), version)) << version;
	}
}

TEST(CApiWktRobustness, Epsg4936AndEpsg5782ReturnTransformationNotFoundInBothDirections)
{
	auto const geocentric = CreateFromEpsg(4936);
	auto const vertical = CreateFromEpsg(5782);
	ASSERT_NE(nullptr, geocentric);
	ASSERT_NE(nullptr, vertical);
	crskit_transformation* transformation{};
	EXPECT_EQ(CRSKIT_E_TRANSFORMATION_NOT_FOUND, crskit_transformation_create(geocentric.get(), vertical.get(), 0, &transformation)) << LastErrorMessage();
	EXPECT_EQ(nullptr, transformation);
	EXPECT_EQ(CRSKIT_E_TRANSFORMATION_NOT_FOUND, crskit_transformation_create(vertical.get(), geocentric.get(), 0, &transformation)) << LastErrorMessage();
	EXPECT_EQ(nullptr, transformation);
}
