#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>

#include "crskit_c.h"

#include "CrsKit.h"
#include "SqliteProvider.h"
#include "CoordinateTransformations/Algorithms/MapProjectionBase.h"
#include "CoordinateTransformations/Algorithms/Ntv2.h"

struct crskit_crs
{
	std::shared_ptr<CrsKit::CoordinateSystems::CoordinateSystem> crs;
	// Map projection of the projected CRS; null when the CRS is not projected or its projection cannot be created as a
	// MapProjectionBase.
	std::shared_ptr<CrsKit::CoordinateTransformations::Algorithms::MapProjections::MapProjectionBase const> projection;
	// True when Geo2Proj returns (easting, northing).
	bool projectionReturnsEastingNorthing{};
	// Longitude of the prime meridian of the base geographic CRS east of Greenwich, in degrees.
	double primeMeridianLongitudeDegrees{};
	// Converts (longitude, latitude, ellipsoidal height) to geocentric coordinates using the horizontal datum's ellipsoid;
	// null when the CRS has no ellipsoid.
	std::shared_ptr<CrsKit::CoordinateTransformations::IMathTransform const> geodeticToGeocentric;
	std::shared_ptr<CrsKit::CoordinateTransformations::IMathTransform const> geocentricToGeodetic;
	crskit_crs_info info{};
};

struct crskit_transformation
{
	std::shared_ptr<CrsKit::CoordinateSystems::CoordinateSystem> source;
	std::shared_ptr<CrsKit::CoordinateSystems::CoordinateSystem> target;
	// Keeps alive the objects that the CoordinateTransformation of the factory owns.
	std::shared_ptr<CrsKit::CoordinateTransformations::ICoordinateTransformation> coordinateTransformation;
	std::shared_ptr<CrsKit::CoordinateTransformations::IMathTransform> mathTransform;
	// Inverse of mathTransform computed when the handle is created; null when GetInverse failed.
	std::shared_ptr<CrsKit::CoordinateTransformations::IMathTransform> inverseMathTransform;
	crskit_status inverseStatus{ CRSKIT_OK };
	std::string inverseErrorMessage;
	crskit_transformation_info info{};
};

struct crskit_ntv2_grid
{
	std::unique_ptr<CrsKit::CoordinateTransformations::Algorithms::Ntv2Grid const> grid;
	crskit_ntv2_grid_info info{};
};

namespace CrsKitC
{
	// Error with a status chosen by the C API (invalid arguments, state errors).
	class ApiError final : public std::exception
	{
		crskit_status _status;
		std::string _message;

	public:
		ApiError(crskit_status status, std::string message)
			: _status{ status }
			, _message{ std::move(message) }
		{
		}

		[[nodiscard]] auto GetStatus() const noexcept -> crskit_status { return _status; }
		[[nodiscard]] auto what() const noexcept -> char const* override { return _message.c_str(); }
	};

	[[noreturn]] inline auto ThrowInvalidArgument(std::string message) -> void
	{
		throw ApiError{ CRSKIT_E_INVALID_ARGUMENT, std::move(message) };
	}

	// Library state shared by every exported function.
	struct LibraryState
	{
		// Serialises handle creation, non-NULL handle release, WKT generation, CRS equivalence checks, initialisation and
		// EPSG database queries.
		std::mutex mutex;
		bool initialized{};
		std::shared_ptr<CrsKit::Epsg::SQliteProvider> provider;
		// supports_point_scale_factor_and_convergence of crskit_catalog_list by projection method code, filled on the first use of each method.
		std::unordered_map<int, bool> pointScaleFactorAndConvergenceSupportByMethodCode;
	};

	[[nodiscard]] auto GetLibraryState() -> LibraryState&;

	// Throws ApiError CRSKIT_E_NOT_INITIALIZED before a successful crskit_initialize. The caller holds the mutex.
	auto RequireInitialized(LibraryState const& state) -> void;

	// Maps the handled exception to a C API status and writes the exception message to message.
	[[nodiscard]] auto StatusOfCurrentException(std::string& message) noexcept -> crskit_status;

	// Stores message as the last error of the calling thread and returns status.
	auto SetLastError(crskit_status status, std::string_view message) noexcept -> crskit_status;

	// Maps the exception being handled to a status and stores its message as the last error.
	[[nodiscard]] auto SetLastErrorFromCurrentException() noexcept -> crskit_status;

	// Runs body, which returns a status, and converts any exception into a status and the last error message of the calling
	// thread.
	template <typename Body>
	[[nodiscard]] auto InvokeAndConvertExceptionsToStatus(Body&& body) noexcept -> crskit_status
	{
		try
		{
			return body();
		}
		catch (...)
		{
			return SetLastErrorFromCurrentException();
		}
	}

	// Runs body under the library mutex and converts any exception into a status and the last error message.
	template <typename Body>
	[[nodiscard]] auto InvokeUnderLibraryMutexAndConvertExceptionsToStatus(Body&& body) noexcept -> crskit_status
	{
		return InvokeAndConvertExceptionsToStatus([&]() -> crskit_status
		{
			auto& state = GetLibraryState();
			std::lock_guard const lock{ state.mutex };
			return body(state);
		});
	}

