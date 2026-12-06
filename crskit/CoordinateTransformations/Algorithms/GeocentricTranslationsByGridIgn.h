#pragma once

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../../CrsKitExport.h"
#include "../../CoordinateSystems/Ellipsoid.h"
#include "../IMathTransform.h"

namespace CrsKit::CoordinateTransformations::Algorithms
{
	// Grid of geocentric translations in the text format of the Institut national de l'information geographique et forestiere
	// (IGN) of gr3df97a.txt: four header lines that start with " GR3D", " GR3D1", " GR3D2" and " GR3D3", where GR3D1 gives the
	// west, east, south and north limits and the longitude and latitude steps, in degrees; then one line per node, "00002
	// longitude latitude tx ty tz precision sheet", with the translations in metres.
	class _modeCrsKit GeocentricTranslationGridIgn final
	{
		std::string _name;
		double _westLongitudeDegrees{};
		double _southLatitudeDegrees{};
		double _longitudeStepDegrees{};
		double _latitudeStepDegrees{};
		int _longitudeNodeCount{};
		int _latitudeNodeCount{};
		// Translations tx, ty and tz in metres of the node in column longitudeIndex and row latitudeIndex, counted from the west
		// and from the south, at index longitudeIndex * _latitudeNodeCount + latitudeIndex.
		std::vector<std::array<double, 3>> _translations;

	public:
		// Reads the file GetDefaultContext()->dataDirectory + fileName. Throws GridFileNotFoundException when the file cannot be
		// opened and UnsupportedFormatException when it is not in the format above, such as the ".mnt" and ".tac" grids of the
		// catalogue.
		explicit GeocentricTranslationGridIgn(std::string const& fileName);
		// Parses text; name identifies the grid in exception messages.
		GeocentricTranslationGridIgn(std::string_view text, std::string name);

		// Translations tx, ty and tz in metres at the longitude and latitude in degrees, by bilinear interpolation between the
		// four nodes around the point. Throws CoordinateOutsideDomainException outside the grid.
		[[nodiscard]] auto Interpolate(double longitudeDegrees, double latitudeDegrees) const -> std::array<double, 3>;
	};

	// European Petroleum Survey Group (EPSG) method 1087, Geocentric translations (geog2D domain) by grid (IGN), as described in
	// EPSG Guidance Note 7-2. The transformation receives and returns longitude and latitude in degrees. The forward
	// transformation converts the source coordinates with an ellipsoidal height of 0 metres to geocentric coordinates on the
	// source ellipsoid, adds the translations of the grid and converts the result to longitude and latitude on the target
	// ellipsoid. The grid is interpolated at the position of the point in the interpolation coordinate reference system (CRS):
	// - Interpolation CRS of the target datum: the forward transformation applies the standard transformation T0 (geocentric
	//   translations) to obtain an approximate target position and interpolates the grid there; the inverse interpolates the
	//   grid at the given target position and subtracts the translations.
	// - Interpolation CRS of the source datum: the forward transformation interpolates the grid at the source position; the
	//   inverse subtracts the translations of T0 from the target geocentric coordinates to estimate the source position and
	//   interpolates the grid at that position.
	class _modeCrsKit GeocentricTranslationsByGridIgn final : public IMathTransform
	{
		std::shared_ptr<GeocentricTranslationGridIgn const> _grid;
		CoordinateSystems::Ellipsoid _sourceEllipsoid;
		CoordinateSystems::Ellipsoid _targetEllipsoid;
		std::array<double, 3> _standardTranslationsMetres;
		bool _interpolatesAtTarget;
		bool _inverse;
		// Conversions between (longitude, latitude, ellipsoidal height) in degrees and metres and geocentric coordinates in metres.
		std::shared_ptr<IMathTransform const> _sourceToGeocentric;
		std::shared_ptr<IMathTransform const> _geocentricToSource;
		std::shared_ptr<IMathTransform const> _targetToGeocentric;
		std::shared_ptr<IMathTransform const> _geocentricToTarget;

		// Geocentric coordinates of the longitude and latitude, in degrees, with an ellipsoidal height of 0 metres.
		[[nodiscard]] static auto ToGeocentric(IMathTransform const& geographicToGeocentric, double longitudeDegrees, double latitudeDegrees) -> std::array<double, 3>;
		// Longitude and latitude in degrees of geocentric coordinates; the ellipsoidal height is discarded.
		[[nodiscard]] static auto ToLongitudeLatitude(IMathTransform const& geocentricToGeographic, std::array<double, 3> const& geocentric) -> std::vector<double>;

	public:
		// standardTranslationsMetres: tx, ty and tz in metres of the standard transformation T0. interpolatesAtTarget: true when the
		// interpolation CRS has the target datum, false when it has the source datum.
		GeocentricTranslationsByGridIgn(std::shared_ptr<GeocentricTranslationGridIgn const> grid, CoordinateSystems::Ellipsoid const& sourceEllipsoid, CoordinateSystems::Ellipsoid const& targetEllipsoid,
			std::array<double, 3> const& standardTranslationsMetres, bool interpolatesAtTarget, bool inverse = false);

		auto GetWkt() const -> std::string override;
		auto GetSourceDimension() const -> int override { return 2; }
		auto GetTargetDimension() const -> int override { return 2; }
		auto GetIsIdentity() const -> bool override { return false; }
		auto Transform(std::vector<double> const& point) const -> std::vector<double> override;
		auto GetInverse() -> std::shared_ptr<IMathTransform> override;
	};
}
