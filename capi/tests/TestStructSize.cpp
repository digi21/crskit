// struct_size rules of crskit_c.h: minimum size, output structures written up to min(struct_size, sizeof) bytes, input
// structures read up to min(struct_size, sizeof) bytes, and the stride of crskit_list_operations.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>

#include "Ntv2GridBuilder.h"
#include "TestSupport.h"

using namespace CrsKitCTests;

namespace
{
	constexpr unsigned char kGuardByte = 0xA5;
	constexpr std::size_t kGuardSize = 16;

	// A zero-initialised T with struct_size = structSize followed by kGuardSize bytes that hold kGuardByte.
	template <typename T>
	class GuardedStructure
	{
		alignas(T) unsigned char _bytes[sizeof(T) + kGuardSize];

	public:
		explicit GuardedStructure(std::uint32_t structSize)
		{
			std::memset(_bytes, kGuardByte, sizeof(_bytes));
			T zero{};
			zero.struct_size = structSize;
			std::memcpy(_bytes, &zero, sizeof(T));
		}

		auto Get() -> T* { return reinterpret_cast<T*>(_bytes); }
		auto CopyStructureAndGuardBytes() const -> std::string { return std::string{ reinterpret_cast<char const*>(_bytes), sizeof(_bytes) }; }

		auto GuardIsIntact() const -> bool
		{
			for (auto guardByteIndex = sizeof(T); guardByteIndex < sizeof(_bytes); ++guardByteIndex)
				if (kGuardByte != _bytes[guardByteIndex])
					return false;
			return true;
		}
	};

	// Output structure: the call writes sizeof(T) bytes when struct_size >= sizeof(T), sets struct_size to the bytes written
	// and rejects a smaller struct_size without writing.
	template <typename T>
	auto ExpectOutputStructureRules(std::function<crskit_status(T*)> const& call) -> void
	{
		for (auto const structSize : { static_cast<std::uint32_t>(sizeof(T)), static_cast<std::uint32_t>(sizeof(T) + kGuardSize), static_cast<std::uint32_t>(sizeof(T) + 1) })
		{
			SCOPED_TRACE("struct_size " + std::to_string(structSize));
			GuardedStructure<T> structure{ structSize };
			ASSERT_EQ(CRSKIT_OK, call(structure.Get())) << LastErrorMessage();
			EXPECT_EQ(sizeof(T), structure.Get()->struct_size);
			EXPECT_TRUE(structure.GuardIsIntact());
		}

		for (auto const structSize : { static_cast<std::uint32_t>(sizeof(T) - 1), static_cast<std::uint32_t>(sizeof(std::uint32_t)), std::uint32_t{ 0 } })
		{
			SCOPED_TRACE("struct_size " + std::to_string(structSize));
			GuardedStructure<T> structure{ structSize };
			auto const bytesBeforeCall = structure.CopyStructureAndGuardBytes();
			EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, call(structure.Get()));
			EXPECT_EQ(bytesBeforeCall, structure.CopyStructureAndGuardBytes());
		}

		EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, call(nullptr));
	}
}

TEST(CApiStructSize, CrsInfoIsAnOutputStructure)
{
	auto const crs = CreateFromEpsg(4258);
	ASSERT_NE(nullptr, crs);
	ExpectOutputStructureRules<crskit_crs_info>([&](crskit_crs_info* info) { return crskit_crs_get_info(crs.get(), info); });

	// With struct_size = sizeof(crskit_crs_info) + kGuardSize, epsg_code and semi_major_axis match the values returned for
	// sizeof(crskit_crs_info).
	GuardedStructure<crskit_crs_info> extendedCrsInfo{ sizeof(crskit_crs_info) + kGuardSize };
	ASSERT_EQ(CRSKIT_OK, crskit_crs_get_info(crs.get(), extendedCrsInfo.Get()));
	auto const reference = CrsInfo(crs.get());
	EXPECT_EQ(reference.epsg_code, extendedCrsInfo.Get()->epsg_code);
	EXPECT_EQ(reference.semi_major_axis, extendedCrsInfo.Get()->semi_major_axis);
}

TEST(CApiStructSize, TransformationInfoIsAnOutputStructure)
{
	auto const etrs89 = CreateFromEpsg(4258);
	auto const utm = CreateFromEpsg(25830);
	auto const transformation = CreateTransformation(etrs89.get(), utm.get(), 0);
	ASSERT_NE(nullptr, transformation);
	ExpectOutputStructureRules<crskit_transformation_info>([&](crskit_transformation_info* info) { return crskit_transformation_get_info(transformation.get(), info); });
}

