/* CrsKit C API. Apache-2.0.
   All strings are UTF-8 and NUL-terminated. Unless a function documents otherwise, angles are in degrees and lengths are
   in metres. crskit_transformation_transform uses the units of its source and target CRSs.

   Conventions:
   - Every function except crskit_abi_version and the *_release functions returns a crskit_status. A negative status is an
     error: the message of the error is kept per thread and crskit_get_last_error_message reads it. A call that returns
     CRSKIT_OK does not change it.
   - Output strings: the caller passes buffer and buffer_size; the function writes the size needed, NUL included, to
     *required_size. When buffer_size < *required_size the function returns CRSKIT_E_BUFFER_TOO_SMALL and does not write to
     buffer. buffer may be NULL when buffer_size is 0.
   - Structures: every structure starts with struct_size, which the caller sets before the call. The minimum size of a
     structure is its size in the application binary interface (ABI) version that introduced it, sizeof(the structure) of
     this header: ABI 1.0, 1.1 for crskit_catalog_entry, or 1.2 for crskit_transformation_options. A struct_size below it makes the function return
     CRSKIT_E_INVALID_ARGUMENT, without writing to the structure. A later minor version appends fields at the end
     of a structure and does not change or move the existing ones. A client compiled with a later header sets struct_size
     to its larger sizeof.
       Output structures (crskit_crs_info, crskit_operation_info, crskit_transformation_info, crskit_ntv2_grid_info,
     crskit_catalog_entry, and crskit_projection_parameters in crskit_crs_get_projection_parameters): the function writes
     only the first min(struct_size, sizeof(the structure in the library)) bytes and then sets struct_size to the number of
     bytes it wrote, so a client with a larger structure learns which of its fields were filled; the bytes after them are not
     modified. In crskit_list_operations and crskit_catalog_list, the stride between items is the struct_size of the first
     item as given by the caller, a multiple of the alignment of the structure; the function writes each item as above,
     sets the struct_size of each item to the bytes it wrote there, and never writes beyond the stride of an item.
       Input structures (crskit_projection_parameters in crskit_crs_create_projected, crskit_ntv2_limits,
     crskit_transformation_options): the function
     reads only the first min(struct_size, sizeof(the structure in the library)) bytes and ignores the bytes after them. A
     field that a later version adds and that lies beyond struct_size takes its default value, which that version documents.
   - Handles: on CRSKIT_OK, each *_create* function assigns a caller-owned handle to its output parameter. Release the
     handle with the matching *_release function, which accepts NULL.
   - Batches: the coordinate functions process every point. A point that fails receives NaN in its output coordinates and,
     when point_status is not NULL, its status in point_status[i]. The function returns CRSKIT_OK when every point succeeds
     and CRSKIT_SOME_POINTS_FAILED otherwise; the last error message then names the first point that failed. Input and output
     may be the same array when they have the same number of values per point. A non-finite input or output coordinate fails
     the point with CRSKIT_E_COORDINATE_OUTSIDE_DOMAIN.
   - Threads: the coordinate functions (crskit_projection_*, crskit_geodetic_to_geocentric, crskit_geocentric_to_geodetic,
     crskit_transformation_transform, crskit_ntv2_grid_apply, crskit_geodesic_*) and the functions that only read a handle
     (crskit_*_get_info, crskit_crs_get_name, crskit_crs_get_projection_parameters) take no lock and can run at the same time on the same handle from several
     threads. Each thread provides separate storage for outputs. Coordinate calls also use separate point_status arrays when
     point_status is not NULL. The library mutex serialises handle creation, non-NULL handle release, WKT generation, CRS
     equivalence checks, initialisation and EPSG database queries. A handle must not be released while another call uses it. */
#ifndef CRSKIT_C_H
#define CRSKIT_C_H

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#  if defined(CRSKIT_C_BUILDING)
#    define CRSKIT_C_API __declspec(dllexport)
#  else
#    define CRSKIT_C_API __declspec(dllimport)
#  endif
#else
#  if defined(CRSKIT_C_BUILDING)
#    define CRSKIT_C_API __attribute__((visibility("default")))
#  else
#    define CRSKIT_C_API
#  endif
#endif

