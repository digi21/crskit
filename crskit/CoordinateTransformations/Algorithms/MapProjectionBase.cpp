#include "pch.h"
#include "../MathTransformBase.h"
#include "MapProjectionBase.h"

using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::Math;
using namespace std;

namespace CrsKit::CoordinateTransformations::Algorithms::MapProjections
{
	MapProjectionBase::MapProjectionBase(std::shared_ptr<IProjection> const& parameters, bool inverse)
		: MathTransformBase{parameters, inverse}
	{
	}

	auto MapProjectionBase::GetPointScaleFactorAndConvergence(double lambda, double phi) const -> PointScaleFactorAndConvergence
	{
		if (!IsConformal())
			throw OperationNotSupportedException("This projection does not implement the point scale factor and the meridian convergence.");
		return GetNumericalPointScaleFactorAndConvergence(lambda, phi);
	}

	auto MapProjectionBase::ThrowIfInvalidPointScaleFactorCoordinates(double lambda, double phi) -> void
	{
		if (!std::isfinite(lambda) || !std::isfinite(phi) || std::fabs(phi) > M_PI / 2)
			throw CoordinateOutsideDomainException("The point has a non-finite coordinate or a latitude beyond a pole.");
		if (M_PI / 2 - std::fabs(phi) < kMinimumDistanceToPoleRadians)
			throw CoordinateOutsideDomainException(std::format("The point scale factor and the meridian convergence require an angular distance of at least {} radians from either pole.", kMinimumDistanceToPoleRadians));
	}

	auto MapProjectionBase::GetNumericalPointScaleFactorAndConvergence(double lambda, double phi) const -> PointScaleFactorAndConvergence
	{
		ThrowIfInvalidPointScaleFactorCoordinates(lambda, phi);
		auto const distanceToPole = M_PI / 2 - std::fabs(phi);

		// The finite-difference samples reach phi ± 2 * latitudeStep, which stays within the poles. The longitude step grows as 1 / cos(phi) so
		// that the projected parallel displacement remains larger than the coordinate rounding error in Geo2Proj near a pole.
		constexpr double step = 1e-4;					// radians
		constexpr double maximumLongitudeStep = 1e-3;	// radians
		auto const latitudeStep = std::min(step, distanceToPole / 2);
		auto const cosPhi = std::cos(phi);
		auto const longitudeStep = std::min(step / cosPhi, maximumLongitudeStep);

		auto const axes = GetGeo2ProjAxes();
		auto const project = [&](double pointLambda, double pointPhi, double& easting, double& northing)
		{
			double x, y;
			Geo2Proj(pointLambda, pointPhi, x, y);
			switch (axes)
			{
			case Geo2ProjAxes::EastingNorthing: easting = x; northing = y; break;
			case Geo2ProjAxes::WestingNorthing: easting = -x; northing = y; break;
			case Geo2ProjAxes::WestingSouthing: easting = -x; northing = -y; break;
			case Geo2ProjAxes::SouthingWesting: easting = -y; northing = -x; break;
			}
		};
		// (8 (f(+h) - f(-h)) - (f(+2h) - f(-2h))) / (12 h), for easting and northing.
		auto const differentiate = [&](double lambdaStep, double phiStep, double h, double& eastingDerivative, double& northingDerivative)
		{
			constexpr double multiples[4] = { 1.0, -1.0, 2.0, -2.0 };
			double eastingSamples[4], northingSamples[4];
			for (auto sampleIndex = 0; sampleIndex < 4; ++sampleIndex)
				project(lambda + multiples[sampleIndex] * lambdaStep, phi + multiples[sampleIndex] * phiStep, eastingSamples[sampleIndex], northingSamples[sampleIndex]);
			eastingDerivative = (8 * (eastingSamples[0] - eastingSamples[1]) - (eastingSamples[2] - eastingSamples[3])) / (12 * h);
			northingDerivative = (8 * (northingSamples[0] - northingSamples[1]) - (northingSamples[2] - northingSamples[3])) / (12 * h);
		};

		double eastingPerLatitude, northingPerLatitude, eastingPerLongitude, northingPerLongitude;
		differentiate(0.0, latitudeStep, latitudeStep, eastingPerLatitude, northingPerLatitude);
		differentiate(longitudeStep, 0.0, longitudeStep, eastingPerLongitude, northingPerLongitude);

		auto const a = std::get<double>(_parameters->GetParameter("semi_major").GetValue());
		auto const b = std::get<double>(_parameters->GetParameter("semi_minor").GetValue());
		auto const e2 = (a - b) * (a + b) / (a * a);
		auto const sinPhi = std::sin(phi);
		auto const w = std::sqrt(1 - e2 * sinPhi * sinPhi);
		auto const meridianRadius = a * (1 - e2) / (w * w * w);
		auto const primeVerticalRadius = a / w;

		auto const meridianImageLength = std::hypot(eastingPerLatitude, northingPerLatitude);
		auto const parallelImageLength = std::hypot(eastingPerLongitude, northingPerLongitude);
		auto const meridianScale = meridianImageLength / meridianRadius;
		auto const parallelScale = parallelImageLength / (primeVerticalRadius * cosPhi);
		if (!std::isfinite(meridianScale) || !std::isfinite(parallelScale) || !(meridianScale > 0.0) || !(parallelScale > 0.0))
			throw CoordinateOutsideDomainException("The point is outside the projection domain: the meridian or parallel scale is non-finite or non-positive.");

		// The cross product of the images of the parallel (east) and the meridian (north) is positive when they keep the
		// orientation of east and north.
		auto const cross = eastingPerLongitude * northingPerLatitude - northingPerLongitude * eastingPerLatitude;
		auto const cosineOfAngle = (eastingPerLongitude * eastingPerLatitude + northingPerLongitude * northingPerLatitude) / (meridianImageLength * parallelImageLength);
		if (std::fabs(meridianScale - parallelScale) > kRelativeScaleDifferenceTolerance * meridianScale || std::fabs(cosineOfAngle) > kAbsoluteMeridianParallelCosineTolerance || !(cross > 0.0))
			throw OperationNotSupportedException(std::format("The numerical derivatives fail the conformality checks for scale equality, orthogonality or orientation: scale {} along the meridian and {} along the parallel, cosine {} of the angle between their images.", meridianScale, parallelScale, cosineOfAngle));

		return { meridianScale, -std::atan2(eastingPerLatitude, northingPerLatitude) };
	}

