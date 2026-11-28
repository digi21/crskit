/* Compiled as C11: crskit_c.h must be a valid C header. CApiLibrary.HeaderCompilesAsC calls these functions. */
#include "crskit_c.h"

uint32_t crskit_c_tests_abi_version_from_c(void);
size_t crskit_c_tests_crs_info_size_from_c(void);
crskit_status crskit_c_tests_geodesic_inverse_from_c(double* distance);

uint32_t crskit_c_tests_abi_version_from_c(void)
{
    return crskit_abi_version();
}

size_t crskit_c_tests_crs_info_size_from_c(void)
{
    return sizeof(crskit_crs_info);
}

crskit_status crskit_c_tests_geodesic_inverse_from_c(double* distance)
{
    const double points[4] = { 0.0, 0.0, 0.0, 1.0 };
    double azimuth = 0.0;
    return crskit_geodesic_inverse(6378137.0, 1.0 / 298.257223563, points, distance, &azimuth, 1, NULL);
}
