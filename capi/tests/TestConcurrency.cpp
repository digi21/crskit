// Concurrency of the C API: 8 threads call the coordinate functions on the same handles while 2 threads create, use and
// release other handles. The results of each thread must equal, bit for bit, the results computed on one thread before the
// threads start.

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <latch>
#include <limits>
#include <numbers>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "Ntv2GridBuilder.h"
#include "TestSupport.h"

using namespace CrsKitCTests;

namespace
{
	constexpr int kWorkerThreadCount = 8;
	constexpr int kHandleThreadCount = 2;
	constexpr std::size_t kPerThreadPointCount = 10000;
	// Maximum number of points processed by one coordinate call in a worker thread.
	constexpr std::size_t kPerCallPointCount = 250;

	constexpr double kGrs80SemiMajorAxis = 6378137.0;
	constexpr double kGrs80Flattening = 1.0 / 298.257222101;

	// Calls a coordinate function on pointCount points; output receives outputPointValueCount values per point.
	using BatchFunction = std::function<crskit_status(double const* input, double* output, std::size_t pointCount, std::int32_t* pointStatus)>;
	// Value valueIndex of the input point pointIndex of the worker thread threadIndex.
	using InputFunction = std::function<double(int threadIndex, std::size_t pointIndex, std::size_t valueIndex)>;

	struct ConcurrencyCase
	{
		std::string name;
		std::size_t inputPointValueCount{};
		std::size_t outputPointValueCount{};
		InputFunction input;
		BatchFunction run;
	};

	struct BatchResult
	{
		std::vector<double> output;
		std::vector<std::int32_t> pointStatus;
		// The first status other than CRSKIT_OK that a call returned; CRSKIT_OK when every call returned it.
		crskit_status status{ CRSKIT_OK };
	};

	// Value in [0, 1) that depends only on the three indices (SplitMix64 of the indices).
	auto UniformValue(int threadIndex, std::size_t pointIndex, std::size_t valueIndex) -> double
	{
		auto x = (static_cast<std::uint64_t>(threadIndex) << 48) ^ (static_cast<std::uint64_t>(pointIndex) << 8) ^ static_cast<std::uint64_t>(valueIndex);
		x += 0x9E3779B97F4A7C15ull;
		x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
		x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
		x ^= x >> 31;
		return static_cast<double>(x >> 11) * 0x1.0p-53;
	}

	// Input whose value valueIndex is uniform in [ranges[valueIndex].first, ranges[valueIndex].second).
	auto CreateUniformInputFunction(std::vector<std::pair<double, double>> ranges) -> InputFunction
	{
		return [ranges = std::move(ranges)](int threadIndex, std::size_t pointIndex, std::size_t valueIndex)
		{
			auto const [low, high] = ranges[valueIndex];
			return low + (high - low) * UniformValue(threadIndex, pointIndex, valueIndex);
		};
	}

	// Input of a worker thread; the first value of every 1000th point (index 999, 1999, ...) is NaN, so that those points fail.
	auto CreateInput(ConcurrencyCase const& concurrencyCase, int threadIndex) -> std::vector<double>
	{
		auto const valueCount = concurrencyCase.inputPointValueCount;
		std::vector<double> input(kPerThreadPointCount * valueCount);
		for (std::size_t pointIndex = 0; pointIndex < kPerThreadPointCount; ++pointIndex)
			for (std::size_t valueIndex = 0; valueIndex < valueCount; ++valueIndex)
				input[pointIndex * valueCount + valueIndex] = concurrencyCase.input(threadIndex, pointIndex, valueIndex);
		for (auto pointIndex = std::size_t{ 999 }; pointIndex < kPerThreadPointCount; pointIndex += 1000)
			input[pointIndex * valueCount] = std::numeric_limits<double>::quiet_NaN();
		return input;
	}