	auto MapProjectionBase::RefineReverse(double x, double y, double& lambda, double& phi) const -> void
	{
		constexpr double h = 1e-7;  // radians, about 0.6 m: the step of the numerical Jacobian
		for (auto i = 0; i < 8; ++i)
		{
			double x0, y0;
			Geo2Proj(lambda, phi, x0, y0);
			auto const dx = x - x0;
			auto const dy = y - y0;
			if (!std::isfinite(dx) || !std::isfinite(dy) || std::hypot(dx, dy) < 1e-9)
				return;

			double xl, yl, xp, yp;
			Geo2Proj(lambda + h, phi, xl, yl);
			Geo2Proj(lambda, phi + h, xp, yp);
			auto const a = (xl - x0) / h;
			auto const b = (xp - x0) / h;
			auto const c = (yl - y0) / h;
			auto const d = (yp - y0) / h;
			auto const det = a * d - b * c;
			if (!std::isfinite(det) || det == 0.0)
				return;

			lambda += (d * dx - b * dy) / det;
			phi += (a * dy - c * dx) / det;
		}
	}

	auto MapProjectionBase::Transform(std::vector<double> const& point) const -> std::vector<double>
	{
		if (point.size() != this->GetSourceDimension())
			throw DimensionMismatchException(std::format("The point passed by parameters does not have {} dimensions", this->GetSourceDimension()));

		vector<double> result;
		result.resize(point.size());

		if (!_inverse)
		{
			auto lambda = DEGREES_TO_RADIANS(point[0]);
			auto phi = DEGREES_TO_RADIANS(point[1]);

			// A non-finite latitude passes to Geo2Proj unchanged.
			if (std::isfinite(phi) && std::fabs(phi) > M_PI / 2)
			{
				if (std::fabs(phi) - M_PI / 2 > kLatitudeBeyondPoleToleranceRadians)
					throw CoordinateOutsideDomainException(std::format("The latitude {} degrees is beyond a pole.", point[1]));
				phi = std::copysign(M_PI / 2, phi);
			}

			// Normalise longitude to [-pi, pi] in O(1). A while-loop here hangs when lambda is huge or
			// non-finite (subtracting 2*pi from a value >= ~2^53*pi never changes it). Leave non-finite
			// values untouched (a true out-of-domain result stays inf rather than becoming NaN).
			if (std::isfinite(lambda))
				lambda = std::remainder(lambda, 2 * M_PI);

			double x, y;
			Geo2Proj(lambda, phi, x, y);
			result[0] = x;
			result[1] = y;
		}
		else
		{
			double lambda, phi;
			Proj2Geo(point[0], point[1], lambda, phi);

			// Normalise longitude to [-pi, pi] in O(1). A while-loop here hangs when lambda is huge or
			// non-finite (subtracting 2*pi from a value >= ~2^53*pi never changes it). Leave non-finite
			// values untouched (a true out-of-domain result stays inf rather than becoming NaN).
			if (std::isfinite(lambda))
				lambda = std::remainder(lambda, 2 * M_PI);

			result[0] = RADIANS_TO_DEGREES(lambda);
			result[1] = RADIANS_TO_DEGREES(phi);
		}

		return result;
	}
}
