#include "CApiInternal.h"

#include <cstdlib>
#include <filesystem>
#include <format>
#include <new>

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  define NOMINMAX
#  include <windows.h>
#endif

using namespace CrsKit;

namespace
{
	thread_local std::string tLastErrorMessage;

	// Value of DIGI21_EPSG_SQLITE in UTF-8; empty when the variable is not set.
	auto ReadEpsgDatabaseEnvironmentVariable() -> std::string
	{
#ifdef _WIN32
		// The process environment, not the copy of the static C runtime of this DLL, which does not see later changes.
		auto const length = GetEnvironmentVariableW(L"DIGI21_EPSG_SQLITE", nullptr, 0);
		if (0 == length)
			return {};
		std::wstring value(length, L'\0');
		auto const written = GetEnvironmentVariableW(L"DIGI21_EPSG_SQLITE", value.data(), length);
		if (0 == written || written >= length)
			return {};
		value.resize(written);
		return ConvertPathToUtf8String(std::filesystem::path{ value });
#else
		auto const* value = std::getenv("DIGI21_EPSG_SQLITE");
		return nullptr == value ? std::string{} : std::string{ value };
#endif
	}
}

namespace CrsKitC
{
	auto GetLibraryState() -> LibraryState&
	{
		static LibraryState state;
		return state;
	}

	auto RequireInitialized(LibraryState const& state) -> void
	{
		if (!state.initialized)
			throw ApiError{ CRSKIT_E_NOT_INITIALIZED, "crskit is not initialised: call crskit_initialize first." };
	}

	auto StatusOfCurrentException(std::string& message) noexcept -> crskit_status
	{
		auto const assign = [&message](char const* text) noexcept
		{
			try
			{
				message = text;
			}
			catch (...)
			{
				message.clear();
			}
		};

		try
		{
			throw;
		}
		catch (ApiError const& e) { assign(e.what()); return e.GetStatus(); }
		catch (GridFileNotFoundException const& e) { assign(e.what()); return CRSKIT_E_GRID_FILE_NOT_FOUND; }
		catch (AuthorityCodeNotFoundException const& e) { assign(e.what()); return CRSKIT_E_AUTHORITY_CODE_NOT_FOUND; }
		catch (WktParseException const& e) { assign(e.what()); return CRSKIT_E_WKT_PARSE; }
		catch (MultipleTransformationsFoundException const& e) { assign(e.what()); return CRSKIT_E_MULTIPLE_TRANSFORMATIONS; }
		catch (TransformationNotFoundException const& e) { assign(e.what()); return CRSKIT_E_TRANSFORMATION_NOT_FOUND; }
		catch (DimensionMismatchException const& e) { assign(e.what()); return CRSKIT_E_DIMENSION_MISMATCH; }
		catch (CoordinateOutsideDomainException const& e) { assign(e.what()); return CRSKIT_E_COORDINATE_OUTSIDE_DOMAIN; }
		catch (UnsupportedFormatException const& e) { assign(e.what()); return CRSKIT_E_UNSUPPORTED_FORMAT; }
		catch (LimitExceededException const& e) { assign(e.what()); return CRSKIT_E_LIMIT_EXCEEDED; }
		catch (OperationNotSupportedException const& e) { assign(e.what()); return CRSKIT_E_NOT_SUPPORTED; }
		catch (OpenGisException const& e) { assign(e.what()); return CRSKIT_E_INTERNAL; }
		catch (std::bad_alloc const&) { assign("out of memory."); return CRSKIT_E_OUT_OF_MEMORY; }
		catch (std::exception const& e) { assign(e.what()); return CRSKIT_E_INTERNAL; }
		catch (...) { assign("unknown exception."); return CRSKIT_E_INTERNAL; }
	}

	auto SetLastError(crskit_status status, std::string_view message) noexcept -> crskit_status
	{
		try
		{
			tLastErrorMessage = message;
		}
		catch (...)
		{
			tLastErrorMessage.clear();
		}
		return status;
	}

	auto SetLastErrorFromCurrentException() noexcept -> crskit_status
	{
		std::string message;
		auto const status = StatusOfCurrentException(message);
		return SetLastError(status, message);
	}