	auto RunCoordinateCaseInBatches(ConcurrencyCase const& concurrencyCase, std::vector<double> const& input, std::size_t perCallPointCount) -> BatchResult
	{
		auto const pointCount = input.size() / concurrencyCase.inputPointValueCount;
		BatchResult result;
		result.output.assign(pointCount * concurrencyCase.outputPointValueCount, 0.0);
		result.pointStatus.assign(pointCount, -1);
		for (std::size_t firstPointIndex = 0; firstPointIndex < pointCount; firstPointIndex += perCallPointCount)
		{
			auto const callPointCount = std::min(perCallPointCount, pointCount - firstPointIndex);
			auto const status = concurrencyCase.run(input.data() + firstPointIndex * concurrencyCase.inputPointValueCount,
				result.output.data() + firstPointIndex * concurrencyCase.outputPointValueCount, callPointCount, result.pointStatus.data() + firstPointIndex);
			if (CRSKIT_OK == result.status)
				result.status = status;
		}
		return result;
	}

	// Empty when actual equals expected bit for bit; otherwise the first difference.
	auto DescribeFirstDifference(BatchResult const& expected, BatchResult const& actual) -> std::string
	{
		if (expected.status != actual.status)
			return std::format("the status is {} instead of {}", actual.status, expected.status);
		for (std::size_t outputValueIndex = 0; outputValueIndex < expected.output.size(); ++outputValueIndex)
			if (std::bit_cast<std::uint64_t>(expected.output[outputValueIndex]) != std::bit_cast<std::uint64_t>(actual.output[outputValueIndex]))
				return std::format("output value {} is {:.17g} instead of {:.17g}", outputValueIndex, actual.output[outputValueIndex], expected.output[outputValueIndex]);
		for (std::size_t pointIndex = 0; pointIndex < expected.pointStatus.size(); ++pointIndex)
			if (expected.pointStatus[pointIndex] != actual.pointStatus[pointIndex])
				return std::format("the status of point {} is {} instead of {}", pointIndex, actual.pointStatus[pointIndex], expected.pointStatus[pointIndex]);
		return {};
	}

	auto CreateInverse(crskit_transformation const* transformation) -> Transformation
	{
		crskit_transformation* inverse{};
		EXPECT_EQ(CRSKIT_OK, crskit_transformation_create_inverse(transformation, &inverse)) << LastErrorMessage();
		return Transformation{ inverse };
	}

	auto LoadGrid(Bytes const& bytes) -> Grid
	{
		crskit_ntv2_grid* grid{};
		EXPECT_EQ(CRSKIT_OK, crskit_ntv2_grid_load(bytes.data(), bytes.size(), "concurrency.gsb", nullptr, &grid)) << LastErrorMessage();
		return Grid{ grid };
	}

	// A parent subgrid whose shift changes with the row and the column, and a child subgrid with a smaller increment.
	auto CreateGridSpec() -> GridSpec
	{
		GridSpec spec;
		spec.subgrids[0].shift = [](int row, int column) { return Shift{ 1.0f + 0.25f * static_cast<float>(row), 2.0f - 0.125f * static_cast<float>(column) }; };
		SubgridSpec child;
		child.name = "CHILD";
		child.parent = "SUB";
		child.southLatitudeArcSeconds = 144060.0;
		child.northLatitudeArcSeconds = 144120.0;
		child.eastLongitudeArcSeconds = -540.0;
		child.westLongitudeArcSeconds = -480.0;
		child.latitudeIncrementArcSeconds = 30.0;
		child.longitudeIncrementArcSeconds = 30.0;
		child.shift = [](int row, int column) { return Shift{ 5.0f + 0.5f * static_cast<float>(row), -1.0f + 0.5f * static_cast<float>(column) }; };
		spec.subgrids.push_back(child);
		return spec;
	}

