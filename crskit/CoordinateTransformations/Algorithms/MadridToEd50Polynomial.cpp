#include "pch.h"
#include "MadridToEd50Polynomial.h"

using namespace CrsKit::Math;
using namespace std;

namespace CrsKit::CoordinateTransformations::Algorithms
{
	namespace
	{
		constexpr auto kArcSecondsPerDegree = 3600.0;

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

		// Latitude shift in arc-seconds with H = 0.
		auto CalculateLatitudeShiftInArcSeconds(MadridToEd50Polynomial::Coefficients const& coefficients, double latitude, double longitude) -> double
		{
			return coefficients.a0 + coefficients.a1 * latitude + coefficients.a2 * longitude;
		}

		// Longitude shift in arc-seconds with H = 0, including the change of prime meridian from Madrid to Greenwich.
		auto CalculateLongitudeShiftInArcSeconds(MadridToEd50Polynomial::Coefficients const& coefficients, double latitude, double longitude) -> double
		{
			return coefficients.b00ArcSeconds + coefficients.b0 + coefficients.b1 * latitude + coefficients.b2 * longitude;
		}
	}

	MadridToEd50Polynomial::MadridToEd50Polynomial(Coefficients const& coefficients, bool inverse)
		: _coefficients{coefficients}
		, _inverse{inverse}
	{
	}

	MadridToEd50Polynomial::MadridToEd50Polynomial(std::shared_ptr<CoordinateSystems::IProjection> const& parameters)
		: _coefficients{ReadCoefficients(parameters)}
		, _inverse{false}
	{
	}

	MadridToEd50Polynomial::MadridToEd50Polynomial(std::shared_ptr<CoordinateSystems::IProjection> const& parameters, bool inverse)
		: _coefficients{ReadCoefficients(parameters)}
		, _inverse{inverse}
	{
	}

#pragma region IMathTransform members
	auto MadridToEd50Polynomial::GetWkt() const -> std::string
	{
		auto const& coefficients = _coefficients;
		auto const wkt = std::format(
			"PARAM_MT[\"Madrid_to_ED50_polynomial\", PARAMETER[\"A0\", {:.17g}], PARAMETER[\"A1\", {:.17g}], PARAMETER[\"A2\", {:.17g}], PARAMETER[\"A3\", {:.17g}], "
			"PARAMETER[\"B00\", {:.17g}], PARAMETER[\"B0\", {:.17g}], PARAMETER[\"B1\", {:.17g}], PARAMETER[\"B2\", {:.17g}], PARAMETER[\"B3\", {:.17g}]]",
			coefficients.a0, coefficients.a1, coefficients.a2, coefficients.a3, coefficients.b00ArcSeconds / kArcSecondsPerDegree, coefficients.b0, coefficients.b1, coefficients.b2, coefficients.b3);
		return _inverse ? std::format("INVERSE_MT[{}]", wkt) : wkt;
	}

	auto MadridToEd50Polynomial::GetSourceDimension() const -> int
	{
		return 2;
	}

	auto MadridToEd50Polynomial::GetTargetDimension() const -> int
	{
		return 2;
	}

	auto MadridToEd50Polynomial::GetIsIdentity() const -> bool
	{
		return false;
	}

	auto MadridToEd50Polynomial::Transform(std::vector<double> const& point) const -> std::vector<double>
	{
		if (point.size() != this->GetSourceDimension())
			throw DimensionMismatchException(std::format("The point passed by parameters does not have {} dimensions", this->GetSourceDimension()));

		if (!_inverse)
		{
			auto const longitude = point[0];
			auto const latitude = point[1];
			return {
				longitude + CalculateLongitudeShiftInArcSeconds(_coefficients, latitude, longitude) / kArcSecondsPerDegree,
				latitude + CalculateLatitudeShiftInArcSeconds(_coefficients, latitude, longitude) / kArcSecondsPerDegree };
		}

		// Fixed-point iteration finds the Madrid coordinates whose forward transformation equals the input ED50 coordinates. The
		// initial longitude is the input longitude minus B00 converted to degrees; the initial latitude is the input latitude.
		auto const targetLongitude = point[0];
		auto const targetLatitude = point[1];
		auto longitude = targetLongitude - _coefficients.b00ArcSeconds / kArcSecondsPerDegree;
		auto latitude = targetLatitude;
		for (auto iteration = 0; iteration < kMaximumInverseIterationCount; ++iteration)
		{
			auto const nextLongitude = targetLongitude - CalculateLongitudeShiftInArcSeconds(_coefficients, latitude, longitude) / kArcSecondsPerDegree;
			auto const nextLatitude = targetLatitude - CalculateLatitudeShiftInArcSeconds(_coefficients, latitude, longitude) / kArcSecondsPerDegree;
			auto const maximumCoordinateChangeInDegrees = std::max(std::fabs(nextLongitude - longitude), std::fabs(nextLatitude - latitude));
			longitude = nextLongitude;
			latitude = nextLatitude;

			// A NaN coordinate change (non-finite input) also ends the loop and returns the NaN coordinates.
			if (!(maximumCoordinateChangeInDegrees >= kInverseToleranceInDegrees))
				return { longitude, latitude };
		}

		throw OpenGisException(std::format("The inverse of the Madrid to ED50 polynomial did not converge for the point ({}, {}).", point[0], point[1]));
	}

	auto MadridToEd50Polynomial::GetInverse() -> std::shared_ptr<IMathTransform>
	{
		return make_shared<MadridToEd50Polynomial>(_coefficients, !_inverse);
	}
#pragma endregion
}
