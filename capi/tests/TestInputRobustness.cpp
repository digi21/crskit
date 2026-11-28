// Tests that excessive WKT nesting returns CRSKIT_E_WKT_PARSE.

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