TEST(CApiStructSize, Ntv2GridInfoIsAnOutputStructure)
{
	auto const bytes = BuildGrid({});
	crskit_ntv2_grid* handle{};
	ASSERT_EQ(CRSKIT_OK, crskit_ntv2_grid_load(bytes.data(), bytes.size(), "synthetic.gsb", nullptr, &handle)) << LastErrorMessage();
	Grid const grid{ handle };
	ExpectOutputStructureRules<crskit_ntv2_grid_info>([&](crskit_ntv2_grid_info* info) { return crskit_ntv2_grid_get_info(grid.get(), info); });
}

TEST(CApiStructSize, ListOperationsWritesSizeofBytesAtTheStrideOfTheCaller)
{
	auto const ed50 = CreateFromEpsg(4230);
	auto const etrs89 = CreateFromEpsg(4258);
	std::size_t count{};
	ASSERT_EQ(CRSKIT_OK, crskit_list_operations(ed50.get(), etrs89.get(), nullptr, 0, &count));
	ASSERT_GE(count, 3u);

	crskit_operation_info reference[3]{};
	reference[0].struct_size = sizeof(crskit_operation_info);
	std::size_t totalOperationCount{};
	ASSERT_EQ(CRSKIT_OK, crskit_list_operations(ed50.get(), etrs89.get(), reference, 3, &totalOperationCount));

	for (auto const additionalStrideBytes : { std::size_t{ 8 }, std::size_t{ 16 } })
	{
		SCOPED_TRACE("stride sizeof + " + std::to_string(additionalStrideBytes));
		auto const stride = sizeof(crskit_operation_info) + additionalStrideBytes;
		constexpr std::size_t kOperationCount = 3;
		alignas(crskit_operation_info) unsigned char buffer[3 * (sizeof(crskit_operation_info) + 16) + kGuardSize];
		std::memset(buffer, kGuardByte, sizeof(buffer));
		crskit_operation_info first{};
		first.struct_size = static_cast<std::uint32_t>(stride);
		std::memcpy(buffer, &first, sizeof(first));

		ASSERT_EQ(CRSKIT_OK, crskit_list_operations(ed50.get(), etrs89.get(), reinterpret_cast<crskit_operation_info*>(buffer), kOperationCount, &totalOperationCount)) << LastErrorMessage();
		EXPECT_EQ(count, totalOperationCount);
		for (std::size_t operationIndex = 0; operationIndex < kOperationCount; ++operationIndex)
		{
			crskit_operation_info written{};
			std::memcpy(&written, buffer + operationIndex * stride, sizeof(written));
			EXPECT_EQ(sizeof(crskit_operation_info), written.struct_size) << operationIndex;
			EXPECT_EQ(reference[operationIndex].epsg_code, written.epsg_code) << operationIndex;
			EXPECT_EQ(reference[operationIndex].method_epsg_code, written.method_epsg_code) << operationIndex;
			for (auto bufferByteIndex = operationIndex * stride + sizeof(crskit_operation_info); bufferByteIndex < (operationIndex + 1) * stride; ++bufferByteIndex)
				EXPECT_EQ(kGuardByte, buffer[bufferByteIndex]) << "operation " << operationIndex << ", byte " << bufferByteIndex;
		}
		for (auto bufferByteIndex = kOperationCount * stride; bufferByteIndex < sizeof(buffer); ++bufferByteIndex)
			ASSERT_EQ(kGuardByte, buffer[bufferByteIndex]) << "byte " << bufferByteIndex;
	}
}

TEST(CApiStructSize, ListOperationsRejectsAStrideBelowTheMinimumSize)
{
	auto const ed50 = CreateFromEpsg(4230);
	auto const etrs89 = CreateFromEpsg(4258);
	crskit_operation_info operations[2]{};
	std::size_t totalOperationCount{};
	for (auto const structSize : { static_cast<std::uint32_t>(sizeof(crskit_operation_info) - 1), static_cast<std::uint32_t>(sizeof(crskit_operation_info) - 8), std::uint32_t{ 0 } })
	{
		operations[0].struct_size = structSize;
		EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_list_operations(ed50.get(), etrs89.get(), operations, 2, &totalOperationCount)) << structSize;
	}
}