	// Handles that every worker thread uses.
	struct SharedHandles
	{
		Crs etrs89{ CreateFromEpsg(4258) };
		Crs ed50{ CreateFromEpsg(4230) };
		Crs madrid{ CreateFromEpsg(4903) };
		Crs etrs89Utm30{ CreateFromEpsg(25830) };
		Crs ed50Utm30{ CreateFromEpsg(23030) };
		Crs lambert93{ CreateFromEpsg(2154) };
		Transformation ed50ToEtrs89{ CreateTransformation(ed50.get(), etrs89.get(), 1588) };
		Transformation etrs89ToEd50{ CreateInverse(ed50ToEtrs89.get()) };
		Transformation ed50Utm30ToEtrs89Utm30{ CreateTransformation(ed50Utm30.get(), etrs89Utm30.get(), 1588) };
		Transformation madridToEd50{ CreateTransformation(madrid.get(), ed50.get(), 1026) };
		Bytes gridBytes{ BuildGrid(CreateGridSpec()) };
		Grid grid{ LoadGrid(gridBytes) };
	};

	auto CreateProjectionCases(SharedHandles const& handles) -> std::vector<ConcurrencyCase>
	{
		struct ProjectedCrs
		{
			char const* name;
			crskit_crs const* crs;
			std::pair<double, double> latitudeRange, longitudeRange, eastingRange, northingRange;
		};

		std::vector<ConcurrencyCase> cases;
		for (auto const& projected : {
			ProjectedCrs{ "EPSG:25830", handles.etrs89Utm30.get(), { 36.0, 44.0 }, { -9.5, 3.5 }, { 200000.0, 800000.0 }, { 3990000.0, 4880000.0 } },
			ProjectedCrs{ "EPSG:2154", handles.lambert93.get(), { 42.0, 51.0 }, { -5.0, 8.0 }, { 100000.0, 1200000.0 }, { 6100000.0, 7100000.0 } } })
		{
			auto const* crs = projected.crs;
			cases.push_back({ std::format("{} forward", projected.name), 2, 2, CreateUniformInputFunction({ projected.latitudeRange, projected.longitudeRange }),
				[crs](double const* input, double* output, std::size_t pointCount, std::int32_t* pointStatus)
				{
					return crskit_projection_forward(crs, input, output, pointCount, pointStatus);
				} });
			cases.push_back({ std::format("{} inverse", projected.name), 2, 2, CreateUniformInputFunction({ projected.eastingRange, projected.northingRange }),
				[crs](double const* input, double* output, std::size_t pointCount, std::int32_t* pointStatus)
				{
					return crskit_projection_inverse(crs, input, output, pointCount, pointStatus);
				} });
			cases.push_back({ std::format("{} scale factor and convergence", projected.name), 2, 2, CreateUniformInputFunction({ projected.latitudeRange, projected.longitudeRange }),
				[crs](double const* input, double* output, std::size_t pointCount, std::int32_t* pointStatus)
				{
					std::vector<double> scaleFactors(pointCount), convergences(pointCount);
					auto const status = crskit_projection_get_point_scale_factor_and_convergence(crs, input, scaleFactors.data(), convergences.data(), pointCount, pointStatus);
					for (std::size_t pointIndex = 0; pointIndex < pointCount; ++pointIndex)
					{
						output[2 * pointIndex] = scaleFactors[pointIndex];
						output[2 * pointIndex + 1] = convergences[pointIndex];
					}
					return status;
				} });
		}
		return cases;
	}

	auto CreateTransformationCase(std::string name, crskit_transformation const* transformation, std::vector<std::pair<double, double>> ranges) -> ConcurrencyCase
	{
		auto const valueCount = ranges.size();
		return { std::move(name), valueCount, valueCount, CreateUniformInputFunction(std::move(ranges)),
			[transformation](double const* input, double* output, std::size_t pointCount, std::int32_t* pointStatus)
			{
				return crskit_transformation_transform(transformation, input, output, pointCount, pointStatus);
			} };
	}

