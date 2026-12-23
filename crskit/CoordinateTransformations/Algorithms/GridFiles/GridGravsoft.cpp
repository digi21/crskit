#include "pch.h"
#include "GridGravsoft.h"
#include "../ParseDoubleInCLocale.h"
#include "../../../CrsContext.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

using namespace CrsKit::Math;
using namespace std;

namespace CrsKit::CoordinateTransformations::Algorithms::GravityRelatedHeightEGM2008GridFiles
{
	namespace
	{
		constexpr std::size_t MaximumHeaderBytes{ 4096 };
		constexpr double MinimumNoDataHeightMagnitudeMetres{ 9999.0 };
		constexpr float NaNf = std::numeric_limits<float>::quiet_NaN();

		// Extracts the next whitespace-separated token of `text` from `position`, and leaves `position` after
		// it. False if no token remains.
		auto readNextToken(std::string_view text, std::size_t& position, std::string_view& token) -> bool
		{
			constexpr std::string_view whitespace{ " \t\r\n\f\v" };

			auto const start = text.find_first_not_of(whitespace, position);
			if (start == std::string_view::npos)
				return false;
			position = std::min(text.find_first_of(whitespace, start), text.size());
			token = text.substr(start, position - start);
			return true;
		}

		// Parses the next token as a finite number. `buffer` holds the null-terminated copy of the token.
		auto readNextFiniteNumber(std::string_view text, std::size_t& position, std::string& buffer, double& value) -> bool
		{
			std::string_view token;
			if (!readNextToken(text, position, token))
				return false;
			buffer.assign(token);
			return ParseDoubleInCLocale(buffer, value) && std::isfinite(value);
		}

		struct GravsoftHeader
		{
			double southLatitude;
			double northLatitude;
			double westLongitude;
			double eastLongitude;
			int rowCount;
			int columnCount;
		};

		// Number of nodes of an axis of `range` degrees with the header step `step`, or std::nullopt if the
		// range is not a whole number of steps (within a quarter of a step) or has no cell.
		auto axisNodeCount(double range, double step) -> std::optional<int>
		{
			constexpr double maximumCellCount{ 1e9 };

			auto const cellCount = range / step;
			if (!(cellCount < maximumCellCount))
				return std::nullopt;
			auto const wholeCellCount = std::round(cellCount);
			if (wholeCellCount < 1.0 || std::fabs(cellCount - wholeCellCount) > 0.25)
				return std::nullopt;
			return static_cast<int>(wholeCellCount) + 1;
		}

		// Reads the header from `text` and leaves `position` after its last number.
		auto readHeader(std::string_view text, std::size_t& position) -> std::optional<GravsoftHeader>
		{
			std::array<double, 6> values{};
			std::string buffer;
			for (auto& value : values)
				if (!readNextFiniteNumber(text, position, buffer, value))
					return std::nullopt;

			auto const [south, north, west, east, latitudeStep, longitudeStep] = values;
			if (!(south >= -90.0 && south < north && north <= 90.0))
				return std::nullopt;
			if (!(west >= -360.0 && west < east && east <= 360.0 && east - west <= 360.0))
				return std::nullopt;
			if (!(latitudeStep > 0.0 && longitudeStep > 0.0))
				return std::nullopt;

			auto const rowCount = axisNodeCount(north - south, latitudeStep);
			auto const columnCount = axisNodeCount(east - west, longitudeStep);
			if (!rowCount || !columnCount)
				return std::nullopt;

			return GravsoftHeader{ south, north, west, east, *rowCount, *columnCount };
		}
	}

	GridGravsoft::GridGravsoft(const char* gridFileName)
	{
		_filePath = GetDefaultContext()->dataDirectory + gridFileName;
		if (!std::filesystem::exists(CreatePathFromUtf8(_filePath)))
			throw CrsKit::GridFileNotFoundException{ gridFileName, _filePath };
		if (!Load(_filePath.c_str()))
			throw UnsupportedFormatException(std::format("Unsupported or malformed GRAVSOFT geoid grid: {}", gridFileName));
	}