TEST(CApiStructSize, ProjectionParametersIsAnInputStructure)
{
	auto const geographic = CreateFromEpsg(4258);
	ASSERT_NE(nullptr, geographic);

	// CRS creation succeeds with struct_size = sizeof(crskit_projection_parameters) + kGuardSize and leaves the guard bytes
	// unchanged.
	crskit_projection_parameters reference{};
	reference.method_epsg_code = CRSKIT_METHOD_TRANSVERSE_MERCATOR;
	reference.central_meridian = -3.0;
	reference.scale_factor = 0.9996;
	reference.false_easting = 500000.0;

	GuardedStructure<crskit_projection_parameters> extendedProjectionParameters{ sizeof(crskit_projection_parameters) + kGuardSize };
	auto* parameters = extendedProjectionParameters.Get();
	reference.struct_size = parameters->struct_size;
	std::memcpy(parameters, &reference, sizeof(reference));

	crskit_crs* handle{};
	ASSERT_EQ(CRSKIT_OK, crskit_crs_create_projected("Bigger structure", geographic.get(), parameters, &handle)) << LastErrorMessage();
	Crs const crs{ handle };
	EXPECT_TRUE(extendedProjectionParameters.GuardIsIntact());
	EXPECT_EQ(sizeof(crskit_projection_parameters) + kGuardSize, parameters->struct_size);

	for (auto const structSize : { static_cast<std::uint32_t>(sizeof(crskit_projection_parameters) - 1), std::uint32_t{ 0 } })
	{
		reference.struct_size = structSize;
		crskit_crs* rejected{ reinterpret_cast<crskit_crs*>(&reference) };
		EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_crs_create_projected("Smaller structure", geographic.get(), &reference, &rejected)) << structSize;
		EXPECT_EQ(nullptr, rejected);
	}
}

TEST(CApiStructSize, Ntv2LimitsIsAnInputStructure)
{
	auto const bytes = BuildGrid({});

	GuardedStructure<crskit_ntv2_limits> extendedNtv2Limits{ sizeof(crskit_ntv2_limits) + kGuardSize };
	extendedNtv2Limits.Get()->maximum_subgrid_count = 4;
	extendedNtv2Limits.Get()->maximum_node_count = 1000;
	crskit_ntv2_grid* handle{};
	ASSERT_EQ(CRSKIT_OK, crskit_ntv2_grid_load(bytes.data(), bytes.size(), "synthetic.gsb", extendedNtv2Limits.Get(), &handle)) << LastErrorMessage();
	Grid const grid{ handle };
	EXPECT_TRUE(extendedNtv2Limits.GuardIsIntact());

	crskit_ntv2_limits limitsWithUndersizedStructSize{};
	limitsWithUndersizedStructSize.struct_size = sizeof(crskit_ntv2_limits) - 1;
	limitsWithUndersizedStructSize.maximum_subgrid_count = 4;
	limitsWithUndersizedStructSize.maximum_node_count = 1000;
	crskit_ntv2_grid* rejected{};
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_ntv2_grid_load(bytes.data(), bytes.size(), "synthetic.gsb", &limitsWithUndersizedStructSize, &rejected));
	EXPECT_EQ(nullptr, rejected);
}

TEST(CApiStructSize, TransformationOptionsIsAnInputStructure)
{
	auto const geocentric = CreateFromEpsg(4936);
	auto const geographic = CreateFromEpsg(4258);

	GuardedStructure<crskit_transformation_options> extendedOptions{ sizeof(crskit_transformation_options) + kGuardSize };
	extendedOptions.Get()->trim_output_to_target_dimension = 1;
	crskit_transformation* handle{};
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_create_with_options(geocentric.get(), geographic.get(), extendedOptions.Get(), &handle)) << LastErrorMessage();
	Transformation const transformation{ handle };
	EXPECT_TRUE(extendedOptions.GuardIsIntact());
	EXPECT_EQ(2, TransformationInfo(transformation.get()).target_dimension);

	crskit_transformation_options undersizedOptions{};
	undersizedOptions.struct_size = sizeof(crskit_transformation_options) - 1;
	crskit_transformation* rejected{ reinterpret_cast<crskit_transformation*>(&undersizedOptions) };
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_transformation_create_with_options(geocentric.get(), geographic.get(), &undersizedOptions, &rejected));
	EXPECT_EQ(nullptr, rejected);
}
