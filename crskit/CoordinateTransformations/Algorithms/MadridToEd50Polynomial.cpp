#include "pch.h"
#include "MadridToEd50Polynomial.h"

using namespace CrsKit::Math;
using namespace std;

namespace CrsKit::CoordinateTransformations::Algorithms
{
	namespace
	{
		constexpr auto kArcSecondsPerDegree = 3600.0;
		constexpr auto kThreeDimensionalName = "Madrid_to_ED50_polynomial_3D";

		// The inverse iteration stops when the maximum absolute change in latitude or longitude between consecutive iterations is
		// below this threshold, in degrees.
		constexpr auto kInverseToleranceInDegrees = 1e-12;
		constexpr auto kMaximumInverseIterationCount = 50;

		auto ReadParameter(std::shared_ptr<CoordinateSystems::IProjection> const& parameters, char const* name) -> double
		{
			return std::get<double>(parameters->GetParameter(name).GetValue());
		}

		auto ReadCoefficients(std::shared_ptr<CoordinateSystems::IProjection> const& parameters) -> MadridToEd50Polynomial::Coefficients
		{
			return {
				.a0 = ReadParameter(parameters, "A0"),
				.a1 = ReadParameter(parameters, "A1"),
				.a2 = ReadParameter(parameters, "A2"),
				.a3 = ReadParameter(parameters, "A3"),
				// The parameter B00 reaches the transform in degrees, converted from the arc-seconds of the catalogue.
				.b00ArcSeconds = ReadParameter(parameters, "B00") * kArcSecondsPerDegree,
				.b0 = ReadParameter(parameters, "B0"),
				.b1 = ReadParameter(parameters, "B1"),
				.b2 = ReadParameter(parameters, "B2"),
				.b3 = ReadParameter(parameters, "B3"),
			};
		}

		// True when the class name of parameters is the name of the variant with H.
		auto IsThreeDimensionalVariant(std::shared_ptr<CoordinateSystems::IProjection> const& parameters) -> bool
		{
			return 0 == compareNoCase(parameters->GetClassName().c_str(), kThreeDimensionalName);
		}

		// Latitude shift in arc-seconds for the height H in metres.
		auto CalculateLatitudeShiftInArcSeconds(MadridToEd50Polynomial::Coefficients const& coefficients, double latitude, double longitude, double height) -> double
		{
			return coefficients.a0 + coefficients.a1 * latitude + coefficients.a2 * longitude + coefficients.a3 * height;
		}

		// Longitude shift in arc-seconds for the height H in metres, including the change of prime meridian
		// from Madrid to Greenwich.
		auto CalculateLongitudeShiftInArcSeconds(MadridToEd50Polynomial::Coefficients const& coefficients, double latitude, double longitude, double height) -> double
		{
			return coefficients.b00ArcSeconds + coefficients.b0 + coefficients.b1 * latitude + coefficients.b2 * longitude + coefficients.b3 * height;
		}
	}

	MadridToEd50Polynomial::MadridToEd50Polynomial(Coefficients const& coefficients, bool inverse, bool isThreeDimensional)
		: _coefficients{coefficients}
		, _inverse{inverse}
		, _isThreeDimensional{isThreeDimensional}
	{
	}

	MadridToEd50Polynomial::MadridToEd50Polynomial(std::shared_ptr<CoordinateSystems::IProjection> const& parameters)
		: _coefficients{ReadCoefficients(parameters)}
		, _inverse{false}
		, _isThreeDimensional{IsThreeDimensionalVariant(parameters)}
	{
	}