	auto WriteString(std::string_view text, char* buffer, std::size_t bufferSize, std::size_t* requiredSize) -> crskit_status
	{
		RequireNotNull(requiredSize, "required_size");
		if (nullptr == buffer && 0 != bufferSize)
			ThrowInvalidArgument("buffer is NULL and buffer_size is not 0.");

		*requiredSize = text.size() + 1;
		if (bufferSize < *requiredSize)
			throw ApiError{ CRSKIT_E_BUFFER_TOO_SMALL, std::format("The buffer has {} bytes; {} are needed.", bufferSize, *requiredSize) };

		std::memcpy(buffer, text.data(), text.size());
		buffer[text.size()] = '\0';
		return CRSKIT_OK;
	}

	auto IsValidUtf8(std::string_view text) noexcept -> bool
	{
		auto const* bytes = reinterpret_cast<unsigned char const*>(text.data());
		auto const size = text.size();
		for (std::size_t textByteIndex = 0; textByteIndex < size;)
		{
			auto const lead = bytes[textByteIndex];
			std::size_t length{};
			std::uint32_t codePoint{};
			if (lead < 0x80)
			{
				++textByteIndex;
				continue;
			}
			if (lead >= 0xC2 && lead <= 0xDF)
			{
				length = 2;
				codePoint = lead & 0x1Fu;
			}
			else if (lead >= 0xE0 && lead <= 0xEF)
			{
				length = 3;
				codePoint = lead & 0x0Fu;
			}
			else if (lead >= 0xF0 && lead <= 0xF4)
			{
				length = 4;
				codePoint = lead & 0x07u;
			}
			else
				return false;

			if (textByteIndex + length > size)
				return false;
			for (std::size_t sequenceByteIndex = 1; sequenceByteIndex < length; ++sequenceByteIndex)
			{
				if (0x80 != (bytes[textByteIndex + sequenceByteIndex] & 0xC0))
					return false;
				codePoint = (codePoint << 6) | (bytes[textByteIndex + sequenceByteIndex] & 0x3Fu);
			}
			if ((3 == length && codePoint < 0x800) || (4 == length && codePoint < 0x10000) || codePoint > 0x10FFFF || (codePoint >= 0xD800 && codePoint <= 0xDFFF))
				return false;
			textByteIndex += length;
		}
		return true;
	}

	auto RequireName(char const* name, char const* parameterName, bool allowDoubleQuote) -> void
	{
		RequireNotNull(name, parameterName);
		std::string_view const text{ name };
		if (!IsValidUtf8(text))
			ThrowInvalidArgument(std::string{ parameterName } + " is not valid UTF-8.");
		if (!allowDoubleQuote && std::string_view::npos != text.find('"'))
			ThrowInvalidArgument(std::string{ parameterName } + " contains a double quote; this library does not accept double quotes in CRS names.");
	}

	auto RequireBatch(std::size_t pointCount, std::size_t valuesPerPoint, void const* input, void const* output) -> void
	{
		if (0 == pointCount)
			return;
		if (pointCount > (std::numeric_limits<std::size_t>::max)() / (valuesPerPoint * sizeof(double)))
			ThrowInvalidArgument(std::format("point_count {} is too large.", pointCount));
		RequireNotNull(input, "the input array");
		RequireNotNull(output, "the output array");
	}

	auto BatchStatus::SetSucceeded(std::size_t pointIndex) noexcept -> void
	{
		if (nullptr != _pointStatus)
			_pointStatus[pointIndex] = CRSKIT_OK;
	}

	auto BatchStatus::SetFailedFromCurrentException(std::size_t pointIndex) noexcept -> void
	{
		std::string message;
		auto const status = StatusOfCurrentException(message);
		if (nullptr != _pointStatus)
			_pointStatus[pointIndex] = status;
		if (0 == _failedPointCount++)
		{
			try
			{
				_firstFailureMessage = std::format("Point {} failed with status {}: {}", pointIndex, status, message);
			}
			catch (...)
			{
				_firstFailureMessage.clear();
			}
		}
	}

