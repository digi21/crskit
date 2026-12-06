#include "pch.h"
#include "GeocentricTranslationsByGridIgn.h"
#include "Geographic2D2Geocentric.h"
#include "../../CrsContext.h"

#include <cerrno>
#include <clocale>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <sstream>
#include <utility>

#ifdef __APPLE__
#include <xlocale.h>
#endif

using namespace CrsKit::CoordinateSystems;
using namespace std;

namespace CrsKit::CoordinateTransformations::Algorithms
{
	namespace
	{
		// Parses the whole token as a double in the C locale; std::from_chars for floating point is not available on every
		// supported macOS version.
		auto ParseDouble(std::string const& token, double& value) -> bool
		{
			if (token.empty())
				return false;
#ifdef _WIN32
			static auto const cLocale = _create_locale(LC_NUMERIC, "C");
			char* end{};
			errno = 0;
			value = _strtod_l(token.c_str(), &end, cLocale);
#else
			static auto const cLocale = newlocale(LC_ALL_MASK, "C", locale_t{});
			char* end{};
			errno = 0;
			value = strtod_l(token.c_str(), &end, cLocale);
#endif
			return end == token.c_str() + token.size() && ERANGE != errno;
		}

		auto SplitIntoTokens(std::string const& line) -> std::vector<std::string>
		{
			std::istringstream stream{ line };
			return { std::istream_iterator<std::string>{ stream }, std::istream_iterator<std::string>{} };
		}
	}

	GeocentricTranslationGridIgn::GeocentricTranslationGridIgn(std::string const& fileName)
	{
		auto const filePath = GetDefaultContext()->dataDirectory + fileName;
		std::ifstream stream{ CreatePathFromUtf8(filePath), std::ios::binary };
		if (!stream)
			throw GridFileNotFoundException{ fileName, filePath };
		std::string const text{ std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{} };
		*this = GeocentricTranslationGridIgn{ text, fileName };
	}

	GeocentricTranslationGridIgn::GeocentricTranslationGridIgn(std::string_view text, std::string name)
		: _name{ std::move(name) }
	{
		auto const createUnsupportedFormatException = [this](std::string const& reason)
		{
			return UnsupportedFormatException{ std::format("The grid file '{}' is not a grid of geocentric translations in the text format GR3D of the IGN (gr3df97a.txt): {}.", _name, reason) };
		};

		std::istringstream stream{ std::string{ text } };
		std::string line;
		auto headerLineCount = 0;
		auto eastLongitudeDegrees = 0.0;
		auto northLatitudeDegrees = 0.0;
		std::vector<bool> nodeReadFlags;
		while (std::getline(stream, line))
		{
			auto const tokens = SplitIntoTokens(line);
			if (tokens.empty())
				continue;

			if (tokens[0].starts_with("GR3D"))
			{
				++headerLineCount;
				if ("GR3D1" != tokens[0])
					continue;

				std::array<double, 6> limitsAndSteps{};
				if (7 != tokens.size())
					throw createUnsupportedFormatException("the line GR3D1 does not have six numbers");
				for (std::size_t headerValueIndex = 0; headerValueIndex < limitsAndSteps.size(); ++headerValueIndex)
					if (!ParseDouble(tokens[headerValueIndex + 1], limitsAndSteps[headerValueIndex]))
						throw createUnsupportedFormatException(std::format("'{}' in the line GR3D1 is not a number", tokens[headerValueIndex + 1]));
				_westLongitudeDegrees = limitsAndSteps[0];
				eastLongitudeDegrees = limitsAndSteps[1];
				_southLatitudeDegrees = limitsAndSteps[2];
				northLatitudeDegrees = limitsAndSteps[3];
				_longitudeStepDegrees = limitsAndSteps[4];
				_latitudeStepDegrees = limitsAndSteps[5];
				if (!(_longitudeStepDegrees > 0.0) || !(_latitudeStepDegrees > 0.0) || !(eastLongitudeDegrees > _westLongitudeDegrees) || !(northLatitudeDegrees > _southLatitudeDegrees))
					throw createUnsupportedFormatException("GR3D1 requires positive longitude and latitude steps, an east longitude greater than the west longitude, and a north latitude greater than the south latitude");
				_longitudeNodeCount = static_cast<int>(std::lround((eastLongitudeDegrees - _westLongitudeDegrees) / _longitudeStepDegrees)) + 1;
				_latitudeNodeCount = static_cast<int>(std::lround((northLatitudeDegrees - _southLatitudeDegrees) / _latitudeStepDegrees)) + 1;
				_translations.assign(static_cast<std::size_t>(_longitudeNodeCount) * static_cast<std::size_t>(_latitudeNodeCount), {});
				nodeReadFlags.assign(_translations.size(), false);
				continue;
			}

			if (nodeReadFlags.empty())
				throw createUnsupportedFormatException("a node precedes the line GR3D1");
			std::array<double, 5> values{};
			if (tokens.size() < 6)
				throw createUnsupportedFormatException(std::format("the node line '{}' has fewer than six values", line));
			for (std::size_t nodeValueIndex = 0; nodeValueIndex < values.size(); ++nodeValueIndex)
				if (!ParseDouble(tokens[nodeValueIndex + 1], values[nodeValueIndex]))
					throw createUnsupportedFormatException(std::format("'{}' in the node line '{}' is not a number", tokens[nodeValueIndex + 1], line));

			auto const longitudeIndex = std::lround((values[0] - _westLongitudeDegrees) / _longitudeStepDegrees);
			auto const latitudeIndex = std::lround((values[1] - _southLatitudeDegrees) / _latitudeStepDegrees);
			if (longitudeIndex < 0 || longitudeIndex >= _longitudeNodeCount || latitudeIndex < 0 || latitudeIndex >= _latitudeNodeCount
				|| std::fabs(_westLongitudeDegrees + static_cast<double>(longitudeIndex) * _longitudeStepDegrees - values[0]) > 1e-6
				|| std::fabs(_southLatitudeDegrees + static_cast<double>(latitudeIndex) * _latitudeStepDegrees - values[1]) > 1e-6)
				throw createUnsupportedFormatException(std::format("the position at longitude {} degrees and latitude {} degrees does not coincide with a grid node", values[0], values[1]));
			auto const nodeIndex = static_cast<std::size_t>(longitudeIndex) * static_cast<std::size_t>(_latitudeNodeCount) + static_cast<std::size_t>(latitudeIndex);
			_translations[nodeIndex] = { values[2], values[3], values[4] };
			nodeReadFlags[nodeIndex] = true;
		}

		if (headerLineCount < 4 || nodeReadFlags.empty())
			throw createUnsupportedFormatException("the grid requires at least four GR3D header lines and a GR3D1 header defining the nodes");
		if (auto const missingNodeCount = std::ranges::count(nodeReadFlags, false); 0 != missingNodeCount)
			throw createUnsupportedFormatException(std::format("{} of the {} nodes are missing", missingNodeCount, nodeReadFlags.size()));
	}

