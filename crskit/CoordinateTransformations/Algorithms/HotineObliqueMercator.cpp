#include "pch.h"
using namespace CrsKit::Math;
#include "../MathTransformBase.h"
#include "MapProjectionBase.h"
#include "HotineObliqueMercator.h"

using namespace CrsKit::CoordinateSystems;
using namespace std;

namespace CrsKit::CoordinateTransformations::Algorithms::MapProjections
{
	auto GetHotineObliqueMercatorPointScaleFactorAndConvergence(double semiMajorAxis, double eccentricity, double constantB, double constantA,
		double constantH, double initialLineAzimuthOnAposphere, double longitudeOfNaturalOrigin, double rectifiedGridAngle, double lambda, double phi) -> PointScaleFactorAndConvergence
	{
		// Derived from GN7-2, July 2026 revision, section 3.5.4.1, by differentiating its two steps. S = tan(chi') and
		// T = 1 / cos(chi') give the latitude chi' on the aposphere, and U is the sine of the latitude on the oblique sphere.
		// - Ellipsoid onto the unit aposphere, (phi, dLambda) -> (chi', B dLambda): it keeps the direction of the meridians and
		//   scales the parallel by B cos(chi') / (a m), m = cos(phi) / sqrt(1 - e2 sin2(phi)).
		// - Oblique Mercator of that sphere, (u, v) = (A / B) (oblique longitude, -oblique isometric latitude): scale
		//   (A / B) / sqrt(1 - U^2); the image of the meridian has du proportional to cos(gammaO) cos(B dLambda) and dv to
		//   -(cos(chi') sin(gammaO) + sin(chi') sin(B dLambda) cos(gammaO)).
		// Then k = A / (a m T sqrt(1 - U^2)), the k = A cos(B u / A) sqrt(1 - e2 sin2(phi)) / (a cos(phi) cos(B dLambda)) of
		// Snyder (1987), Map Projections - A Working Manual, chapter 9, without the division by cos(B dLambda), which is 0 inside
		// the area of use of CRSs whose initial-line azimuth is near 90 degrees, such as EPSG:2056. The rotation by gammaC of (v, u) to (E, N) subtracts gammaC from gamma.
		MapProjectionBase::ThrowIfInvalidPointScaleFactorCoordinates(lambda, phi);
		auto const sinPhi = sin(phi);
		auto const t = tan(M_PI / 4 - phi / 2) / pow((1 - eccentricity * sinPhi) / (1 + eccentricity * sinPhi), eccentricity / 2);
		auto const Q = constantH / pow(t, constantB);
		auto const S = (Q - 1 / Q) / 2;
		auto const T = (Q + 1 / Q) / 2;
		auto const aposphereLongitudeFromOrigin = constantB * LongitudeFromOrigin(lambda, longitudeOfNaturalOrigin);
		auto const V = sin(aposphereLongitudeFromOrigin);
		auto const U = (-V * cos(initialLineAzimuthOnAposphere) + S * sin(initialLineAzimuthOnAposphere)) / T;
		auto const m = cos(phi) / sqrt(1 - eccentricity * eccentricity * sinPhi * sinPhi);

		auto const scaleFactor = constantA / (semiMajorAxis * m * T * sqrt((1 - U) * (1 + U)));
		auto const convergence = atan2(sin(initialLineAzimuthOnAposphere) + S * V * cos(initialLineAzimuthOnAposphere), T * cos(initialLineAzimuthOnAposphere) * cos(aposphereLongitudeFromOrigin)) - rectifiedGridAngle;
		return { scaleFactor, remainder(convergence, 2 * M_PI) };
	}