	auto CreateTransformationCases(SharedHandles const& handles) -> std::vector<ConcurrencyCase>
	{
		return {
			CreateTransformationCase("ED50 to ETRS89 with EPSG:1588", handles.ed50ToEtrs89.get(), { { 36.0, 43.5 }, { -9.0, 3.0 } }),
			CreateTransformationCase("ETRS89 to ED50 with the inverse of EPSG:1588", handles.etrs89ToEd50.get(), { { 36.0, 43.5 }, { -9.0, 3.0 } }),
			CreateTransformationCase("ED50 / UTM 30N to ETRS89 / UTM 30N with EPSG:1588", handles.ed50Utm30ToEtrs89Utm30.get(), { { 300000.0, 700000.0 }, { 4000000.0, 4800000.0 } }),
			CreateTransformationCase("Madrid 1870 (Madrid) to ED50 with EPSG:1026", handles.madridToEd50.get(), { { 36.0, 43.5 }, { -5.5, 7.0 } }),
		};
	}

	auto CreateNtv2Cases(SharedHandles const& handles) -> std::vector<ConcurrencyCase>
	{
		// Points inside the grid; the latitude of every 1000th point (index 500, 1500, ...) is outside it.
		auto const input = [](int threadIndex, std::size_t pointIndex, std::size_t valueIndex)
		{
			if (0 == valueIndex && 500 == pointIndex % 1000)
				return 45.0;
			auto const [low, high] = 0 == valueIndex ? std::pair{ 40.001, 40.049 } : std::pair{ 0.118, 0.165 };
			return low + (high - low) * UniformValue(threadIndex, pointIndex, valueIndex);
		};

		std::vector<ConcurrencyCase> cases;
		for (auto const inverse : { 0, 1 })
		{
			auto const* grid = handles.grid.get();
			cases.push_back({ 0 == inverse ? "NTv2 direct" : "NTv2 inverse", 2, 2, input,
				[grid, inverse](double const* in, double* output, std::size_t pointCount, std::int32_t* pointStatus)
				{
					return crskit_ntv2_grid_apply(grid, inverse, in, output, pointCount, pointStatus);
				} });
		}
		return cases;
	}

	auto CreateGeodesicAndGeocentricCases(SharedHandles const& handles) -> std::vector<ConcurrencyCase>
	{
		auto const* etrs89 = handles.etrs89.get();

		// Both latitudes are in [-70, 70) degrees and both longitudes are in [-30, 30) degrees.
		ConcurrencyCase inverseCase{ "Geodesic inverse on GRS80", 4, 2, CreateUniformInputFunction({ { -70.0, 70.0 }, { -30.0, 30.0 }, { -70.0, 70.0 }, { -30.0, 30.0 } }),
			[](double const* input, double* output, std::size_t pointCount, std::int32_t* pointStatus)
			{
				std::vector<double> distances(pointCount), azimuths(pointCount);
				auto const status = crskit_geodesic_inverse(kGrs80SemiMajorAxis, kGrs80Flattening, input, distances.data(), azimuths.data(), pointCount, pointStatus);
				for (std::size_t pointIndex = 0; pointIndex < pointCount; ++pointIndex)
				{
					output[2 * pointIndex] = distances[pointIndex];
					output[2 * pointIndex + 1] = azimuths[pointIndex];
				}
				return status;
			} };

		// Input (latitude1, longitude1, azimuth1, distance in metres).
		ConcurrencyCase directCase{ "Geodesic direct on GRS80", 4, 2, CreateUniformInputFunction({ { -70.0, 70.0 }, { -180.0, 180.0 }, { 0.0, 360.0 }, { 0.0, 2.0e7 } }),
			[](double const* input, double* output, std::size_t pointCount, std::int32_t* pointStatus)
			{
				std::vector<double> starts(3 * pointCount), distances(pointCount);
				for (std::size_t pointIndex = 0; pointIndex < pointCount; ++pointIndex)
				{
					std::copy_n(input + 4 * pointIndex, 3, starts.data() + 3 * pointIndex);
					distances[pointIndex] = input[4 * pointIndex + 3];
				}
				return crskit_geodesic_direct(kGrs80SemiMajorAxis, kGrs80Flattening, starts.data(), distances.data(), output, pointCount, pointStatus);
			} };

		ConcurrencyCase toGeocentricCase{ "ETRS89 geodetic to geocentric", 3, 3, CreateUniformInputFunction({ { -89.0, 89.0 }, { -180.0, 180.0 }, { -100.0, 5000.0 } }),
			[etrs89](double const* input, double* output, std::size_t pointCount, std::int32_t* pointStatus)
			{
				return crskit_geodetic_to_geocentric(etrs89, input, output, pointCount, pointStatus);
			} };

		// Geocentric coordinates of points between 6356 km and 6390 km from the centre.
		ConcurrencyCase toGeodeticCase{ "ETRS89 geocentric to geodetic", 3, 3,
			[](int threadIndex, std::size_t pointIndex, std::size_t valueIndex)
			{
				auto const latitude = (-89.0 + 178.0 * UniformValue(threadIndex, pointIndex, 0)) * std::numbers::pi / 180.0;
				auto const longitude = (-180.0 + 360.0 * UniformValue(threadIndex, pointIndex, 1)) * std::numbers::pi / 180.0;
				auto const radius = 6356000.0 + 34000.0 * UniformValue(threadIndex, pointIndex, 2);
				switch (valueIndex)
				{
				case 0: return radius * std::cos(latitude) * std::cos(longitude);
				case 1: return radius * std::cos(latitude) * std::sin(longitude);
				default: return radius * std::sin(latitude);
				}
			},
			[etrs89](double const* input, double* output, std::size_t pointCount, std::int32_t* pointStatus)
			{
				return crskit_geocentric_to_geodetic(etrs89, input, output, pointCount, pointStatus);
			} };

		return { inverseCase, directCase, toGeocentricCase, toGeodeticCase };
	}

