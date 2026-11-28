#include "CApiInternal.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <span>
#include <vector>

using namespace CrsKit;
using namespace CrsKit::CoordinateTransformations::Algorithms;
using namespace CrsKitC;

namespace
{
	// Copies an 8-byte header field without its trailing blanks and NULs, NUL-terminated.
	auto CopyHeaderText(char const (&field)[8], char (&text)[9]) -> void
	{
		std::size_t length = 8;
		while (length > 0 && (' ' == field[length - 1] || '\0' == field[length - 1]))
			--length;
		std::memcpy(text, field, length);
		text[length] = '\0';
	}

	// Reads the overview header and the subgrid headers of bytes, which Ntv2Grid has already validated.
	auto ReadGridInformation(std::span<std::byte const> bytes) -> crskit_ntv2_grid_info
	{
		GridHeader header{};
		std::memcpy(&header, bytes.data(), sizeof(header));

		crskit_ntv2_grid_info info{};
		info.struct_size = sizeof(crskit_ntv2_grid_info);
		info.subgrid_count = header.NUM_FILE;
		CopyHeaderText(header.SYSTEM_F, info.system_from);
		CopyHeaderText(header.SYSTEM_T, info.system_to);

		// Header values are in seconds; longitudes are positive west.
		auto south = HUGE_VAL, north = -HUGE_VAL, positiveWestMinimum = HUGE_VAL, positiveWestMaximum = -HUGE_VAL;
		auto offset = sizeof(GridHeader);
		for (auto subgridIndex = 0; subgridIndex < header.NUM_FILE; ++subgridIndex)
		{
			SubGridHeader subgrid{};
			std::memcpy(&subgrid, bytes.data() + offset, sizeof(subgrid));
			offset += sizeof(SubGridHeader) + static_cast<std::size_t>(subgrid.GSCOUNT) * sizeof(Node);
			south = std::min(south, subgrid.S_LAT);
			north = std::max(north, subgrid.N_LAT);
			positiveWestMinimum = std::min(positiveWestMinimum, subgrid.E_LONG);
			positiveWestMaximum = std::max(positiveWestMaximum, subgrid.W_LONG);
		}

		info.south_latitude = south / 3600.0;
		info.north_latitude = north / 3600.0;
		info.west_longitude = -positiveWestMaximum / 3600.0;
		info.east_longitude = -positiveWestMinimum / 3600.0;
		return info;
	}

	auto RequireGrid(crskit_ntv2_grid const* grid) -> crskit_ntv2_grid const&
	{
		RequireNotNull(grid, "grid");
		return *grid;
	}
}

extern "C"
{
	CRSKIT_C_API crskit_status crskit_ntv2_grid_load(const uint8_t* bytes, size_t size, const char* name,
		const crskit_ntv2_limits* limits, crskit_ntv2_grid** grid) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState&)
		{
			RequireNotNull(grid, "grid");
			*grid = nullptr;
			if (0 != size)
				RequireNotNull(bytes, "bytes");
			RequireNotNull(name, "name");

			Ntv2Limits gridLimits{};
			if (nullptr != limits)
			{
				RequireStructSize(limits, "limits");
				if (limits->maximum_subgrid_count < 0 || limits->maximum_node_count < 0)
					ThrowInvalidArgument("The limits must not be negative.");
				gridLimits.maximumSubgridCount = limits->maximum_subgrid_count;
				gridLimits.maximumNodeCount = limits->maximum_node_count;
			}

			std::span<std::byte const> const data{ reinterpret_cast<std::byte const*>(bytes), size };
			auto handle = std::make_unique<crskit_ntv2_grid>();
			handle->grid = std::make_unique<Ntv2Grid const>(data, name, gridLimits);
			handle->info = ReadGridInformation(data);
			*grid = handle.release();
			return CRSKIT_OK;
		});
	}

	CRSKIT_C_API crskit_status crskit_ntv2_grid_get_info(const crskit_ntv2_grid* grid, crskit_ntv2_grid_info* info) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&]
		{
			auto const& handle = RequireGrid(grid);
			RequireStructSize(info, "info");
			auto const structSize = info->struct_size;
			*info = handle.info;
			info->struct_size = structSize;
			return CRSKIT_OK;
		});
	}

	CRSKIT_C_API crskit_status crskit_ntv2_grid_apply(const crskit_ntv2_grid* grid, int32_t inverse, const double* latitude_longitude_in,
		double* latitude_longitude_out, size_t point_count, int32_t* point_status) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&]
		{
			auto const& handle = RequireGrid(grid);
			RequireBatch(point_count, 2, latitude_longitude_in, latitude_longitude_out);
			auto const& ntv2 = *handle.grid;
			std::vector<double> point(2);
			return RunBatch(point_count, point_status,
				[&](std::size_t pointIndex)
				{
					auto const latitude = latitude_longitude_in[2 * pointIndex];
					auto const longitude = latitude_longitude_in[2 * pointIndex + 1];
					if (!std::isfinite(latitude) || !std::isfinite(longitude))
						throw CoordinateOutsideDomainException{ "The point has a non-finite coordinate." };
					point[0] = longitude;
					point[1] = latitude;
					auto const result = 0 == inverse ? ntv2.Direct(point) : ntv2.Inverse(point);
					if (!std::isfinite(result[0]) || !std::isfinite(result[1]))
						throw CoordinateOutsideDomainException{ "The NTv2 transformation produced a non-finite output coordinate." };
					latitude_longitude_out[2 * pointIndex] = result[1];
					latitude_longitude_out[2 * pointIndex + 1] = result[0];
				},
				[&](std::size_t pointIndex)
				{
					latitude_longitude_out[2 * pointIndex] = kNaN;
					latitude_longitude_out[2 * pointIndex + 1] = kNaN;
				});
		});
	}

	CRSKIT_C_API void crskit_ntv2_grid_release(crskit_ntv2_grid* grid) noexcept
	{
		if (nullptr == grid)
			return;
		(void)InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState&)
		{
			delete grid;
			return CRSKIT_OK;
		});
	}
}