	HotineObliqueMercator::HotineObliqueMercator(std::shared_ptr<IProjection> const& parameters, bool inverse)
		: MapProjectionBase{parameters, inverse}
		, _semiMinorAxis{std::get<double>(parameters->GetParameter("semi_minor").GetValue())}
		, _semiMajorAxis{std::get<double>(parameters->GetParameter("semi_major").GetValue())}
		, _projectionCenterLatitude{DEGREES_TO_RADIANS(std::get<double>(parameters->GetParameter("latitude_of_center").GetValue()))}
		, _projectionCenterLongitude{DEGREES_TO_RADIANS(std::get<double>(parameters->GetParameter("longitude_of_center").GetValue()))}
		, _initialLineAzimuth{DEGREES_TO_RADIANS(std::get<double>(parameters->GetParameter("azimuth").GetValue()))}
		, _rectifiedGridAngle{DEGREES_TO_RADIANS(std::get<double>(parameters->GetParameter("rectified_grid_angle").GetValue()))}
		, _scaleAtCenter{std::get<double>(parameters->GetParameter("scale_factor").GetValue())}
		, _falseEasting{std::get<double>(parameters->GetParameter("false_easting").GetValue())}
		, _falseNorthing{std::get<double>(parameters->GetParameter("false_northing").GetValue())}
	{
		auto const f = (_semiMajorAxis - _semiMinorAxis) / _semiMajorAxis;

		_e = sqrt(2 * f - pow(f, 2));
		_b = sqrt(1 + (pow(_e, 2) * pow(cos(_projectionCenterLatitude), 4) / (1 - pow(_e, 2))));
		_a = _semiMajorAxis * _b * _scaleAtCenter * sqrt(1 - pow(_e, 2)) / (1 - pow(_e, 2) * pow(sin(_projectionCenterLatitude), 2));
		_t0 = tan(M_PI / 4 - _projectionCenterLatitude / 2) / pow(((1 - _e * sin(_projectionCenterLatitude)) / (1 + _e * sin(_projectionCenterLatitude))), _e / 2);
		_d = _b * sqrt(1 - pow(_e, 2)) / (cos(_projectionCenterLatitude) * sqrt(1 - pow(_e, 2) * pow(sin(_projectionCenterLatitude), 2)));

		if (_d < 1)
			_f = _d * SIGN(_projectionCenterLatitude);
		else
			_f = _d + sqrt(pow(_d, 2) - 1) * SIGN(_projectionCenterLatitude);

		_h = _f * pow(_t0, _b);
		_g = (_f - 1 / _f) / 2;
		_gamma0 = asin(sin(_initialLineAzimuth) / _d);
		// asin(G tan(gammaO)) as atan2 (G^2 = D^2 - 1 when D >= 1): with an azimuth of 90 deg the asin argument is 1 and
		// asin loses 1e-8 rad, 0.1 m in Switzerland.
		_longitude0 = _projectionCenterLongitude - (_d >= 1
			? atan2(_g * sin(_initialLineAzimuth), _d * fabs(cos(_initialLineAzimuth)))
			: asin(_g * tan(_gamma0))) / _b;

		_vc = 0.0;

		if (fabs(_initialLineAzimuth - M_PI / 2) < 1E-10)
			_uc = _a * (_projectionCenterLongitude - _longitude0);
		else
			_uc = (_a / _b) * atan(sqrt(pow(_d, 2) - 1) / cos(_initialLineAzimuth)) * SIGN(_projectionCenterLatitude);
	}

#pragma region MapProjectionBase members
	auto HotineObliqueMercator::Geo2Proj(double lambda, double phi, double& x, double& y) const -> void
	{
		auto const t = tan(M_PI / 4 - phi / 2) / pow(((1 - _e * sin(phi)) / (1 + _e * sin(phi))), _e / 2);
		auto const Q = _h / pow(t, _b);
		auto const S = (Q - 1 / Q) / 2;
		auto const T = (Q + 1 / Q) / 2;
		auto const V = sin(_b * (LongitudeFromOrigin(lambda, _longitude0)));
		auto const U = (-V * cos(_gamma0) + S * sin(_gamma0)) / T;
		auto const v = _a * log((1 - U) / (1 + U)) / (2 * _b);

		// atan2, as GN7-2 gives it: with an azimuth near 90 deg, cos(B (lon - lonO)) changes sign inside the area of use.
		auto const u = _a * atan2(S * cos(_gamma0) + V * sin(_gamma0), cos(_b * LongitudeFromOrigin(lambda, _longitude0))) / _b;

		x = v * cos(_rectifiedGridAngle) + u * sin(_rectifiedGridAngle) + _falseEasting;
		y = u * cos(_rectifiedGridAngle) - v * sin(_rectifiedGridAngle) + _falseNorthing;
	}

	auto HotineObliqueMercator::Proj2Geo(double x, double y, double& lambda, double& phi) const -> void
	{
		auto const vPrime = (x - _falseEasting) * cos(_rectifiedGridAngle) - (y - _falseNorthing) * sin(_rectifiedGridAngle);
		auto const uPrime = (y - _falseNorthing) * cos(_rectifiedGridAngle) + (x - _falseEasting) * sin(_rectifiedGridAngle);

		auto const QPrime = pow(M_E, (-_b * vPrime / _a));
		auto const SPrime = (QPrime - 1 / QPrime) / 2;
		auto const TPrime = (QPrime + 1 / QPrime) / 2;
		auto const VPrime = sin(_b * uPrime / _a);
		auto const UPrime = (VPrime * cos(_gamma0) + SPrime * sin(_gamma0)) / TPrime;
		auto const tPrime = pow(_h / sqrt((1 + UPrime) / (1 - UPrime)), 1 / _b);
		auto const X = M_PI / 2 - 2 * atan(tPrime);

		phi = X + sin(2 * X) * (pow(_e, 2) / 2 + 5 * pow(_e, 4) / 24 + pow(_e, 6) / 12 + 13 * pow(_e, 8) / 360)
		+ sin(4 * X) * (7 * pow(_e, 4) / 48 + 29 * pow(_e, 6) / 240 + 811 * pow(_e, 8) / 11520)
		+ sin(6 * X) * (7 * pow(_e, 6) / 120 + 81 * pow(_e, 8) / 1120)
		+ sin(8 * X) * (4279 * pow(_e, 8) / 161280);

		lambda = _longitude0 - atan2((SPrime * cos(_gamma0) - VPrime * sin(_gamma0)), cos(_b * uPrime / _a)) / _b;
	}

	auto HotineObliqueMercator::GetPointScaleFactorAndConvergence(double lambda, double phi) const -> PointScaleFactorAndConvergence
	{
		return GetHotineObliqueMercatorPointScaleFactorAndConvergence(_semiMajorAxis, _e, _b, _a, _h, _gamma0, _longitude0, _rectifiedGridAngle, lambda, phi);
	}
#pragma endregion

#pragma region IMathTransform members
	auto HotineObliqueMercator::GetInverse() -> std::shared_ptr<IMathTransform>
	{
		if (nullptr == _inverseTransformation)
			_inverseTransformation = make_shared<HotineObliqueMercator>(_parameters, !_inverse);

		return _inverseTransformation;
	}
#pragma endregion
}