	auto CreateAllCases(SharedHandles const& handles) -> std::vector<ConcurrencyCase>
	{
		std::vector<ConcurrencyCase> cases;
		for (auto&& group : { CreateProjectionCases(handles), CreateTransformationCases(handles), CreateNtv2Cases(handles), CreateGeodesicAndGeocentricCases(handles) })
			cases.insert(cases.end(), group.begin(), group.end());
		return cases;
	}

	// Creates, uses and releases handles, several of them created from the shared handles, until stop is requested; runs
	// at least one cycle. Counts the calls that do not return the expected status, because the gtest assertions run on the
	// main thread.
	auto CreateUseAndReleaseHandles(std::stop_token const& stop, SharedHandles const& handles, int handleThreadIndex,
		std::atomic<int>& failedCallCount, std::atomic<int>& cycleCount) -> void
	{
		auto const countUnexpectedStatus = [&failedCallCount](crskit_status expected, crskit_status actual)
		{
			if (expected != actual)
				++failedCallCount;
		};
		double const geographicPoint[]{ 40.0, -3.0 };
		double const utmPoint[]{ 440000.0, 4474000.0 };
		double output[2]{};

		do
		{
			crskit_crs* crs{};
			countUnexpectedStatus(CRSKIT_OK, crskit_crs_create_from_epsg(0 == handleThreadIndex % 2 ? 25830 : 2154, &crs));
			countUnexpectedStatus(CRSKIT_OK, crskit_projection_forward(crs, geographicPoint, output, 1, nullptr));
			crskit_crs_release(crs);

			crs = nullptr;
			countUnexpectedStatus(CRSKIT_OK, crskit_crs_create_utm(handles.etrs89.get(), 31, 0, &crs));
			crskit_crs_release(crs);

			crskit_transformation* transformation{};
			countUnexpectedStatus(CRSKIT_OK, crskit_transformation_create(handles.ed50.get(), handles.etrs89.get(), 1588, &transformation));
			countUnexpectedStatus(CRSKIT_OK, crskit_transformation_transform(transformation, geographicPoint, output, 1, nullptr));
			crskit_transformation_release(transformation);

			transformation = nullptr;
			countUnexpectedStatus(CRSKIT_OK, crskit_transformation_create(handles.ed50Utm30.get(), handles.etrs89Utm30.get(), 1588, &transformation));
			countUnexpectedStatus(CRSKIT_OK, crskit_transformation_transform(transformation, utmPoint, output, 1, nullptr));
			crskit_transformation_release(transformation);

			transformation = nullptr;
			countUnexpectedStatus(CRSKIT_OK, crskit_transformation_create_inverse(handles.ed50ToEtrs89.get(), &transformation));
			countUnexpectedStatus(CRSKIT_OK, crskit_transformation_transform(transformation, geographicPoint, output, 1, nullptr));
			crskit_transformation_release(transformation);

			crskit_ntv2_grid* grid{};
			double const gridPoint[]{ 40.02, 0.14 };
			countUnexpectedStatus(CRSKIT_OK, crskit_ntv2_grid_load(handles.gridBytes.data(), handles.gridBytes.size(), "copy.gsb", nullptr, &grid));
			countUnexpectedStatus(CRSKIT_OK, crskit_ntv2_grid_apply(grid, 0, gridPoint, output, 1, nullptr));
			crskit_ntv2_grid_release(grid);

			std::size_t requiredSize{};
			countUnexpectedStatus(CRSKIT_E_BUFFER_TOO_SMALL, crskit_crs_get_wkt(handles.lambert93.get(), CRSKIT_WKT2_2019, nullptr, 0, &requiredSize));
			std::string wkt(requiredSize, '\0');
			countUnexpectedStatus(CRSKIT_OK, crskit_crs_get_wkt(handles.lambert93.get(), CRSKIT_WKT2_2019, wkt.data(), wkt.size(), &requiredSize));

			std::int32_t equivalent{};
			countUnexpectedStatus(CRSKIT_OK, crskit_crs_are_equivalent(handles.etrs89Utm30.get(), handles.ed50Utm30.get(), &equivalent));

			std::size_t operationCount{};
			countUnexpectedStatus(CRSKIT_OK, crskit_list_operations(handles.ed50.get(), handles.etrs89.get(), nullptr, 0, &operationCount));

			++cycleCount;
		}
		while (!stop.stop_requested());
	}