	MadridToEd50Polynomial::MadridToEd50Polynomial(std::shared_ptr<CoordinateSystems::IProjection> const& parameters, bool inverse)
		: _coefficients{ReadCoefficients(parameters)}
		, _inverse{inverse}
		, _isThreeDimensional{IsThreeDimensionalVariant(parameters)}
	{
	}

#pragma region IMathTransform members
	auto MadridToEd50Polynomial::GetWkt() const -> std::string
	{
		auto const& coefficients = _coefficients;
		auto const wkt = std::format(
			"PARAM_MT[\"{}\", PARAMETER[\"A0\", {:.17g}], PARAMETER[\"A1\", {:.17g}], PARAMETER[\"A2\", {:.17g}], PARAMETER[\"A3\", {:.17g}], "
			"PARAMETER[\"B00\", {:.17g}], PARAMETER[\"B0\", {:.17g}], PARAMETER[\"B1\", {:.17g}], PARAMETER[\"B2\", {:.17g}], PARAMETER[\"B3\", {:.17g}]]",
			_isThreeDimensional ? kThreeDimensionalName : "Madrid_to_ED50_polynomial",
			coefficients.a0, coefficients.a1, coefficients.a2, coefficients.a3, coefficients.b00ArcSeconds / kArcSecondsPerDegree, coefficients.b0, coefficients.b1, coefficients.b2, coefficients.b3);
		return _inverse ? std::format("INVERSE_MT[{}]", wkt) : wkt;
	}

	auto MadridToEd50Polynomial::GetSourceDimension() const -> int
	{
		return _isThreeDimensional ? 3 : 2;
	}

	auto MadridToEd50Polynomial::GetTargetDimension() const -> int
	{
		return _isThreeDimensional ? 3 : 2;
	}

	auto MadridToEd50Polynomial::GetIsIdentity() const -> bool
	{
		return false;
	}

	auto MadridToEd50Polynomial::Transform(std::vector<double> const& point) const -> std::vector<double>
	{
		if (point.size() != this->GetSourceDimension())
			throw DimensionMismatchException(std::format("The point passed by parameters does not have {} dimensions", this->GetSourceDimension()));

		// The variant without H evaluates the polynomial with H = 0 m; the variant with H returns H unchanged.
		auto const height = _isThreeDimensional ? point[2] : 0.0;
		auto const buildResult = [&](double longitude, double latitude) -> std::vector<double>
		{
			if (_isThreeDimensional)
				return { longitude, latitude, height };
			return { longitude, latitude };
		};

		if (!_inverse)
		{
			auto const longitude = point[0];
			auto const latitude = point[1];
			return buildResult(
				longitude + CalculateLongitudeShiftInArcSeconds(_coefficients, latitude, longitude, height) / kArcSecondsPerDegree,
				latitude + CalculateLatitudeShiftInArcSeconds(_coefficients, latitude, longitude, height) / kArcSecondsPerDegree);
		}

		// Fixed-point iteration finds the Madrid coordinates whose forward transformation equals the input ED50 coordinates. The
		// initial longitude is the input longitude minus B00 converted to degrees; the initial latitude is the input latitude.
		auto const targetLongitude = point[0];
		auto const targetLatitude = point[1];
		auto longitude = targetLongitude - _coefficients.b00ArcSeconds / kArcSecondsPerDegree;
		auto latitude = targetLatitude;
		for (auto iteration = 0; iteration < kMaximumInverseIterationCount; ++iteration)
		{
			auto const nextLongitude = targetLongitude - CalculateLongitudeShiftInArcSeconds(_coefficients, latitude, longitude, height) / kArcSecondsPerDegree;
			auto const nextLatitude = targetLatitude - CalculateLatitudeShiftInArcSeconds(_coefficients, latitude, longitude, height) / kArcSecondsPerDegree;
			auto const maximumCoordinateChangeInDegrees = std::max(std::fabs(nextLongitude - longitude), std::fabs(nextLatitude - latitude));
			longitude = nextLongitude;
			latitude = nextLatitude;

			// A NaN coordinate change (non-finite input) also ends the loop and returns the NaN coordinates.
			if (!(maximumCoordinateChangeInDegrees >= kInverseToleranceInDegrees))
				return buildResult(longitude, latitude);
		}

		throw OpenGisException(std::format("The inverse of the Madrid to ED50 polynomial did not converge for the point ({}, {}).", point[0], point[1]));
	}

	auto MadridToEd50Polynomial::GetInverse() -> std::shared_ptr<IMathTransform>
	{
		return make_shared<MadridToEd50Polynomial>(_coefficients, !_inverse, _isThreeDimensional);
	}
#pragma endregion
}