	auto BatchStatus::GetStatusAndSetLastErrorIfFailed() noexcept -> crskit_status
	{
		if (0 == _failedPointCount)
			return CRSKIT_OK;

		std::string message;
		try
		{
			message = std::format("{} point(s) failed. {}", _failedPointCount, _firstFailureMessage);
		}
		catch (...)
		{
		}
		return SetLastError(CRSKIT_SOME_POINTS_FAILED, message);
	}

	auto EpsgCodeOf(CoordinateSystems::IInfo const& object) -> int
	{
		auto const code = object.GetAuthorityCode();
		return code > 0 && 0 == compareNoCase(object.GetAuthority().c_str(), "EPSG") ? code : 0;
	}
}

using namespace CrsKitC;

extern "C"
{
	CRSKIT_C_API uint32_t crskit_abi_version(void) noexcept
	{
		return (static_cast<uint32_t>(CRSKIT_C_ABI_VERSION_MAJOR) << 16) | static_cast<uint32_t>(CRSKIT_C_ABI_VERSION_MINOR);
	}

	CRSKIT_C_API crskit_status crskit_get_library_version(char* buffer, size_t buffer_size, size_t* required_size) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&] { return WriteString(CRSKIT_C_LIBRARY_VERSION, buffer, buffer_size, required_size); });
	}

	CRSKIT_C_API crskit_status crskit_initialize(const char* epsg_database_path, const char* grid_directory_path) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state) -> crskit_status
		{
			if (state.initialized)
				throw ApiError{ CRSKIT_E_ALREADY_INITIALIZED, "crskit_initialize has already been called successfully." };

			auto databasePath = ReadEpsgDatabaseEnvironmentVariable();
			if (databasePath.empty())
			{
				if (nullptr == epsg_database_path || '\0' == *epsg_database_path)
					ThrowInvalidArgument("epsg_database_path is NULL or empty and DIGI21_EPSG_SQLITE is not set.");
				databasePath = epsg_database_path;
			}

			auto const databaseFilePath = CreatePathFromUtf8(databasePath);
			std::error_code error;
			if (!std::filesystem::is_regular_file(databaseFilePath, error))
				ThrowInvalidArgument(std::format("The EPSG database '{}' does not exist or is not a file.", databasePath));

			auto gridDirectoryPath = nullptr == grid_directory_path ? databaseFilePath.parent_path() : CreatePathFromUtf8(grid_directory_path);
			auto gridDirectory = ConvertPathToUtf8String(gridDirectoryPath / "");

			auto provider = std::make_shared<Epsg::SQliteProvider>(databasePath);
			try
			{
				(void)provider->GetEpsgVersion();
			}
			catch (std::exception const& e)
			{
				ThrowInvalidArgument(std::format("'{}' is not an EPSG SQLite database: {}", databasePath, e.what()));
			}

			if (!Initialize(provider))
				throw ApiError{ CRSKIT_E_INTERNAL, std::format("crskit could not be initialised with the EPSG database '{}'.", databasePath) };

			GetDefaultContext()->dataDirectory = std::move(gridDirectory);
			state.provider = std::move(provider);
			state.initialized = true;
			return CRSKIT_OK;
		});
	}

	CRSKIT_C_API crskit_status crskit_get_epsg_version(char* buffer, size_t buffer_size, size_t* required_size) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			RequireInitialized(state);
			return WriteString(state.provider->GetEpsgVersion(), buffer, buffer_size, required_size);
		});
	}

	CRSKIT_C_API crskit_status crskit_get_last_error_message(char* buffer, size_t buffer_size, size_t* required_size) noexcept
	{
		if (nullptr == required_size || (nullptr == buffer && 0 != buffer_size))
			return CRSKIT_E_INVALID_ARGUMENT;

		*required_size = tLastErrorMessage.size() + 1;
		if (buffer_size < *required_size)
			return CRSKIT_E_BUFFER_TOO_SMALL;

		std::memcpy(buffer, tLastErrorMessage.data(), tLastErrorMessage.size());
		buffer[tLastErrorMessage.size()] = '\0';
		return CRSKIT_OK;
	}
}