	enum class Schedule
	{
		// All worker threads wait at a shared latch before running each case. Calls that accept a handle share that handle across
		// workers.
		OneCaseAtATime,
		// Worker thread t processes the cases sequentially in cyclic order, beginning at index t modulo the case count.
		RotatedCaseOrderPerThread,
	};

	// Computes the results of every case for every worker thread on this thread, then runs the cases on kWorkerThreadCount
	// threads while kHandleThreadCount threads create and release handles, and compares the results.
	auto RunOnWorkerThreadsAndCompare(SharedHandles const& handles, std::vector<ConcurrencyCase> const& cases, Schedule schedule) -> void
	{
		auto const caseCount = cases.size();
		std::vector<std::vector<std::vector<double>>> inputs(caseCount);
		std::vector<std::vector<BatchResult>> references(caseCount);
		for (std::size_t caseIndex = 0; caseIndex < caseCount; ++caseIndex)
		{
			for (auto threadIndex = 0; threadIndex < kWorkerThreadCount; ++threadIndex)
			{
				inputs[caseIndex].push_back(CreateInput(cases[caseIndex], threadIndex));
				references[caseIndex].push_back(RunCoordinateCaseInBatches(cases[caseIndex], inputs[caseIndex].back(), kPerThreadPointCount));
				auto const& pointStatus = references[caseIndex].back().pointStatus;
				auto const succeededPointCount = std::ranges::count(pointStatus, CRSKIT_OK);
				ASSERT_GE(succeededPointCount, static_cast<std::ptrdiff_t>(kPerThreadPointCount * 98 / 100)) << cases[caseIndex].name;
				ASSERT_EQ(CRSKIT_SOME_POINTS_FAILED, references[caseIndex].back().status) << cases[caseIndex].name;
			}
		}

		std::vector<std::vector<BatchResult>> results(caseCount, std::vector<BatchResult>(kWorkerThreadCount));
		std::atomic<int> failedHandleCallCount{}, handleCycleCount{};
		{
			std::vector<std::jthread> handleThreads;
			for (auto handleThreadIndex = 0; handleThreadIndex < kHandleThreadCount; ++handleThreadIndex)
				handleThreads.emplace_back([&, handleThreadIndex](std::stop_token const& stop)
				{
					CreateUseAndReleaseHandles(stop, handles, handleThreadIndex, failedHandleCallCount, handleCycleCount);
				});

			auto const runWorkers = [&](auto&& runThread)
			{
				std::latch start{ kWorkerThreadCount };
				std::vector<std::jthread> workers;
				for (auto threadIndex = 0; threadIndex < kWorkerThreadCount; ++threadIndex)
					workers.emplace_back([&, threadIndex]
					{
						start.arrive_and_wait();
						runThread(threadIndex);
					});
			};

			if (Schedule::OneCaseAtATime == schedule)
			{
				for (std::size_t caseIndex = 0; caseIndex < caseCount; ++caseIndex)
					runWorkers([&, caseIndex](int threadIndex)
					{
						results[caseIndex][threadIndex] = RunCoordinateCaseInBatches(cases[caseIndex], inputs[caseIndex][threadIndex], kPerCallPointCount);
					});
			}
			else
			{
				runWorkers([&](int threadIndex)
				{
					for (std::size_t step = 0; step < caseCount; ++step)
					{
						auto const caseIndex = (static_cast<std::size_t>(threadIndex) + step) % caseCount;
						results[caseIndex][threadIndex] = RunCoordinateCaseInBatches(cases[caseIndex], inputs[caseIndex][threadIndex], kPerCallPointCount);
					}
				});
			}
		}

		EXPECT_EQ(0, failedHandleCallCount.load());
		EXPECT_GE(handleCycleCount.load(), kHandleThreadCount);
		for (std::size_t caseIndex = 0; caseIndex < caseCount; ++caseIndex)
			for (auto threadIndex = 0; threadIndex < kWorkerThreadCount; ++threadIndex)
			{
				auto const difference = DescribeFirstDifference(references[caseIndex][threadIndex], results[caseIndex][threadIndex]);
				EXPECT_TRUE(difference.empty()) << cases[caseIndex].name << ", thread " << threadIndex << ": " << difference;
			}
	}
}