	auto GeocentricTranslationGridIgn::Interpolate(double longitudeDegrees, double latitudeDegrees) const -> std::array<double, 3>
	{
		auto const column = (longitudeDegrees - _westLongitudeDegrees) / _longitudeStepDegrees;
		auto const row = (latitudeDegrees - _southLatitudeDegrees) / _latitudeStepDegrees;
		if (!(column >= 0.0) || !(row >= 0.0) || column > _longitudeNodeCount - 1 || row > _latitudeNodeCount - 1)
			throw CoordinateOutsideDomainException{ std::format("The point at longitude {} and latitude {} degrees is outside the grid '{}'.", longitudeDegrees, latitudeDegrees, _name) };

		// The cell of the point; a point on the east or north edge uses the last cell.
		auto const westColumn = std::min(static_cast<int>(column), _longitudeNodeCount - 2);
		auto const southRow = std::min(static_cast<int>(row), _latitudeNodeCount - 2);
		auto const longitudeFraction = column - westColumn;
		auto const latitudeFraction = row - southRow;
		auto const getNodeTranslations = [this](int longitudeIndex, int latitudeIndex) -> std::array<double, 3> const&
		{
			return _translations[static_cast<std::size_t>(longitudeIndex) * static_cast<std::size_t>(_latitudeNodeCount) + static_cast<std::size_t>(latitudeIndex)];
		};
		auto const& southWest = getNodeTranslations(westColumn, southRow);
		auto const& southEast = getNodeTranslations(westColumn + 1, southRow);
		auto const& northWest = getNodeTranslations(westColumn, southRow + 1);
		auto const& northEast = getNodeTranslations(westColumn + 1, southRow + 1);

		std::array<double, 3> translations{};
		for (std::size_t translationComponentIndex = 0; translationComponentIndex < translations.size(); ++translationComponentIndex)
			translations[translationComponentIndex] = (1.0 - longitudeFraction) * (1.0 - latitudeFraction) * southWest[translationComponentIndex]
				+ longitudeFraction * (1.0 - latitudeFraction) * southEast[translationComponentIndex]
				+ (1.0 - longitudeFraction) * latitudeFraction * northWest[translationComponentIndex]
				+ longitudeFraction * latitudeFraction * northEast[translationComponentIndex];
		return translations;
	}

