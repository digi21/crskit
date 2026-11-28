#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "crskit_c.h"

namespace CrsKitCTests
{
	// Statuses recorded by main() before and during crskit_initialize, checked by TestLibrary.cpp.
	struct InitializationResults
	{
		crskit_status createBeforeInitialize{};
		bool crsIsNullAfterCreateBeforeInitialize{};
		crskit_status epsgVersionBeforeInitialize{};
		crskit_status geodesicBeforeInitialize{};
		crskit_status ntv2LoadBeforeInitialize{};
		crskit_status initializeWithMissingDatabase{};
		std::string initializeWithMissingDatabaseMessage;
		crskit_status initializeWithNullPathWithoutEnvironment{};
		crskit_status initializeWithEnvironmentPriority{};
		crskit_status secondInitialize{};
	};

	auto GetInitializationResults() -> InitializationResults const&;

	// Directory without grid files given to crskit_initialize, UTF-8 with a trailing separator.
	auto GetEmptyGridDirectoryPath() -> std::string const&;

	struct CrsDeleter { void operator()(crskit_crs* crs) const noexcept { crskit_crs_release(crs); } };
	struct TransformationDeleter { void operator()(crskit_transformation* transformation) const noexcept { crskit_transformation_release(transformation); } };
	struct GridDeleter { void operator()(crskit_ntv2_grid* grid) const noexcept { crskit_ntv2_grid_release(grid); } };

	using Crs = std::unique_ptr<crskit_crs, CrsDeleter>;
	using Transformation = std::unique_ptr<crskit_transformation, TransformationDeleter>;
	using Grid = std::unique_ptr<crskit_ntv2_grid, GridDeleter>;

	// Last error message of the calling thread.
	inline auto LastErrorMessage() -> std::string
	{
		std::size_t required{};
		if (CRSKIT_E_BUFFER_TOO_SMALL != crskit_get_last_error_message(nullptr, 0, &required) || 0 == required)
			return {};
		std::string message(required, '\0');
		if (CRSKIT_OK != crskit_get_last_error_message(message.data(), message.size(), &required))
			return {};
		message.resize(required - 1);
		return message;
	}

	inline auto CreateFromEpsg(int32_t code) -> Crs
	{
		crskit_crs* crs{};
		auto const status = crskit_crs_create_from_epsg(code, &crs);
		EXPECT_EQ(CRSKIT_OK, status) << code << ": " << LastErrorMessage();
		return Crs{ crs };
	}

	inline auto CreateTransformation(crskit_crs const* source, crskit_crs const* target, int32_t operationCode) -> Transformation
	{
		crskit_transformation* transformation{};
		auto const status = crskit_transformation_create(source, target, operationCode, &transformation);
		EXPECT_EQ(CRSKIT_OK, status) << LastErrorMessage();
		return Transformation{ transformation };
	}

	inline auto CrsName(crskit_crs const* crs) -> std::string
	{
		std::size_t required{};
		(void)crskit_crs_get_name(crs, nullptr, 0, &required);
		std::string name(required, '\0');
		if (CRSKIT_OK != crskit_crs_get_name(crs, name.data(), name.size(), &required))
			return {};
		name.resize(required - 1);
		return name;
	}

	inline auto CrsInfo(crskit_crs const* crs) -> crskit_crs_info
	{
		crskit_crs_info info{};
		info.struct_size = sizeof(info);
		EXPECT_EQ(CRSKIT_OK, crskit_crs_get_info(crs, &info)) << LastErrorMessage();
		return info;
	}

	inline auto TransformationInfo(crskit_transformation const* transformation) -> crskit_transformation_info
	{
		crskit_transformation_info info{};
		info.struct_size = sizeof(info);
		EXPECT_EQ(CRSKIT_OK, crskit_transformation_get_info(transformation, &info)) << LastErrorMessage();
		return info;
	}

	// Well-Known Text version 2 (WKT 2) for a compound coordinate reference system (CRS) combining "ETRS89 / UTM zone 30N"
	// (easting, northing) and "Alicante height".
	inline auto CompoundProjectedAndVerticalWkt2() -> std::string
	{
		return "COMPOUNDCRS[\"ETRS89 / UTM zone 30N + Alicante height\","
			"PROJCRS[\"ETRS89 / UTM zone 30N\",BASEGEOGCRS[\"ETRS89\",ENSEMBLE[\"ETRS89 ensemble\",MEMBER[\"ETRF2000\"],"
			"ELLIPSOID[\"GRS 1980\",6378137,298.257222101,LENGTHUNIT[\"metre\",1]],ENSEMBLEACCURACY[0.1]],"
			"PRIMEM[\"Greenwich\",0,ANGLEUNIT[\"degree\",0.0174532925199433]],ID[\"EPSG\",4258]],"
			"CONVERSION[\"UTM zone 30N\",METHOD[\"Transverse Mercator\",ID[\"EPSG\",9807]],"
			"PARAMETER[\"Latitude of natural origin\",0,ANGLEUNIT[\"degree\",0.0174532925199433]],"
			"PARAMETER[\"Longitude of natural origin\",-3,ANGLEUNIT[\"degree\",0.0174532925199433]],"
			"PARAMETER[\"Scale factor at natural origin\",0.9996,SCALEUNIT[\"unity\",1]],"
			"PARAMETER[\"False easting\",500000,LENGTHUNIT[\"metre\",1]],"
			"PARAMETER[\"False northing\",0,LENGTHUNIT[\"metre\",1]]],"
			"CS[Cartesian,2],AXIS[\"easting (E)\",east,ORDER[1],LENGTHUNIT[\"metre\",1]],AXIS[\"northing (N)\",north,ORDER[2],LENGTHUNIT[\"metre\",1]]],"
			"VERTCRS[\"Alicante height\",VDATUM[\"Alicante height\"],CS[vertical,1],AXIS[\"gravity-related height (H)\",up,LENGTHUNIT[\"metre\",1]]]]";
	}

	// Geographic CRS with an unknown datum and the given ellipsoid.
	inline auto CreateGeographicFromEllipsoid(char const* name, double semiMajorAxis, double inverseFlattening) -> Crs
	{
		crskit_crs* crs{};
		EXPECT_EQ(CRSKIT_OK, crskit_crs_create_geographic_from_ellipsoid(name, semiMajorAxis, inverseFlattening, &crs)) << LastErrorMessage();
		return Crs{ crs };
	}

	inline auto CreateProjected(crskit_crs const* geographic, crskit_projection_parameters parameters) -> Crs
	{
		crskit_crs* crs{};
		parameters.struct_size = sizeof(parameters);
		EXPECT_EQ(CRSKIT_OK, crskit_crs_create_projected("Test projected CRS", geographic, &parameters, &crs)) << LastErrorMessage();
		return Crs{ crs };
	}
}