TEST(CApiConcurrency, ProjectionsOnTheSameHandle)
{
	SharedHandles const handles;
	RunOnWorkerThreadsAndCompare(handles, CreateProjectionCases(handles), Schedule::OneCaseAtATime);
}

TEST(CApiConcurrency, TransformationsOnTheSameHandle)
{
	SharedHandles const handles;
	RunOnWorkerThreadsAndCompare(handles, CreateTransformationCases(handles), Schedule::OneCaseAtATime);
}

TEST(CApiConcurrency, Ntv2GridOnTheSameHandle)
{
	SharedHandles const handles;
	RunOnWorkerThreadsAndCompare(handles, CreateNtv2Cases(handles), Schedule::OneCaseAtATime);
}

TEST(CApiConcurrency, GeodesicAndGeocentricConversions)
{
	SharedHandles const handles;
	RunOnWorkerThreadsAndCompare(handles, CreateGeodesicAndGeocentricCases(handles), Schedule::OneCaseAtATime);
}

TEST(CApiConcurrency, CoordinateCasesInRotatedOrderPerThread)
{
	SharedHandles const handles;
	RunOnWorkerThreadsAndCompare(handles, CreateAllCases(handles), Schedule::RotatedCaseOrderPerThread);
}

TEST(CApiConcurrency, LastErrorMessageIsKeptPerThread)
{
	SharedHandles const handles;
	constexpr int kIterationCount = 100;

	// Worker thread t projects t + 2 points whose point t + 1 is NaN and creates a UTM CRS with zone 61 + t. The projection error
	// message identifies zero-based point index t + 1; the UTM creation error message identifies zone 61 + t.
	auto const failProjection = [&](int threadIndex) -> std::string
	{
		auto const pointCount = static_cast<std::size_t>(threadIndex) + 2;
		std::vector<double> points;
		for (std::size_t pointIndex = 0; pointIndex < pointCount; ++pointIndex)
			points.insert(points.end(), { 40.0, -3.0 });
		points[2 * (pointCount - 1)] = std::numeric_limits<double>::quiet_NaN();
		std::vector<double> projected(points.size());
		auto const status = crskit_projection_forward(handles.etrs89Utm30.get(), points.data(), projected.data(), pointCount, nullptr);
		return CRSKIT_SOME_POINTS_FAILED == status ? LastErrorMessage() : std::format("status {}", status);
	};
	auto const failUtmCreation = [&](int threadIndex) -> std::string
	{
		crskit_crs* crs{};
		auto const status = crskit_crs_create_utm(handles.etrs89.get(), 61 + threadIndex, 0, &crs);
		crskit_crs_release(crs);
		return CRSKIT_E_INVALID_ARGUMENT == status ? LastErrorMessage() : std::format("status {}", status);
	};
	auto const projectValidPoint = [&]
	{
		double const point[]{ 40.0, -3.0 };
		double projected[2]{};
		return crskit_projection_forward(handles.etrs89Utm30.get(), point, projected, 1, nullptr);
	};

	std::vector<std::string> expectedProjectionMessages, expectedUtmMessages;
	for (auto threadIndex = 0; threadIndex < kWorkerThreadCount; ++threadIndex)
	{
		expectedProjectionMessages.push_back(failProjection(threadIndex));
		EXPECT_NE(std::string::npos, expectedProjectionMessages.back().find(std::format("Point {} failed", threadIndex + 1))) << expectedProjectionMessages.back();
		expectedUtmMessages.push_back(failUtmCreation(threadIndex));
		EXPECT_NE(std::string::npos, expectedUtmMessages.back().find(std::format("zone is {}", 61 + threadIndex))) << expectedUtmMessages.back();
	}

	// The main thread keeps its own message while the other threads fail.
	auto const mainThreadMessage = failUtmCreation(kWorkerThreadCount);

	std::vector<int> mismatchCounts(kWorkerThreadCount);
	std::vector<std::string> firstMismatches(kWorkerThreadCount);
	std::atomic<int> failedHandleCallCount{}, handleCycleCount{};
	{
		std::vector<std::jthread> handleThreads;
		for (auto handleThreadIndex = 0; handleThreadIndex < kHandleThreadCount; ++handleThreadIndex)
			handleThreads.emplace_back([&, handleThreadIndex](std::stop_token const& stop)
			{
				CreateUseAndReleaseHandles(stop, handles, handleThreadIndex, failedHandleCallCount, handleCycleCount);
			});

		std::latch start{ kWorkerThreadCount };
		std::vector<std::jthread> workers;
		for (auto threadIndex = 0; threadIndex < kWorkerThreadCount; ++threadIndex)
			workers.emplace_back([&, threadIndex]
			{
				auto const recordMessageMismatch = [&](std::string const& actual, std::string const& expected)
				{
					if (actual != expected && 0 == mismatchCounts[threadIndex]++)
						firstMismatches[threadIndex] = std::format("'{}' instead of '{}'", actual, expected);
				};
				start.arrive_and_wait();
				for (auto iteration = 0; iteration < kIterationCount; ++iteration)
				{
					recordMessageMismatch(failProjection(threadIndex), expectedProjectionMessages[threadIndex]);
					recordMessageMismatch(CRSKIT_OK == projectValidPoint() ? LastErrorMessage() : "the valid point failed", expectedProjectionMessages[threadIndex]);
					recordMessageMismatch(failUtmCreation(threadIndex), expectedUtmMessages[threadIndex]);
					recordMessageMismatch(CRSKIT_OK == projectValidPoint() ? LastErrorMessage() : "the valid point failed", expectedUtmMessages[threadIndex]);
				}
			});
	}

	EXPECT_EQ(0, failedHandleCallCount.load());
	for (auto threadIndex = 0; threadIndex < kWorkerThreadCount; ++threadIndex)
		EXPECT_EQ(0, mismatchCounts[threadIndex]) << "thread " << threadIndex << ": " << firstMismatches[threadIndex];
	EXPECT_EQ(mainThreadMessage, LastErrorMessage());
}