	// Copies text and its terminating NUL to buffer when bufferSize >= text.size() + 1; writes text.size() + 1 to
	// *requiredSize.
	[[nodiscard]] auto WriteString(std::string_view text, char* buffer, std::size_t bufferSize, std::size_t* requiredSize) -> crskit_status;

	template <typename T>
	auto RequireNotNull(T const* pointer, char const* name) -> void
	{
		if (nullptr == pointer)
			ThrowInvalidArgument(std::string{ name } + " is NULL.");
	}

	// Checks that a caller-supplied structure has struct_size >= sizeof(T), the size of T in ABI 1.0.
	template <typename T>
	auto RequireStructSize(T const* structure, char const* name) -> void
	{
		RequireNotNull(structure, name);
		if (structure->struct_size < sizeof(T))
			ThrowInvalidArgument(std::string{ name } + "->struct_size is " + std::to_string(structure->struct_size) + ", less than " + std::to_string(sizeof(T)) + ".");
	}

	// Input structure: validates struct_size and returns a copy of the first min(struct_size, sizeof(T)) bytes; the fields
	// beyond struct_size, which a later version of T may add, keep their value-initialised default.
	template <typename T>
	[[nodiscard]] auto ReadInputStructure(T const* structure, char const* name) -> T
	{
		static_assert(std::is_trivially_copyable_v<T>);
		RequireStructSize(structure, name);
		T copy{};
		std::memcpy(&copy, structure, std::min<std::size_t>(structure->struct_size, sizeof(T)));
		return copy;
	}

	// Writes value to destination, which has availableBytes bytes: the first min(availableBytes, sizeof(T)) bytes of value,
	// with struct_size set to that number. Does not write beyond availableBytes.
	template <typename T>
	auto WriteOutputStructureBytes(void* destination, std::size_t availableBytes, T value) -> void
	{
		static_assert(std::is_trivially_copyable_v<T>);
		auto const writtenByteCount = std::min(availableBytes, sizeof(T));
		value.struct_size = static_cast<std::uint32_t>(writtenByteCount);
		std::memcpy(destination, &value, writtenByteCount);
	}

	// Output structure whose struct_size the caller set: validates it and writes value as WriteOutputStructureBytes does.
	template <typename T>
	auto WriteOutputStructure(T* structure, T const& value, char const* name) -> void
	{
		RequireStructSize(structure, name);
		WriteOutputStructureBytes(structure, structure->struct_size, value);
	}

	// Checks that text is valid UTF-8: no overlong forms, no surrogates, no code point above U+10FFFF.
	[[nodiscard]] auto IsValidUtf8(std::string_view text) noexcept -> bool;

	// Checks that name is not NULL and is valid UTF-8, and, when allowDoubleQuote is false, has no '"'.
	auto RequireName(char const* name, char const* parameterName, bool allowDoubleQuote) -> void;

	// Checks the arrays of a batch: valuesPerPoint * pointCount does not overflow and the pointers are not NULL when pointCount > 0.
	auto RequireBatch(std::size_t pointCount, std::size_t valuesPerPoint, void const* input, void const* output) -> void;

	// Collects the status of each point of a batch and the message of the first point that fails.
	class BatchStatus
	{
		std::int32_t* _pointStatus;
		std::size_t _failedPointCount{};
		std::string _firstFailureMessage;

	public:
		explicit BatchStatus(std::int32_t* pointStatus) noexcept : _pointStatus{ pointStatus } {}

		auto SetSucceeded(std::size_t pointIndex) noexcept -> void;
		// Records the exception being handled as the failure of the point.
		auto SetFailedFromCurrentException(std::size_t pointIndex) noexcept -> void;
		// CRSKIT_OK, or CRSKIT_SOME_POINTS_FAILED with the last error naming the first point that failed.
		[[nodiscard]] auto GetStatusAndSetLastErrorIfFailed() noexcept -> crskit_status;
	};

	// Runs computePoint(i) for every point; when it throws, fillWithNaN(i) writes NaN to the outputs of the point.
	template <typename ComputePoint, typename FillWithNaN>
	[[nodiscard]] auto RunBatch(std::size_t pointCount, std::int32_t* pointStatus, ComputePoint&& computePoint, FillWithNaN&& fillWithNaN) noexcept -> crskit_status
	{
		BatchStatus status{ pointStatus };
		for (std::size_t pointIndex = 0; pointIndex < pointCount; ++pointIndex)
		{
			try
			{
				computePoint(pointIndex);
				status.SetSucceeded(pointIndex);
			}
			catch (...)
			{
				fillWithNaN(pointIndex);
				status.SetFailedFromCurrentException(pointIndex);
			}
		}
		return status.GetStatusAndSetLastErrorIfFailed();
	}

	inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

	// EPSG code of an object whose authority is EPSG; 0 otherwise.
	[[nodiscard]] auto EpsgCodeOf(CrsKit::CoordinateSystems::IInfo const& object) -> int;

	// Builds the handle of a CRS: caches the projection, the geocentric conversions and the information.
	[[nodiscard]] auto CreateCrsHandle(LibraryState& state, std::shared_ptr<CrsKit::CoordinateSystems::CoordinateSystem> crs) -> std::unique_ptr<crskit_crs>;
}
