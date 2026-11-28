// Generates tests/data/PointScaleFactorReference.inc with GeographicLib 2.7 (reference values of TestPointScaleFactor.cpp).
//
// Build (x64 Native Tools prompt, vcpkg tree installed with
//   vcpkg install geographiclib:x64-windows --x-install-root=<root>):
//   cl /nologo /EHsc /std:c++17 /I<root>\x64-windows\include generate_point_scale_factor_reference.cpp <root>\x64-windows\lib\GeographicLib-i.lib
//   (GeographicLib.dll from <root>\x64-windows\bin must be next to the executable)
// Run: generate_point_scale_factor_reference.exe > PointScaleFactorReference.inc
#include <cstdio>
#include <vector>
#include <GeographicLib/TransverseMercatorExact.hpp>
#include <GeographicLib/LambertConformalConic.hpp>

using namespace GeographicLib;

struct EllipsoidDefinition { const char* name; double semiMajorAxisMeters; double inverseFlattening; };
struct LccCase { const char* name; EllipsoidDefinition ellipsoid; bool usesTwoStandardParallels; double originLatitudeOrFirstStandardParallelDegrees; double secondStandardParallelDegrees; double centralMeridianLongitudeDegrees; double scaleFactorAtOrigin; double latitudeSweepCenterDegrees; };

int main()
{
	// k0 of the UTM family.
	const double k0Tm = 0.9996;
	const EllipsoidDefinition ells[] = {
		{"GRS 1980", 6378137.0, 298.257222101},
		{"International 1924", 6378388.0, 297.0},
		{"WGS 84", 6378137.0, 298.257223563},
	};

	std::printf("// Reference values of TestPointScaleFactor.cpp, generated with GeographicLib 2.7 by tests/data/generate_point_scale_factor_reference.cpp\n");
	std::printf("// Regenerate: build the generator as described in its first lines and run: generate_point_scale_factor_reference.exe > PointScaleFactorReference.inc\n");
	std::printf("// TM: GeographicLib::TransverseMercatorExact(a, f, k0 = 0.9996).Forward(0, lat, dlon, x, y, gamma, k).\n");
	std::printf("// LCC: GeographicLib::LambertConformalConic(a, f, stdlat, k0) for 1SP and (a, f, stdlat1, stdlat2, 1) for 2SP,\n");
	std::printf("//      .Forward(lon0, lat, lon, x, y, gamma, k).\n");
	std::printf("// Columns: ellipsoid index (Transverse Mercator) or case index (Lambert Conformal Conic), latitude (degrees), longitude offset from the central meridian (degrees), point scale factor k (dimensionless), meridian convergence gamma (degrees clockwise from true north to grid north).\n\n");

	std::printf("constexpr TransverseMercatorReference kTransverseMercatorReferences[] = {\n");
	for (int ellipsoidIndex = 0; ellipsoidIndex < 3; ++ellipsoidIndex)
	{
		TransverseMercatorExact tm(ells[ellipsoidIndex].semiMajorAxisMeters, 1 / ells[ellipsoidIndex].inverseFlattening, k0Tm);
		for (int lat = -80; lat <= 80; lat += 8)
			for (double dl : {-6.0, -4.5, -3.0, -1.5, 0.0, 1.5, 3.0, 4.5, 6.0})
			{
				double x, y, g, k;
				tm.Forward(0, lat, dl, x, y, g, k);
				std::printf("\t{%d, %d.0, %.1f, %.17g, %.17g},\n", ellipsoidIndex, lat, dl, k, g);
			}
		for (double dl : {-6.0, -3.0, 0.0, 3.0, 6.0})
		{
			double x, y, g, k;
			tm.Forward(0, 84, dl, x, y, g, k);
			std::printf("\t{%d, 84.0, %.1f, %.17g, %.17g},\n", ellipsoidIndex, dl, k, g);
		}
	}
	std::printf("};\n\n");

	const EllipsoidDefinition clarke1866{"Clarke 1866", 6378206.4, 294.9786982138982};
	const EllipsoidDefinition clarke1880{"Clarke 1880 (RGS)", 6378249.145, 293.465};
	const EllipsoidDefinition struve1860{"Struve 1860", 6378298.3, 294.73};
	const EllipsoidDefinition grs80{"GRS 1980", 6378137.0, 298.257222101};
	const LccCase cases[] = {
		// Index = value of ConicReference::caseIndex in the test.
		{"1SP Jamaica (GN7-2 example, k0 = 1)", clarke1880, false, 18.0, 0, -77.0, 1.0, 18.0},
		{"1SP Spain (EPSG 2062 parameters, Struve 1860, k0 = 0.9988085293, central meridian 0)", struve1860, false, 40.0, 0, 0.0, 0.9988085293, 40.0},
		{"1SP southern hemisphere (GRS 1980, 25S, k0 = 0.9996)", grs80, false, -25.0, 0, -60.0, 0.9996, -25.0},
		{"2SP Texas South Central (GN7-2 example)", clarke1866, true, 28.0 + 23.0 / 60, 30.0 + 17.0 / 60, -99.0, 1.0, 29.0},
		{"2SP Lambert-93 (EPSG 2154 parameters)", grs80, true, 49.0, 44.0, 3.0, 1.0, 46.5},
		{"2SP southern hemisphere (GRS 1980, 33S and 45S)", grs80, true, -33.0, -45.0, -71.0, 1.0, -39.0},
	};

	std::printf("constexpr ConicReference kConicReferences[] = {\n");
	for (int lambertCaseIndex = 0; lambertCaseIndex < 6; ++lambertCaseIndex)
	{
		const auto& projectionCase = cases[lambertCaseIndex];
		const double f = 1 / projectionCase.ellipsoid.inverseFlattening;
		LambertConformalConic lcc = projectionCase.usesTwoStandardParallels ? LambertConformalConic(projectionCase.ellipsoid.semiMajorAxisMeters, f, projectionCase.originLatitudeOrFirstStandardParallelDegrees, projectionCase.secondStandardParallelDegrees, 1.0)
		                                           : LambertConformalConic(projectionCase.ellipsoid.semiMajorAxisMeters, f, projectionCase.originLatitudeOrFirstStandardParallelDegrees, projectionCase.scaleFactorAtOrigin);
		std::printf("\t// %s\n", projectionCase.name);
		for (int latitudeOffsetDegrees = -20; latitudeOffsetDegrees <= 20; latitudeOffsetDegrees += 5)
			for (double dl : {-8.0, -4.0, 0.0, 4.0, 8.0})
			{
				double x, y, g, k;
				const double lat = projectionCase.latitudeSweepCenterDegrees + latitudeOffsetDegrees;
				lcc.Forward(projectionCase.centralMeridianLongitudeDegrees, lat, projectionCase.centralMeridianLongitudeDegrees + dl, x, y, g, k);
				std::printf("\t{%d, %.1f, %.1f, %.17g, %.17g},\n", lambertCaseIndex, lat, dl, k, g);
			}
	}
	std::printf("};\n");
	return 0;
}