	auto GridGravsoft::Load(const char* gridFilePath) -> bool
	{
		std::ifstream is{ CreatePathFromUtf8(gridFilePath), std::ios::binary | std::ios::ate };
		if (!is.is_open())
			return false;
		auto const size = static_cast<std::streamoff>(is.tellg());
		if (size < 0)
			return false;
		std::string text(static_cast<std::size_t>(size), '\0');
		is.seekg(0);
		is.read(text.data(), static_cast<std::streamsize>(size));
		if (!is)
			return false;

		std::size_t position{};
		auto const header = readHeader(text, position);
		if (!header)
			return false;
		// Each height takes at least one character, and a separator between two heights: a header that declares
		// more nodes than the file can hold is rejected before the grid is allocated.
		if (static_cast<std::uintmax_t>(header->rowCount) * static_cast<std::uintmax_t>(header->columnCount) > text.size() / 2 + 1)
			return false;

		_horizontalCellCount = header->columnCount;
		_verticalCellCount = header->rowCount;
		_cellSize = {
			(header->eastLongitude - header->westLongitude) / (header->columnCount - 1),
			(header->northLatitude - header->southLatitude) / (header->rowCount - 1) };
		_origin = { header->westLongitude, header->northLatitude };   // NW corner; row 0 = north
		_westLongitude = header->westLongitude;
		_eastLongitude = header->eastLongitude;
		CreateCorrectionsArray();

		std::string buffer;
		for (int row = 0; row < header->rowCount; ++row)
			for (int column = 0; column < header->columnCount; ++column)
			{
				double height{};
				if (!readNextFiniteNumber(text, position, buffer, height))
					return false;
				correction(row, column) = std::fabs(height) >= MinimumNoDataHeightMagnitudeMetres ? NaNf : static_cast<float>(height);
			}

		// The file holds exactly rows * columns heights.
		std::string_view extraToken;
		return !readNextToken(text, position, extraToken);
	}

	auto GridGravsoft::ComputeUndulation(Point2D<double> const& geoSexa) -> float
	{
		auto const longitudeToleranceDegrees = CellFractionTolerance * _cellSize.x;
		auto const isWithinLongitudeLimits = [&](double longitude)
		{
			return longitude >= _westLongitude - longitudeToleranceDegrees && longitude <= _eastLongitude + longitudeToleranceDegrees;
		};
		auto longitude = geoSexa.x;
		if (!isWithinLongitudeLimits(longitude))
			for (auto const turn : { 360.0, -360.0 })
				if (isWithinLongitudeLimits(geoSexa.x + turn))
					longitude = geoSexa.x + turn;

		try
		{
			return ComputeBilinearCorrections({ longitude, geoSexa.y });
		}
		catch (CrsKit::OpenGisException const&)
		{
			throw CoordinateOutsideDomainException(std::format(
				"The geoid model file has no undulation for Longitude={:f}, Latitude={:f}: \"{}\".",
				geoSexa.x,
				geoSexa.y,
				GetFilePath()));
		}
	}

	auto GridGravsoft::looksLikeGravsoft(std::filesystem::path const& gridFilePath) -> bool
	{
		std::error_code ec;
		auto const size = std::filesystem::file_size(gridFilePath, ec);
		if (ec)
			return false;

		std::ifstream is{ gridFilePath, std::ios::binary };
		if (!is.is_open())
			return false;

		std::string start(static_cast<std::size_t>(std::min<std::uintmax_t>(size, MaximumHeaderBytes)), '\0');
		is.read(start.data(), static_cast<std::streamsize>(start.size()));
		start.resize(static_cast<std::size_t>(is.gcount()));

		std::size_t position{};
		if (!readHeader(start, position))
			return false;
		// A last number that reaches the end of a partial read may be cut.
		return position < start.size() || start.size() == size;
	}
}
