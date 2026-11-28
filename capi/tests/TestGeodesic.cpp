// Direct and inverse geodesic problems.

#include <cmath>
#include <string>

#include "TestSupport.h"

using namespace CrsKitCTests;

namespace
{
	constexpr double kGrs80SemiMajorAxis = 6378137.0;
	constexpr double kGrs80Flattening = 1.0 / 298.257222101;

	// Flinders Peak to Buninyong on GRS 1980, the example of Vincenty (1975) recomputed by Geoscience Australia:
	// s = 54 972.271 m, forward azimuth 306 52' 05.37".
	constexpr double kFlindersPeakLatitude = -(37.0 + 57.0 / 60.0 + 3.72030 / 3600.0);
	constexpr double kFlindersPeakLongitude = 144.0 + 25.0 / 60.0 + 29.52440 / 3600.0;
	constexpr double kBuninyongLatitude = -(37.0 + 39.0 / 60.0 + 10.15610 / 3600.0);
	constexpr double kBuninyongLongitude = 143.0 + 55.0 / 60.0 + 35.38390 / 3600.0;
	constexpr double kDistance = 54972.271;
	constexpr double kAzimuthDegrees = 306.0 + 52.0 / 60.0 + 5.37 / 3600.0 - 360.0;
}

TEST(CApiGeodesic, InverseFlindersPeakToBuninyong)
{
	double const points[]{ kFlindersPeakLatitude, kFlindersPeakLongitude, kBuninyongLatitude, kBuninyongLongitude };
	double distance{}, azimuth{};
	ASSERT_EQ(CRSKIT_OK, crskit_geodesic_inverse(kGrs80SemiMajorAxis, kGrs80Flattening, points, &distance, &azimuth, 1, nullptr)) << LastErrorMessage();
	EXPECT_NEAR(kDistance, distance, 1e-3);
	EXPECT_NEAR(kAzimuthDegrees, azimuth, 0.01 / 3600.0);
}

TEST(CApiGeodesic, DirectFlindersPeakToBuninyong)
{
	double const start[]{ kFlindersPeakLatitude, kFlindersPeakLongitude, kAzimuthDegrees };
	double const distances[]{ kDistance };
	double end[2]{};
	ASSERT_EQ(CRSKIT_OK, crskit_geodesic_direct(kGrs80SemiMajorAxis, kGrs80Flattening, start, distances, end, 1, nullptr)) << LastErrorMessage();
	EXPECT_NEAR(kBuninyongLatitude, end[0], 1e-4 / 3600.0);
	EXPECT_NEAR(kBuninyongLongitude, end[1], 1e-4 / 3600.0);
}

TEST(CApiGeodesic, InverseThenDirectReturnsTheSecondPoint)
{
	double const points[]{ 40.0, -3.0, 43.0, 2.0, 10.0, 170.0, -10.0, -170.0, 0.0, 0.0, 0.0, 0.0 };
	double distances[3]{}, azimuths[3]{};
	ASSERT_EQ(CRSKIT_OK, crskit_geodesic_inverse(kGrs80SemiMajorAxis, kGrs80Flattening, points, distances, azimuths, 3, nullptr));
	EXPECT_EQ(0.0, distances[2]);

	double const starts[]{ 40.0, -3.0, azimuths[0], 10.0, 170.0, azimuths[1] };
	double ends[4]{};
	ASSERT_EQ(CRSKIT_OK, crskit_geodesic_direct(kGrs80SemiMajorAxis, kGrs80Flattening, starts, distances, ends, 2, nullptr));
	EXPECT_NEAR(43.0, ends[0], 1e-9);
	EXPECT_NEAR(2.0, ends[1], 1e-9);
	EXPECT_NEAR(-10.0, ends[2], 1e-9);
	EXPECT_NEAR(190.0, ends[3], 1e-9);  // not reduced to [-180, 180]
}

TEST(CApiGeodesic, InvalidEllipsoidAndInvalidPoints)
{
	double const points[]{ 40.0, -3.0, 43.0, 2.0, 91.0, 0.0, 0.0, 0.0 };
	double distances[2]{}, azimuths[2]{};
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_geodesic_inverse(0.0, kGrs80Flattening, points, distances, azimuths, 2, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_geodesic_inverse(kGrs80SemiMajorAxis, 1.0, points, distances, azimuths, 2, nullptr));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_geodesic_inverse(kGrs80SemiMajorAxis, -0.1, points, distances, azimuths, 2, nullptr));

	int32_t status[2]{};
	ASSERT_EQ(CRSKIT_SOME_POINTS_FAILED, crskit_geodesic_inverse(kGrs80SemiMajorAxis, kGrs80Flattening, points, distances, azimuths, 2, status));
	EXPECT_EQ(CRSKIT_OK, status[0]);
	EXPECT_EQ(CRSKIT_E_COORDINATE_OUTSIDE_DOMAIN, status[1]);
	EXPECT_TRUE(std::isnan(distances[1]));
	EXPECT_TRUE(std::isnan(azimuths[1]));

	double const start[]{ 40.0, -3.0, 45.0 };
	double const distance[]{ 1000.0 };
	double end[2]{};
	double sameArray[3]{ 40.0, -3.0, 45.0 };
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_geodesic_direct(kGrs80SemiMajorAxis, kGrs80Flattening, sameArray, distance, sameArray, 1, nullptr));
	double const infiniteDistance[]{ INFINITY };
	EXPECT_EQ(CRSKIT_SOME_POINTS_FAILED, crskit_geodesic_direct(kGrs80SemiMajorAxis, kGrs80Flattening, start, infiniteDistance, end, 1, nullptr));
}