#ifdef __cplusplus
#  define CRSKIT_C_NOEXCEPT noexcept
extern "C" {
#else
#  define CRSKIT_C_NOEXCEPT
#endif

#define CRSKIT_C_ABI_VERSION_MAJOR 1
#define CRSKIT_C_ABI_VERSION_MINOR 2

/* ---- Status codes ---------------------------------------------------------------------------------------------------- */
typedef int32_t crskit_status;
#define CRSKIT_OK                              0
#define CRSKIT_SOME_POINTS_FAILED              1   /* batch call: see point_status */
#define CRSKIT_E_INVALID_ARGUMENT             -1   /* NULL pointer, wrong struct_size, zone outside 1..60 ... */
#define CRSKIT_E_NOT_INITIALIZED              -2
#define CRSKIT_E_ALREADY_INITIALIZED          -3
#define CRSKIT_E_BUFFER_TOO_SMALL             -4
#define CRSKIT_E_OUT_OF_MEMORY                -5
#define CRSKIT_E_AUTHORITY_CODE_NOT_FOUND    -10   /* AuthorityCodeNotFoundException */
#define CRSKIT_E_WKT_PARSE                   -11   /* WktParseException */
#define CRSKIT_E_TRANSFORMATION_NOT_FOUND    -12   /* TransformationNotFoundException */
#define CRSKIT_E_MULTIPLE_TRANSFORMATIONS    -13   /* MultipleTransformationsFoundException: pass an operation code */
#define CRSKIT_E_OPERATION_NOT_APPLICABLE    -14   /* the operation code is not one that the transformation from source to target can use */
#define CRSKIT_E_DIMENSION_MISMATCH          -15   /* DimensionMismatchException */
#define CRSKIT_E_COORDINATE_OUTSIDE_DOMAIN   -16   /* CoordinateOutsideDomainException, non-finite coordinate */
#define CRSKIT_E_GRID_FILE_NOT_FOUND         -17   /* GridFileNotFoundException */
#define CRSKIT_E_UNSUPPORTED_FORMAT          -18   /* UnsupportedFormatException, malformed NTv2 header */
#define CRSKIT_E_NOT_SUPPORTED               -19   /* OperationNotSupportedException (point scale factor and meridian convergence), unsupported projection */
#define CRSKIT_E_LIMIT_EXCEEDED              -20   /* NTv2 grid above crskit_ntv2_limits */
#define CRSKIT_E_INTERNAL                    -99   /* any other exception */

/* ---- Opaque handles -------------------------------------------------------------------------------------------------- */
typedef struct crskit_crs crskit_crs;
typedef struct crskit_transformation crskit_transformation;
typedef struct crskit_ntv2_grid crskit_ntv2_grid;

/* ---- Library --------------------------------------------------------------------------------------------------------- */
/* (CRSKIT_C_ABI_VERSION_MAJOR << 16) | CRSKIT_C_ABI_VERSION_MINOR of the library. */
CRSKIT_C_API uint32_t crskit_abi_version(void) CRSKIT_C_NOEXCEPT;
/* Version of crskit compiled into the library, such as "0.8.3". */
CRSKIT_C_API crskit_status crskit_get_library_version(char* buffer, size_t buffer_size, size_t* required_size) CRSKIT_C_NOEXCEPT;
/* Opens the EPSG SQLite database read-only and sets the directory where grid files are looked up (when
   grid_directory_path is NULL, grid files are looked up in the directory containing the EPSG database). When the
   environment variable DIGI21_EPSG_SQLITE is set and not empty, its value replaces epsg_database_path, which may then be
   NULL. Call once, before the functions that use the database: crskit_get_epsg_version, crskit_crs_*,
   crskit_find_geographic_crs_by_ellipsoid, crskit_catalog_*, crskit_list_operations, crskit_operation_*,
   crskit_transformation_create and crskit_transformation_create_with_options.
   Those functions return CRSKIT_E_NOT_INITIALIZED before a successful call. A call after a successful one returns
   CRSKIT_E_ALREADY_INITIALIZED; a failed call can be repeated. */
CRSKIT_C_API crskit_status crskit_initialize(const char* epsg_database_path, const char* grid_directory_path) CRSKIT_C_NOEXCEPT;
/* EPSG Geodetic Parameter Dataset version of the database, such as "12.057"; empty when the database does not record it. */
CRSKIT_C_API crskit_status crskit_get_epsg_version(char* buffer, size_t buffer_size, size_t* required_size) CRSKIT_C_NOEXCEPT;
/* Message of the last call that returned a status other than CRSKIT_OK on the calling thread; empty when there is none.
   This function does not change the last error, not even when it returns CRSKIT_E_BUFFER_TOO_SMALL. */
CRSKIT_C_API crskit_status crskit_get_last_error_message(char* buffer, size_t buffer_size, size_t* required_size) CRSKIT_C_NOEXCEPT;

/* ---- Coordinate reference systems ------------------------------------------------------------------------------------- */
#define CRSKIT_CRS_KIND_GEOGRAPHIC_2D  1
#define CRSKIT_CRS_KIND_GEOGRAPHIC_3D  2
#define CRSKIT_CRS_KIND_PROJECTED      3
#define CRSKIT_CRS_KIND_GEOCENTRIC     4
#define CRSKIT_CRS_KIND_VERTICAL       5
#define CRSKIT_CRS_KIND_COMPOUND       6
#define CRSKIT_CRS_KIND_OTHER         99

typedef struct crskit_crs_info {
    uint32_t struct_size;                 /* output: see Structures; at least sizeof(crskit_crs_info) of ABI 1.0 */
    int32_t  kind;                        /* CRSKIT_CRS_KIND_* */
    int32_t  dimension;
    int32_t  epsg_code;                   /* 0 when the CRS has no EPSG code */
    int32_t  geographic_epsg_code;        /* EPSG code of the geographic 2D CRS of the same datum; 0 when there is none */
    int32_t  first_axis_is_latitude;      /* geographic CRS: 1 for (latitude, longitude) axis order; 0 otherwise */
    double   semi_major_axis;             /* metres; 0 when the CRS has no ellipsoid */
    double   inverse_flattening;          /* 0 for a sphere and when the CRS has no ellipsoid */
    double   eccentricity_squared;        /* 0 for a sphere and when the CRS has no ellipsoid */
} crskit_crs_info;

#define CRSKIT_METHOD_TRANSVERSE_MERCATOR  9807
#define CRSKIT_METHOD_LCC_1SP              9801
#define CRSKIT_METHOD_LCC_2SP              9802
#define CRSKIT_METHOD_MERCATOR_1SP         9804
#define CRSKIT_METHOD_POLAR_STEREOGRAPHIC_A  9810   /* crskit_crs_get_projection_parameters only */
#define CRSKIT_METHOD_POLAR_STEREOGRAPHIC_B  9829   /* crskit_crs_get_projection_parameters only */

/* Angles in degrees; longitudes from the prime meridian of the base geographic CRS. The numbers in the field comments are EPSG parameter codes; each field comment lists the projection methods (EPSG method codes) that use the field.
   crskit_crs_create_projected accepts 9807, 9801, 9802 and 9804. */
typedef struct crskit_projection_parameters {
    uint32_t struct_size;
    int32_t  method_epsg_code;            /* CRSKIT_METHOD_* */
    double   latitude_of_origin;          /* 9807, 9801, 9804 and 9810: 8801; 9802: latitude of false origin, 8821;
                                             9829: 90 or -90, the pole on the side of the standard parallel (EPSG Guidance Note 7-2, section 3.6.1.2) */
    double   central_meridian;            /* 8802; 9802: longitude of false origin, 8822; 9829: longitude of origin, 8833 */
    double   standard_parallel_1;         /* 9802: 8823; 9829: latitude of standard parallel, 8832 */
    double   standard_parallel_2;         /* 9802 only: 8824 */
    double   scale_factor;                /* 8805; ignored by 9802; 9829: point scale factor at the pole computed from 8832 (EPSG Guidance Note 7-2, section 3.6.1.2) */
    double   false_easting;               /* 8806; 9802: 8826 */
    double   false_northing;              /* 8807; 9802: 8827 */
} crskit_projection_parameters;

/* Values of wkt_version in crskit_crs_get_wkt (CrsKit::WktVersion). */
#define CRSKIT_WKT1                       0   /* OGC 01-009 */
#define CRSKIT_WKT1_ESRI                  1   /* ESRI WKT 1 without the EPSG code */
#define CRSKIT_WKT1_ESRI_WITH_EPSG_CODE   2   /* ESRI WKT 1 with the EPSG code */
#define CRSKIT_WKT2_2015                  3   /* ISO 19162:2015 */
#define CRSKIT_WKT2_2019                  4   /* ISO 19162:2019 */

CRSKIT_C_API crskit_status crskit_crs_create_from_epsg(int32_t epsg_code, crskit_crs** crs) CRSKIT_C_NOEXCEPT;
CRSKIT_C_API crskit_status crskit_crs_create_from_wkt(const char* wkt, crskit_crs** crs) CRSKIT_C_NOEXCEPT;
/* Geographic 2D CRS with an unknown datum, Greenwich prime meridian, degrees, (latitude, longitude). Cannot be used for datum
   changes. inverse_flattening 0 gives a sphere. name must be valid UTF-8 and must not contain the character '"'; otherwise
   the function returns CRSKIT_E_INVALID_ARGUMENT. */
CRSKIT_C_API crskit_status crskit_crs_create_geographic_from_ellipsoid(const char* name, double semi_major_axis, double inverse_flattening, crskit_crs** crs) CRSKIT_C_NOEXCEPT;
/* Geocentric CRS of the datum of a geographic, projected or geocentric CRS: the first non-deprecated EPSG geocentric CRS of
   that datum (EPSG 4936 for ETRS89), or a CRS without code (ED50, which has none in EPSG). */
CRSKIT_C_API crskit_status crskit_crs_create_geocentric(const crskit_crs* base_crs, crskit_crs** crs) CRSKIT_C_NOEXCEPT;
/* UTM zone 1..60 on a geographic 2D CRS; south != 0 selects false northing 10 000 000 m. When the base CRS has an EPSG
   code, returns the non-deprecated EPSG projected CRS of conversion 16000+zone (16100+zone when south) on that base with the
   lowest code among those with axes (easting, northing); otherwise a CRS without code, axes (easting, northing), metres. */
CRSKIT_C_API crskit_status crskit_crs_create_utm(const crskit_crs* geographic, int32_t zone, int32_t south, crskit_crs** crs) CRSKIT_C_NOEXCEPT;
/* Projected CRS without code on a geographic 2D CRS, axes (easting, northing), metres. name has the same restrictions as in
   crskit_crs_create_geographic_from_ellipsoid. */
CRSKIT_C_API crskit_status crskit_crs_create_projected(const char* name, const crskit_crs* geographic, const crskit_projection_parameters* parameters, crskit_crs** crs) CRSKIT_C_NOEXCEPT;
CRSKIT_C_API crskit_status crskit_crs_get_info(const crskit_crs* crs, crskit_crs_info* info) CRSKIT_C_NOEXCEPT;
CRSKIT_C_API crskit_status crskit_crs_get_name(const crskit_crs* crs, char* buffer, size_t buffer_size, size_t* required_size) CRSKIT_C_NOEXCEPT;
/* wkt_version: CRSKIT_WKT1 ... CRSKIT_WKT2_2019. */
CRSKIT_C_API crskit_status crskit_crs_get_wkt(const crskit_crs* crs, int32_t wkt_version, char* buffer, size_t buffer_size, size_t* required_size) CRSKIT_C_NOEXCEPT;
/* CrsKit::CoordinateSystems::AreEquivalent: same datum, prime meridian, projection, parameters and units. *equivalent: 1 or 0. */
CRSKIT_C_API crskit_status crskit_crs_are_equivalent(const crskit_crs* first_crs, const crskit_crs* second_crs, int32_t* equivalent) CRSKIT_C_NOEXCEPT;
/* ABI 1.1. Method and parameters of the map projection of a projected CRS when the method is Transverse Mercator (9807),
   Lambert Conic Conformal 1SP (9801) or 2SP (9802), Mercator variant A (9804) or Polar Stereographic variant A (9810) or
   B (9829); CRSKIT_E_NOT_SUPPORTED for any other method and CRSKIT_E_INVALID_ARGUMENT when the CRS is not projected.
   parameters is an output structure; lengths in metres; the fields that the method does not use are 0. The values of a CRS
   created from its EPSG code are converted from the units of the database: an angle can differ from its decimal value by
   about 1e-13 degrees (-2.9999999999999973 for -3). */
CRSKIT_C_API crskit_status crskit_crs_get_projection_parameters(const crskit_crs* projected, crskit_projection_parameters* parameters) CRSKIT_C_NOEXCEPT;
CRSKIT_C_API void crskit_crs_release(crskit_crs* crs) CRSKIT_C_NOEXCEPT;

/* EPSG codes of the non-deprecated geographic 2D CRSs whose ellipsoid satisfies |a - semi_major_axis| <=
   semi_major_axis_tolerance_metres and |e2 - eccentricity_squared| <= eccentricity_squared_tolerance (a in metres), sorted by
   code. Writes min(count, capacity) codes; *count receives the total. epsg_codes may be NULL when capacity is 0. */
CRSKIT_C_API crskit_status crskit_find_geographic_crs_by_ellipsoid(double semi_major_axis, double eccentricity_squared,
    double semi_major_axis_tolerance_metres, double eccentricity_squared_tolerance, int32_t* epsg_codes, size_t capacity, size_t* count) CRSKIT_C_NOEXCEPT;

/* ---- EPSG catalogue (ABI 1.1) ------------------------------------------------------------------------------------------- */
typedef struct crskit_catalog_entry {
    uint32_t struct_size;                 /* output: see Structures; at least sizeof(crskit_catalog_entry) of ABI 1.1 */
    int32_t  epsg_code;
    int32_t  kind;                        /* CRSKIT_CRS_KIND_* */
    int32_t  geographic_epsg_code;        /* geographic 2D CRS of the same datum, as geographic_epsg_code of crskit_crs_info;
                                             0 when there is none */
    int32_t  method_epsg_code;            /* projected CRS: EPSG code of the projection method; 0 otherwise */
    int32_t  is_deprecated;
    int32_t  has_two_axes_in_metres;      /* projected CRS: 1 when the coordinate system has 2 axes, both in metres */
    int32_t  axes_are_east_north;         /* projected CRS: 1 when the coordinate system has 2 axes, east and north in that order */
    int32_t  supports_point_scale_factor_and_convergence; /* projected CRS: 1 when crskit_projection_get_point_scale_factor_and_convergence
                                             computes the point scale factor and meridian convergence for the method, with a formula or numerically */
    double   south_latitude, north_latitude, west_longitude, east_longitude;  /* degrees, extent of the usage of the CRS with
                                             the lowest EPSG usage code; NaN when the CRS has no usage or a bound is missing */
} crskit_catalog_entry;

/* Every CRS of the kind in the EPSG database, deprecated ones included, sorted by code. kind: CRSKIT_CRS_KIND_GEOGRAPHIC_2D
   ... CRSKIT_CRS_KIND_COMPOUND. Writes min(count, capacity) entries; *count receives the total. entries may be NULL when
   capacity is 0; otherwise entries[0].struct_size gives the stride between entries; see Structures. */
CRSKIT_C_API crskit_status crskit_catalog_list(int32_t kind, crskit_catalog_entry* entries, size_t capacity, size_t* count) CRSKIT_C_NOEXCEPT;
/* Name of the CRS in the EPSG database; CRSKIT_E_AUTHORITY_CODE_NOT_FOUND when the database has no CRS with that code. */
CRSKIT_C_API crskit_status crskit_catalog_get_name(int32_t epsg_code, char* buffer, size_t buffer_size, size_t* required_size) CRSKIT_C_NOEXCEPT;
/* Description of the extent of the usage of the CRS with the lowest EPSG usage code; empty when the CRS has no usage;
   CRSKIT_E_AUTHORITY_CODE_NOT_FOUND when the database has no CRS with that code. */
CRSKIT_C_API crskit_status crskit_catalog_get_area_of_use(int32_t epsg_code, char* buffer, size_t buffer_size, size_t* required_size) CRSKIT_C_NOEXCEPT;

/* ---- Map projection of a projected CRS ------------------------------------------------------------------------------------
   Fixed axis order: (latitude, longitude) in degrees, longitude east of Greenwich, and (easting, northing) in metres, whatever
   the axes and units of the CRS. The projection functions return CRSKIT_E_NOT_SUPPORTED for a projection method that
   crskit does not implement as a map projection with easting and northing outputs (south- or west-orientated methods, Krovak). */
CRSKIT_C_API crskit_status crskit_projection_forward(const crskit_crs* projected, const double* latitude_longitude,
    double* easting_northing, size_t point_count, int32_t* point_status) CRSKIT_C_NOEXCEPT;
CRSKIT_C_API crskit_status crskit_projection_inverse(const crskit_crs* projected, const double* easting_northing,
    double* latitude_longitude, size_t point_count, int32_t* point_status) CRSKIT_C_NOEXCEPT;
/* *supported: 1 when crskit_projection_get_point_scale_factor_and_convergence is implemented for the projection of the CRS,
   0 otherwise. */
CRSKIT_C_API crskit_status crskit_projection_get_point_scale_factor_and_convergence_support(const crskit_crs* projected, int32_t* supported) CRSKIT_C_NOEXCEPT;
/* Computes the point scale factor (dimensionless) and meridian convergence (degrees, measured clockwise from true north to
   grid north) at geographic points (latitude, longitude east of Greenwich). Returns CRSKIT_E_NOT_SUPPORTED when the
   projection does not implement point scale factor and meridian convergence. Methods 9807, 9801, 9802, 9804 and 9805 use
   formulas. Since ABI 1.1, methods 9824, 9808, 1102, 9826, 1051, 9803, 9809, 9810, 9829, 9830, 9812 and 9815 also use
   formulas, and Krovak (9819, 1041), Laborde Oblique Mercator (9813) and New Zealand Map Grid (9811) use central
   differences of the projection. A point whose scale factor or convergence is not finite, or whose scale factor is not
   positive, fails with CRSKIT_E_COORDINATE_OUTSIDE_DOMAIN. A point less than 2e-6 radians from a pole, or a latitude
   beyond a pole, also fails with CRSKIT_E_COORDINATE_OUTSIDE_DOMAIN for every method except 9807, 9808 and 9824 (Transverse Mercator, whose formula is
   valid at the pole) and 9810, 9829 and 9830 (at the projection pole, the point scale factor equals the scale factor at the natural origin;
   a latitude beyond a pole fails). For the central differences, a point where the scales along the meridian and the parallel differ by more than 1e-8 times the scale along
   the meridian, or where their images are not orthogonal, fails with CRSKIT_E_NOT_SUPPORTED. */
CRSKIT_C_API crskit_status crskit_projection_get_point_scale_factor_and_convergence(const crskit_crs* projected, const double* latitude_longitude,
    double* scale_factors, double* convergences, size_t point_count, int32_t* point_status) CRSKIT_C_NOEXCEPT;

/* ---- Geocentric conversion on the ellipsoid of a geographic, projected or geocentric CRS ----------------------------------
   Geodetic coordinates: latitude and longitude in degrees, longitude east of Greenwich, and ellipsoidal height in metres.
   Geocentric coordinates: X, Y and Z in metres. */
CRSKIT_C_API crskit_status crskit_geodetic_to_geocentric(const crskit_crs* base_crs, const double* latitude_longitude_height,
    double* xyz, size_t point_count, int32_t* point_status) CRSKIT_C_NOEXCEPT;
CRSKIT_C_API crskit_status crskit_geocentric_to_geodetic(const crskit_crs* base_crs, const double* xyz,
    double* latitude_longitude_height, size_t point_count, int32_t* point_status) CRSKIT_C_NOEXCEPT;

/* ---- Transformations between CRSs ------------------------------------------------------------------------------------------ */
typedef struct crskit_operation_info {
    uint32_t struct_size;
    int32_t  epsg_code;
    int32_t  method_epsg_code;
    int32_t  grid_files_missing;          /* 1 when CrsKit::GetMissingGridFiles is not empty */
    double   accuracy;                    /* metres; NaN when EPSG states none */
    double   south_latitude, north_latitude, west_longitude, east_longitude;  /* NaN when the extent has no bounds */
} crskit_operation_info;

/* Non-deprecated EPSG transformations from the geographic 2D CRS of the datum of source to that of target whose method crskit
   implements; when none of them is implemented, those from target to source whose method crskit implements; the candidates
   that crskit_transformation_create chooses from. When no operation in either direction is implemented, the operations of the
   first direction that has any, which crskit_transformation_create cannot create. The list does not show the operations
   catalogued on geocentric CRSs or on the geographic 2D CRS of the datum of a CRS that has no operation of its own.
   Writes
   min(count, capacity) items; *count receives the total. operations may be NULL when capacity is 0; otherwise
   operations[0].struct_size gives the stride between items; see Structures. */
CRSKIT_C_API crskit_status crskit_list_operations(const crskit_crs* source, const crskit_crs* target,
    crskit_operation_info* operations, size_t capacity, size_t* count) CRSKIT_C_NOEXCEPT;
CRSKIT_C_API crskit_status crskit_operation_get_name(int32_t operation_epsg_code, char* buffer, size_t buffer_size, size_t* required_size) CRSKIT_C_NOEXCEPT;
/* Name of the extent of the operation; empty when the operation has no extent. */
CRSKIT_C_API crskit_status crskit_operation_get_area_of_use_name(int32_t operation_epsg_code, char* buffer, size_t buffer_size, size_t* required_size) CRSKIT_C_NOEXCEPT;
/* operation_epsg_code 0: the only candidate, or CRSKIT_E_MULTIPLE_TRANSFORMATIONS when there are several.
   crskit_transformation_create returns CRSKIT_E_OPERATION_NOT_APPLICABLE when operation_epsg_code is neither offered for
   selection among the operations of the two CRSs nor the code of the operation that operation_epsg_code 0 uses; that last code
   is accepted even when crskit_list_operations does not list it. */
CRSKIT_C_API crskit_status crskit_transformation_create(const crskit_crs* source, const crskit_crs* target,
    int32_t operation_epsg_code, crskit_transformation** transformation) CRSKIT_C_NOEXCEPT;

/* ABI 1.2. Input structure of crskit_transformation_create_with_options; see Structures. */
typedef struct crskit_transformation_options {
    uint32_t struct_size;                 /* input: at least sizeof(crskit_transformation_options) of ABI 1.2 */
    int32_t  operation_epsg_code;         /* as in crskit_transformation_create */
    int32_t  trim_output_to_target_dimension; /* 0: a transformation to a vertical CRS, or from a geocentric or vertical CRS to
                                             a 2D CRS, returns 3 values per point, as crskit_transformation_create. Not 0: it
                                             returns as many values as the target CRS has dimensions; to a vertical CRS only the
                                             height, and crskit_transformation_create_inverse returns CRSKIT_E_NOT_SUPPORTED;
                                             to a 2D CRS the first two values, and the inverse inserts an ellipsoidal height of
                                             0 metres. */
} crskit_transformation_options;

/* ABI 1.2. crskit_transformation_create with options; options NULL gives the same result as crskit_transformation_create
   with operation_epsg_code 0. */
CRSKIT_C_API crskit_status crskit_transformation_create_with_options(const crskit_crs* source, const crskit_crs* target,
    const crskit_transformation_options* options, crskit_transformation** transformation) CRSKIT_C_NOEXCEPT;

typedef struct crskit_transformation_info {
    uint32_t struct_size;
    int32_t  source_dimension;
    int32_t  target_dimension;
    int32_t  operation_epsg_code;         /* 0 when the transformation uses no EPSG transformation: a conversion only, or the
                                             null transformation between two realizations of the ETRS89 or WGS 84 datum
                                             ensemble that crskit uses when the catalogue has no operation between them */
    int32_t  is_identity;
    double   accuracy;                    /* metres: 0 for a conversion only; the accuracy of the EPSG operation; the sum of
                                             the accuracies of the steps of a chain, such as a datum shift followed by a geoid;
                                             the accuracy of the datum ensemble for the null transformation between two of its
                                             realizations. NaN when the accuracy of a step is unknown. */
} crskit_transformation_info;

CRSKIT_C_API crskit_status crskit_transformation_get_info(const crskit_transformation* transformation, crskit_transformation_info* info) CRSKIT_C_NOEXCEPT;
/* Coordinates in the axis order and units of each CRS, source_dimension (target_dimension) values per point. */
CRSKIT_C_API crskit_status crskit_transformation_transform(const crskit_transformation* transformation, const double* source_coordinates,
    double* target_coordinates, size_t point_count, int32_t* point_status) CRSKIT_C_NOEXCEPT;
CRSKIT_C_API crskit_status crskit_transformation_create_inverse(const crskit_transformation* transformation, crskit_transformation** inverse) CRSKIT_C_NOEXCEPT;
CRSKIT_C_API void crskit_transformation_release(crskit_transformation* transformation) CRSKIT_C_NOEXCEPT;

/* ---- Geodesic problems (Vincenty 1975; no initialisation needed); a in metres, f = flattening, 0 <= f < 1 --------------- */
/* Input: 4 values per point. Output: distance in metres and forward azimuth at the first point, in degrees from north. */
CRSKIT_C_API crskit_status crskit_geodesic_inverse(double semi_major_axis, double flattening, const double* latitude1_longitude1_latitude2_longitude2,
    double* distances, double* azimuths1, size_t point_count, int32_t* point_status) CRSKIT_C_NOEXCEPT;
/* Input: 3 values per point and one distance per point. Output: 2 values per point; the longitude is not reduced to [-180, 180]. */
CRSKIT_C_API crskit_status crskit_geodesic_direct(double semi_major_axis, double flattening, const double* latitude1_longitude1_azimuth1,
    const double* distances, double* latitude2_longitude2, size_t point_count, int32_t* point_status) CRSKIT_C_NOEXCEPT;

/* ---- NTv2 grids loaded by the caller (no initialisation needed) ------------------------------------------------------------- */
typedef struct crskit_ntv2_limits {
    uint32_t struct_size;
    int32_t  maximum_subgrid_count;       /* NUM_FILE; Topcal21Web: 1024 */
    int64_t  maximum_node_count;          /* sum of GS_COUNT */
} crskit_ntv2_limits;

typedef struct crskit_ntv2_grid_info {
    uint32_t struct_size;
    int32_t  subgrid_count;
    char     system_from[9];              /* SYSTEM_F, NUL-terminated, trailing blanks removed */
    char     system_to[9];                /* SYSTEM_T */
    double   south_latitude, north_latitude, west_longitude, east_longitude;  /* union of the subgrids, degrees, east positive */
} crskit_ntv2_grid_info;

/* bytes: the whole NTv2 file, little-endian; the grid keeps a copy. name: valid UTF-8, used in error messages only.
   limits may be NULL (no limits); negative limits are rejected. */
CRSKIT_C_API crskit_status crskit_ntv2_grid_load(const uint8_t* bytes, size_t size, const char* name,
    const crskit_ntv2_limits* limits, crskit_ntv2_grid** grid) CRSKIT_C_NOEXCEPT;
CRSKIT_C_API crskit_status crskit_ntv2_grid_get_info(const crskit_ntv2_grid* grid, crskit_ntv2_grid_info* info) CRSKIT_C_NOEXCEPT;
/* (latitude, longitude east of Greenwich). inverse 0: from SYSTEM_F to SYSTEM_T; inverse != 0: from SYSTEM_T to SYSTEM_F
   (iterative, crskit Ntv2Grid::Inverse). */
CRSKIT_C_API crskit_status crskit_ntv2_grid_apply(const crskit_ntv2_grid* grid, int32_t inverse, const double* latitude_longitude_in,
    double* latitude_longitude_out, size_t point_count, int32_t* point_status) CRSKIT_C_NOEXCEPT;
CRSKIT_C_API void crskit_ntv2_grid_release(crskit_ntv2_grid* grid) CRSKIT_C_NOEXCEPT;

#ifdef __cplusplus
}
#endif
#endif