	GeocentricTranslationsByGridIgn::GeocentricTranslationsByGridIgn(std::shared_ptr<GeocentricTranslationGridIgn const> grid, Ellipsoid const& sourceEllipsoid, Ellipsoid const& targetEllipsoid,
		std::array<double, 3> const& standardTranslationsMetres, bool interpolatesAtTarget, bool inverse)
		: _grid{ std::move(grid) }
		, _sourceEllipsoid{ sourceEllipsoid }
		, _targetEllipsoid{ targetEllipsoid }
		, _standardTranslationsMetres{ standardTranslationsMetres }
		, _interpolatesAtTarget{ interpolatesAtTarget }
		, _inverse{ inverse }
		, _sourceToGeocentric{ std::make_shared<GeographicToGeocentric>(sourceEllipsoid, false) }
		, _geocentricToSource{ std::make_shared<GeographicToGeocentric>(sourceEllipsoid, true) }
		, _targetToGeocentric{ std::make_shared<GeographicToGeocentric>(targetEllipsoid, false) }
		, _geocentricToTarget{ std::make_shared<GeographicToGeocentric>(targetEllipsoid, true) }
	{
	}

	auto GeocentricTranslationsByGridIgn::ToGeocentric(IMathTransform const& geographicToGeocentric, double longitudeDegrees, double latitudeDegrees) -> std::array<double, 3>
	{
		auto const geocentric = geographicToGeocentric.Transform({ longitudeDegrees, latitudeDegrees, 0.0 });
		return { geocentric[0], geocentric[1], geocentric[2] };
	}

	auto GeocentricTranslationsByGridIgn::ToLongitudeLatitude(IMathTransform const& geocentricToGeographic, std::array<double, 3> const& geocentric) -> std::vector<double>
	{
		auto const geographic = geocentricToGeographic.Transform({ geocentric[0], geocentric[1], geocentric[2] });
		return { geographic[0], geographic[1] };
	}

	auto GeocentricTranslationsByGridIgn::GetWkt() const -> std::string
	{
		auto const text = std::format("PARAM_MT[\"Geocentric translations by grid (IGN)\",PARAMETER[\"tx_of_T0\",{}],PARAMETER[\"ty_of_T0\",{}],PARAMETER[\"tz_of_T0\",{}]]",
			_standardTranslationsMetres[0], _standardTranslationsMetres[1], _standardTranslationsMetres[2]);
		return _inverse ? std::format("INVERSE_MT[{}]", text) : text;
	}

	auto GeocentricTranslationsByGridIgn::Transform(std::vector<double> const& point) const -> std::vector<double>
	{
		if (point.size() < 2)
			throw DimensionMismatchException{ "The input point must contain at least two coordinates: longitude and latitude in degrees." };

		auto const applyGeocentricTranslations =[](std::array<double, 3> const& geocentric, std::array<double, 3> const& translations, double sign)
		{
			return std::array{ geocentric[0] + sign * translations[0], geocentric[1] + sign * translations[1], geocentric[2] + sign * translations[2] };
		};

		if (!_inverse)
		{
			auto const sourceGeocentric = ToGeocentric(*_sourceToGeocentric, point[0], point[1]);
			auto interpolationPosition = std::vector<double>{ point[0], point[1] };
			if (_interpolatesAtTarget)
				interpolationPosition = ToLongitudeLatitude(*_geocentricToTarget, applyGeocentricTranslations(sourceGeocentric, _standardTranslationsMetres, 1.0));
			auto const translations = _grid->Interpolate(interpolationPosition[0], interpolationPosition[1]);
			return ToLongitudeLatitude(*_geocentricToTarget, applyGeocentricTranslations(sourceGeocentric, translations, 1.0));
		}

		auto const targetGeocentric = ToGeocentric(*_targetToGeocentric, point[0], point[1]);
		auto interpolationPosition = std::vector<double>{ point[0], point[1] };
		if (!_interpolatesAtTarget)
			interpolationPosition = ToLongitudeLatitude(*_geocentricToSource, applyGeocentricTranslations(targetGeocentric, _standardTranslationsMetres, -1.0));
		auto const translations = _grid->Interpolate(interpolationPosition[0], interpolationPosition[1]);
		return ToLongitudeLatitude(*_geocentricToSource, applyGeocentricTranslations(targetGeocentric, translations, -1.0));
	}

	auto GeocentricTranslationsByGridIgn::GetInverse() -> std::shared_ptr<IMathTransform>
	{
		return std::make_shared<GeocentricTranslationsByGridIgn>(_grid, _sourceEllipsoid, _targetEllipsoid, _standardTranslationsMetres, _interpolatesAtTarget, !_inverse);
	}
}
