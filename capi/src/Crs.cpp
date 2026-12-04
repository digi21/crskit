#include "CApiInternal.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <vector>

#include "Mathematics/Angles.h"
#include "ExtensionManager.h"
#include "CoordinateTransformations/Algorithms/Geographic2D2Geocentric.h"
#include "CoordinateTransformations/Algorithms/TransverseMercator.h"
#include "CoordinateTransformations/Algorithms/LambertConformalConic1SP.h"
#include "CoordinateTransformations/Algorithms/LambertConformalConic2SP.h"
#include "CoordinateTransformations/Algorithms/Mercator1Sp.h"
#include "CoordinateTransformations/Algorithms/PolarStereographic.h"

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::CoordinateTransformations;
using namespace CrsKit::CoordinateTransformations::Algorithms;
using namespace CrsKit::CoordinateTransformations::Algorithms::MapProjections;
using namespace CrsKitC;

namespace
{
	auto HorizontalDatumOf(CoordinateSystem const& crs) -> std::shared_ptr<IHorizontalDatum>
	{
		if (auto const* projected = dynamic_cast<ProjectedCoordinateSystem const*>(&crs))
			return projected->GetGeographicCoordinateSystem()->GetHorizontalDatum();
		if (auto const* geographic = dynamic_cast<GeographicCoordinateSystem const*>(&crs))
			return geographic->GetHorizontalDatum();
		if (auto const* geocentric = dynamic_cast<GeocentricCoordinateSystem const*>(&crs))
			return geocentric->GetHorizontalDatum();
		if (auto const* compound = dynamic_cast<CompoundCoordinateSystem const*>(&crs))
			if (auto const head = std::dynamic_pointer_cast<CoordinateSystem>(compound->GetHeadCS()))
				return HorizontalDatumOf(*head);
		return nullptr;
	}

	auto PrimeMeridianOf(CoordinateSystem const& crs) -> std::optional<PrimeMeridian>
	{
		if (auto const* projected = dynamic_cast<ProjectedCoordinateSystem const*>(&crs))
			return projected->GetGeographicCoordinateSystem()->GetPrimeMeridian();
		if (auto const* geographic = dynamic_cast<GeographicCoordinateSystem const*>(&crs))
			return geographic->GetPrimeMeridian();
		if (auto const* geocentric = dynamic_cast<GeocentricCoordinateSystem const*>(&crs))
			return geocentric->GetPrimeMeridian();
		if (auto const* compound = dynamic_cast<CompoundCoordinateSystem const*>(&crs))
			if (auto const head = std::dynamic_pointer_cast<CoordinateSystem>(compound->GetHeadCS()))
				return PrimeMeridianOf(*head);
		return std::nullopt;
	}

	// Longitude of the prime meridian east of Greenwich in degrees, computed as CrsKit::CoordinateSystems::GetPointScaleFactorAndConvergence does.
	auto GetPrimeMeridianLongitudeDegrees(PrimeMeridian const& primeMeridian) -> double
	{
		return Math::RADIANS_TO_DEGREES(primeMeridian.GetLongitude() * primeMeridian.GetAngularUnit().GetRadiansPerUnit());
	}

	auto EpsgCodeOfDatum(IHorizontalDatum const& datum) -> int
	{
		auto const* info = dynamic_cast<IInfo const*>(&datum);
		return nullptr == info ? 0 : EpsgCodeOf(*info);
	}

	// EPSG code of the geographic 2D CRS of the datum of crs; 0 when there is none.
	auto GeographicEpsgCodeOf(LibraryState& state, CoordinateSystem const& crs) -> int
	{
		if (auto const* geographic = dynamic_cast<GeographicCoordinateSystem const*>(&crs))
		{
			if (auto const code = EpsgCodeOf(*geographic); 0 != code)
			{
				if (2 == geographic->GetDimension())
					return code;
				if (auto const code2D = state.provider->GetGeographic2DCrsCodeForGeographic3DCrs(code); 0 != code2D)
					return code2D;
			}
		}
		else if (auto const* projected = dynamic_cast<ProjectedCoordinateSystem const*>(&crs))
		{
			if (auto const base = std::dynamic_pointer_cast<CoordinateSystem>(projected->GetGeographicCoordinateSystem()))
				if (auto const code = GeographicEpsgCodeOf(state, *base); 0 != code)
					return code;
		}
		else if (auto const* compound = dynamic_cast<CompoundCoordinateSystem const*>(&crs))
		{
			if (auto const head = std::dynamic_pointer_cast<CoordinateSystem>(compound->GetHeadCS()))
				return GeographicEpsgCodeOf(state, *head);
		}

		auto const datum = HorizontalDatumOf(crs);
		if (nullptr == datum)
			return 0;
		auto const datumCode = EpsgCodeOfDatum(*datum);
		return 0 == datumCode ? 0 : GetCoordinateSystemAuthorityFactory()->GetCodeOfGeographic2DSystemAssociatedWithDatum(datumCode);
	}

	auto KindOf(CoordinateSystem const& crs) -> int32_t
	{
		if (dynamic_cast<GeographicCoordinateSystem const*>(&crs))
			return 3 == crs.GetDimension() ? CRSKIT_CRS_KIND_GEOGRAPHIC_3D : CRSKIT_CRS_KIND_GEOGRAPHIC_2D;
		if (dynamic_cast<ProjectedCoordinateSystem const*>(&crs))
			return CRSKIT_CRS_KIND_PROJECTED;
		if (dynamic_cast<GeocentricCoordinateSystem const*>(&crs))
			return CRSKIT_CRS_KIND_GEOCENTRIC;
		if (dynamic_cast<VerticalCoordinateSystem const*>(&crs))
			return CRSKIT_CRS_KIND_VERTICAL;
		if (dynamic_cast<CompoundCoordinateSystem const*>(&crs))
			return CRSKIT_CRS_KIND_COMPOUND;
		return CRSKIT_CRS_KIND_OTHER;
	}

	// Returns false for the listed projection methods, whose Geo2Proj output is not (easting, northing); returns true
	// otherwise.
	auto ReturnsEastingNorthing(std::string const& className) -> bool
	{
		for (auto const* name : { "Transverse_Mercator_South_Orientated", "Bonne_South_Orientated", "Lambert_Conformal_Conic_West_Orientated", "Krovak", "Krovak_Modified" })
			if (0 == compareNoCase(className.c_str(), name))
				return false;
		return true;
	}

	auto RequireCrs(crskit_crs const* handle, char const* name) -> CoordinateSystem const&
	{
		RequireNotNull(handle, name);
		return *handle->crs;
	}

	auto RequireGeographic2D(crskit_crs const* handle, char const* name) -> std::shared_ptr<GeographicCoordinateSystem>
	{
		RequireNotNull(handle, name);
		auto geographic = std::dynamic_pointer_cast<GeographicCoordinateSystem>(handle->crs);
		if (nullptr == geographic || 2 != geographic->GetDimension())
			ThrowInvalidArgument(std::format("{} is not a geographic 2D CRS.", name));
		return geographic;
	}

	auto CreateAndAssignCrsHandle(LibraryState& state, std::shared_ptr<CoordinateSystem> crs, crskit_crs** out) -> crskit_status
	{
		if (nullptr == crs)
			throw ApiError{ CRSKIT_E_INTERNAL, "crskit returned no CRS." };
		*out = CreateCrsHandle(state, std::move(crs)).release();
		return CRSKIT_OK;
	}

	auto RequireAndClearCrsOutput(crskit_crs** out) -> void
	{
		RequireNotNull(out, "crs");
		*out = nullptr;
	}

	auto Metre() -> LinearUnit
	{
		return GetCoordinateSystemAuthorityFactory()->CreateLinearUnit(MEASURE_UNIT_METRE);
	}

	auto CreateProjectedOnGeographic(std::string const& name, std::shared_ptr<GeographicCoordinateSystem> const& geographic, std::string const& method, std::vector<Parameter> parameters) -> std::shared_ptr<CoordinateSystem>
	{
		return GetCoordinateSystemFactory()->CreateProjectedCoordinateSystem(name, geographic, std::make_shared<Projection>(method, std::move(parameters)), Metre(),
			AxisInfo{ "E", AxisOrientationEnum::East }, AxisInfo{ "N", AxisOrientationEnum::North });
	}

	auto RequireFinite(double value, char const* name) -> void
	{
		if (!std::isfinite(value))
			ThrowInvalidArgument(std::format("{} is not finite.", name));
	}

	// Polar Stereographic: variant A when the latitude of origin is a pole and the projection has a scale factor; otherwise
	// variant B, whose point scale factor at the pole is computed from the standard parallel as described in EPSG Guidance Note 7-2, section 3.6.1.2. The same choice and
	// pole test as the PolarStereographic class.
	auto GetPolarStereographicParameters(IProjection const& projection, crskit_projection_parameters& result) -> void
	{
		auto const GetProjectionParameterValue = [&](char const* name) { return std::get<double>(projection.GetParameter(name).GetValue()); };
		auto const latitudeDegrees = GetProjectionParameterValue("latitude_of_origin");
		auto const latitude = Math::DEGREES_TO_RADIANS(latitudeDegrees);
		auto const isPole = std::fabs(std::fabs(latitude) - std::numbers::pi / 2) < 1e-10;
		auto const hasScaleFactor = std::ranges::any_of(projection.GetParameters(), [](auto const& p) { return ParameterNamesMatch(p.GetName(), "scale_factor"); });
		result.central_meridian = GetProjectionParameterValue("central_meridian");
		result.false_easting = GetProjectionParameterValue("false_easting");
		result.false_northing = GetProjectionParameterValue("false_northing");
		if (isPole && hasScaleFactor)
		{
			result.method_epsg_code = CRSKIT_METHOD_POLAR_STEREOGRAPHIC_A;
			result.latitude_of_origin = latitudeDegrees;
			result.scale_factor = GetProjectionParameterValue("scale_factor");
			return;
		}

		result.method_epsg_code = CRSKIT_METHOD_POLAR_STEREOGRAPHIC_B;
		result.latitude_of_origin = latitude < 0 ? -90.0 : 90.0;
		result.standard_parallel_1 = latitudeDegrees;
		if (isPole)
		{
			result.scale_factor = 1.0;
			return;
		}
		auto const a = GetProjectionParameterValue("semi_major");
		auto const b = GetProjectionParameterValue("semi_minor");
		auto const e = std::sqrt((a - b) * (a + b)) / a;
		auto const sinLatitude = std::sin(latitude);
		auto const ratio = std::pow((1 + e * sinLatitude) / (1 - e * sinLatitude), e / 2);
		auto const tF = latitude < 0 ? std::tan(std::numbers::pi / 4 + latitude / 2) / ratio : std::tan(std::numbers::pi / 4 - latitude / 2) * ratio;
		auto const mF = std::cos(latitude) / std::sqrt(1 - e * e * sinLatitude * sinLatitude);
		result.scale_factor = mF * std::sqrt(std::pow(1 + e, 1 + e) * std::pow(1 - e, 1 - e)) / (2 * tF);
	}
}

namespace CrsKitC
{
	auto CreateCrsHandle(LibraryState& state, std::shared_ptr<CoordinateSystem> crs) -> std::unique_ptr<crskit_crs>
	{
		auto handle = std::make_unique<crskit_crs>();
		auto& info = handle->info;
		info.struct_size = sizeof(crskit_crs_info);
		info.kind = KindOf(*crs);
		info.dimension = crs->GetDimension();
		info.epsg_code = EpsgCodeOf(*crs);
		info.geographic_epsg_code = GeographicEpsgCodeOf(state, *crs);
		if (CRSKIT_CRS_KIND_GEOGRAPHIC_2D == info.kind || CRSKIT_CRS_KIND_GEOGRAPHIC_3D == info.kind)
			info.first_axis_is_latitude = StaticCoordinateTransformationFactory::HasLatitudeFirst(*crs) ? 1 : 0;

		if (auto const datum = HorizontalDatumOf(*crs))
		{
			auto const ellipsoid = datum->GetEllipsoid();
			auto const flattening = ellipsoid.GetFlattening();
			info.semi_major_axis = ellipsoid.GetSemiMajorAxis() * ellipsoid.GetLinearUnit().GetMetersPerUnit();
			info.inverse_flattening = ellipsoid.GetInverseFlattening();
			info.eccentricity_squared = 2 * flattening - flattening * flattening;
			handle->geodeticToGeocentric = std::make_shared<GeographicToGeocentric>(ellipsoid, false);
			handle->geocentricToGeodetic = std::make_shared<GeographicToGeocentric>(ellipsoid, true);
		}

		if (auto const primeMeridian = PrimeMeridianOf(*crs))
			handle->primeMeridianLongitudeDegrees = GetPrimeMeridianLongitudeDegrees(*primeMeridian);

		if (auto const projected = std::dynamic_pointer_cast<ProjectedCoordinateSystem>(crs))
		{
			try
			{
				handle->projection = std::dynamic_pointer_cast<MapProjectionBase const>(ExtensionManager::CreateMathTransform(projected->GetProjection(), false));
			}
			catch (std::exception const&)
			{
				// A method that crskit cannot build as a map projection: the projection functions return CRSKIT_E_NOT_SUPPORTED.
			}
			handle->projectionReturnsEastingNorthing = nullptr != handle->projection && ReturnsEastingNorthing(projected->GetProjection()->GetClassName());
		}

		handle->crs = std::move(crs);
		return handle;
	}
}

extern "C"
{
	CRSKIT_C_API crskit_status crskit_crs_create_from_epsg(int32_t epsg_code, crskit_crs** crs) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			RequireAndClearCrsOutput(crs);
			RequireInitialized(state);
			auto created = GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(epsg_code);
			if (nullptr == created)
				throw AuthorityCodeNotFoundException{ std::format("The EPSG catalogue has no CRS with code {}.", epsg_code) };
			return CreateAndAssignCrsHandle(state, std::move(created), crs);
		});
	}

	CRSKIT_C_API crskit_status crskit_crs_create_from_wkt(const char* wkt, crskit_crs** crs) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			RequireAndClearCrsOutput(crs);
			RequireNotNull(wkt, "wkt");
			RequireInitialized(state);
			auto created = GetCoordinateSystemFactory()->CreateFromWkt(wkt);
			if (nullptr == created)
				throw WktParseException{ "The WKT does not describe a CRS." };
			return CreateAndAssignCrsHandle(state, std::move(created), crs);
		});
	}

	CRSKIT_C_API crskit_status crskit_crs_create_geographic_from_ellipsoid(const char* name, double semi_major_axis, double inverse_flattening, crskit_crs** crs) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			RequireAndClearCrsOutput(crs);
			RequireName(name, "name", false);
			RequireInitialized(state);
			if (!std::isfinite(semi_major_axis) || !(semi_major_axis > 0.0))
				ThrowInvalidArgument(std::format("semi_major_axis is {}; it must be finite and greater than 0.", semi_major_axis));
			if (!std::isfinite(inverse_flattening) || (0.0 != inverse_flattening && !(inverse_flattening > 1.0)))
				ThrowInvalidArgument(std::format("inverse_flattening is {}; it must be 0 (sphere) or finite and greater than 1.", inverse_flattening));

			auto const authorityFactory = GetCoordinateSystemAuthorityFactory();
			auto const factory = GetCoordinateSystemFactory();
			auto const ellipsoid = factory->CreateFlattenedSphere(name, semi_major_axis, inverse_flattening, Metre());
			auto const datum = factory->CreateHorizontalDatum(name, DatumType::HD_Other, ellipsoid, nullptr);
			auto const degree = authorityFactory->CreateAngularUnit(MEASURE_UNIT_DEGREES);
			auto const greenwich = authorityFactory->CreatePrimeMeridian(8901);
			return CreateAndAssignCrsHandle(state, factory->CreateGeographicCoordinateSystem(name, degree, datum, greenwich,
				AxisInfo{ "Lat", AxisOrientationEnum::North }, AxisInfo{ "Lon", AxisOrientationEnum::East }), crs);
		});
	}

	CRSKIT_C_API crskit_status crskit_crs_create_geocentric(const crskit_crs* base_crs, crskit_crs** crs) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			RequireAndClearCrsOutput(crs);
			auto const& base = RequireCrs(base_crs, "base_crs");
			RequireInitialized(state);

			auto const datum = HorizontalDatumOf(base);
			auto const primeMeridian = PrimeMeridianOf(base);
			if (nullptr == datum || !primeMeridian)
				ThrowInvalidArgument("base_crs has no horizontal datum.");

			if (auto const datumCode = EpsgCodeOfDatum(*datum); 0 != datumCode)
				if (auto const code = state.provider->GetGeocentricCrsCodeForDatum(datumCode); 0 != code)
					return CreateAndAssignCrsHandle(state, GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(code), crs);

			auto const* datumInfo = dynamic_cast<IInfo const*>(datum.get());
			auto const name = std::format("{} (geocentric)", nullptr == datumInfo ? base.GetName() : datumInfo->GetName());
			return CreateAndAssignCrsHandle(state, std::make_shared<GeocentricCoordinateSystem>(name, "", 0, "", "", Metre(), datum, *primeMeridian,
				AxisInfo{ "X", AxisOrientationEnum::Other }, AxisInfo{ "Y", AxisOrientationEnum::East }, AxisInfo{ "Z", AxisOrientationEnum::North }), crs);
		});
	}

	CRSKIT_C_API crskit_status crskit_crs_create_utm(const crskit_crs* geographic, int32_t zone, int32_t south, crskit_crs** crs) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			RequireAndClearCrsOutput(crs);
			auto const base = RequireGeographic2D(geographic, "geographic");
			if (zone < 1 || zone > 60)
				ThrowInvalidArgument(std::format("zone is {}; it must be at least 1 and at most 60.", zone));
			RequireInitialized(state);

			if (auto const baseCode = EpsgCodeOf(*base); 0 != baseCode)
			{
				// The catalogue may hold several CRSs of the zone (ETRS89: 25831 with axes E, N and 3043 with N, E): the
				// lowest code with axes (east, north) is taken.
				auto const conversionCode = (0 != south ? 16100 : 16000) + zone;
				for (auto const code : state.provider->GetProjectedCrsCodesFromConversionCodeAndBaseCrsCode(conversionCode, baseCode))
				{
					auto candidate = GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(code);
					if (nullptr != candidate && 2 == candidate->GetDimension()
						&& AxisOrientationEnum::East == candidate->GetAxis(0).GetOrientation() && AxisOrientationEnum::North == candidate->GetAxis(1).GetOrientation())
						return CreateAndAssignCrsHandle(state, std::move(candidate), crs);
				}
			}

			// The zone's central meridian longitude is measured positive east from Greenwich; subtracting the base prime meridian
			// longitude expresses it relative to that meridian.
			auto const centralMeridian = 6.0 * zone - 183.0 - geographic->primeMeridianLongitudeDegrees;
			auto const name = std::format("{} / UTM zone {}{}", base->GetName(), zone, 0 != south ? 'S' : 'N');
			return CreateAndAssignCrsHandle(state, CreateProjectedOnGeographic(name, base, "Transverse_Mercator", {
				{ "latitude_of_origin", 0.0 },
				{ "central_meridian", centralMeridian },
				{ "scale_factor", 0.9996 },
				{ "false_easting", 500000.0 },
				{ "false_northing", 0 != south ? 10000000.0 : 0.0 } }), crs);
		});
	}

	CRSKIT_C_API crskit_status crskit_crs_create_projected(const char* name, const crskit_crs* geographic, const crskit_projection_parameters* parameters, crskit_crs** crs) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			RequireAndClearCrsOutput(crs);
			RequireName(name, "name", false);
			auto const base = RequireGeographic2D(geographic, "geographic");
			auto const p = ReadInputStructure(parameters, "parameters");
			RequireInitialized(state);

			for (auto const& [value, valueName] : { std::pair{ p.latitude_of_origin, "latitude_of_origin" }, std::pair{ p.central_meridian, "central_meridian" },
				std::pair{ p.false_easting, "false_easting" }, std::pair{ p.false_northing, "false_northing" } })
				RequireFinite(value, valueName);

			std::string method;
			std::vector<Parameter> values{ { "latitude_of_origin", p.latitude_of_origin }, { "central_meridian", p.central_meridian } };
			switch (p.method_epsg_code)
			{
			case CRSKIT_METHOD_TRANSVERSE_MERCATOR:
				method = "Transverse_Mercator";
				break;
			case CRSKIT_METHOD_LCC_1SP:
				method = "Lambert_Conformal_Conic_1SP";
				break;
			case CRSKIT_METHOD_MERCATOR_1SP:
				method = "Mercator_1SP";
				break;
			case CRSKIT_METHOD_LCC_2SP:
				method = "Lambert_Conformal_Conic_2SP";
				RequireFinite(p.standard_parallel_1, "standard_parallel_1");
				RequireFinite(p.standard_parallel_2, "standard_parallel_2");
				values.emplace_back("standard_parallel1", p.standard_parallel_1);
				values.emplace_back("standard_parallel2", p.standard_parallel_2);
				break;
			default:
				ThrowInvalidArgument(std::format("method_epsg_code {} is not accepted: crskit_crs_create_projected accepts 9807, 9801, 9802 and 9804.", p.method_epsg_code));
			}

			if (CRSKIT_METHOD_LCC_2SP != p.method_epsg_code)
			{
				if (!std::isfinite(p.scale_factor) || !(p.scale_factor > 0.0))
					ThrowInvalidArgument(std::format("scale_factor is {}; it must be finite and greater than 0.", p.scale_factor));
				values.emplace_back("scale_factor", p.scale_factor);
			}
			values.emplace_back("false_easting", p.false_easting);
			values.emplace_back("false_northing", p.false_northing);

			return CreateAndAssignCrsHandle(state, CreateProjectedOnGeographic(name, base, method, std::move(values)), crs);
		});
	}

	CRSKIT_C_API crskit_status crskit_crs_get_info(const crskit_crs* crs, crskit_crs_info* info) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&]
		{
			RequireNotNull(crs, "crs");
			WriteOutputStructure(info, crs->info, "info");
			return CRSKIT_OK;
		});
	}

	CRSKIT_C_API crskit_status crskit_crs_get_name(const crskit_crs* crs, char* buffer, size_t buffer_size, size_t* required_size) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&] { return WriteString(RequireCrs(crs, "crs").GetName(), buffer, buffer_size, required_size); });
	}

	CRSKIT_C_API crskit_status crskit_crs_get_wkt(const crskit_crs* crs, int32_t wkt_version, char* buffer, size_t buffer_size, size_t* required_size) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState&)
		{
			auto const& system = RequireCrs(crs, "crs");
			if (wkt_version < CRSKIT_WKT1 || wkt_version > CRSKIT_WKT2_2019)
				ThrowInvalidArgument(std::format("wkt_version is {}; it must be between {} and {}.", wkt_version, CRSKIT_WKT1, CRSKIT_WKT2_2019));
			return WriteString(system.GetWkt(static_cast<WktVersion>(wkt_version)), buffer, buffer_size, required_size);
		});
	}

	CRSKIT_C_API crskit_status crskit_crs_are_equivalent(const crskit_crs* first_crs, const crskit_crs* second_crs, int32_t* equivalent) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState&)
		{
			RequireNotNull(first_crs, "first_crs");
			RequireNotNull(second_crs, "second_crs");
			RequireNotNull(equivalent, "equivalent");
			*equivalent = AreEquivalent(first_crs->crs, second_crs->crs) ? 1 : 0;
			return CRSKIT_OK;
		});
	}

	CRSKIT_C_API crskit_status crskit_crs_get_projection_parameters(const crskit_crs* projected, crskit_projection_parameters* parameters) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&]
		{
			RequireNotNull(projected, "projected");
			RequireStructSize(parameters, "parameters");
			auto const* crs = dynamic_cast<ProjectedCoordinateSystem const*>(projected->crs.get());
			if (nullptr == crs)
				ThrowInvalidArgument("projected is not a projected CRS.");

			auto const* projection = projected->projection.get();
			auto const& values = *crs->GetProjection();
			auto const GetProjectionParameterValue = [&](char const* name) { return std::get<double>(values.GetParameter(name).GetValue()); };
			crskit_projection_parameters result{};
			if (nullptr != dynamic_cast<PolarStereographic const*>(projection) && nullptr == dynamic_cast<PolarStereographicVariantC const*>(projection))
				GetPolarStereographicParameters(values, result);
			else
			{
				if (nullptr != dynamic_cast<TransverseMercator const*>(projection))
					result.method_epsg_code = CRSKIT_METHOD_TRANSVERSE_MERCATOR;
				else if (nullptr != dynamic_cast<LambertConformalConic1SP const*>(projection))
					result.method_epsg_code = CRSKIT_METHOD_LCC_1SP;
				else if (nullptr != dynamic_cast<LambertConformalConic2SP const*>(projection))
					result.method_epsg_code = CRSKIT_METHOD_LCC_2SP;
				else if (nullptr != dynamic_cast<Mercator1Sp const*>(projection))
					result.method_epsg_code = CRSKIT_METHOD_MERCATOR_1SP;
				else
					throw ApiError{ CRSKIT_E_NOT_SUPPORTED, std::format("The projection '{}' of '{}' is not one of the methods of crskit_crs_get_projection_parameters.", values.GetClassName(), crs->GetName()) };

				result.latitude_of_origin = GetProjectionParameterValue("latitude_of_origin");
				result.central_meridian = GetProjectionParameterValue("central_meridian");
				if (CRSKIT_METHOD_LCC_2SP == result.method_epsg_code)
				{
					result.standard_parallel_1 = GetProjectionParameterValue("standard_parallel1");
					result.standard_parallel_2 = GetProjectionParameterValue("standard_parallel2");
				}
				else
					result.scale_factor = GetProjectionParameterValue("scale_factor");
				result.false_easting = GetProjectionParameterValue("false_easting");
				result.false_northing = GetProjectionParameterValue("false_northing");
			}
			WriteOutputStructure(parameters, result, "parameters");
			return CRSKIT_OK;
		});
	}

	CRSKIT_C_API void crskit_crs_release(crskit_crs* crs) noexcept
	{
		if (nullptr == crs)
			return;
		(void)InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState&)
		{
			delete crs;
			return CRSKIT_OK;
		});
	}

	CRSKIT_C_API crskit_status crskit_find_geographic_crs_by_ellipsoid(double semi_major_axis, double eccentricity_squared,
		double semi_major_axis_tolerance_metres, double eccentricity_squared_tolerance, int32_t* epsg_codes, size_t capacity, size_t* count) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			RequireNotNull(count, "count");
			if (0 != capacity)
				RequireNotNull(epsg_codes, "epsg_codes");
			RequireFinite(semi_major_axis, "semi_major_axis");
			RequireFinite(eccentricity_squared, "eccentricity_squared");
			if (!std::isfinite(semi_major_axis_tolerance_metres) || semi_major_axis_tolerance_metres < 0.0 || !std::isfinite(eccentricity_squared_tolerance) || eccentricity_squared_tolerance < 0.0)
				ThrowInvalidArgument("semi_major_axis_tolerance_metres and eccentricity_squared_tolerance must be finite and not negative.");
			RequireInitialized(state);

			std::size_t total{};
			for (auto const& ellipsoid : state.provider->GetGeographic2DCrsEllipsoids())
			{
				if (std::fabs(ellipsoid.semiMajorAxisMetres - semi_major_axis) > semi_major_axis_tolerance_metres || std::fabs(ellipsoid.eccentricitySquared - eccentricity_squared) > eccentricity_squared_tolerance)
					continue;
				if (total < capacity)
					epsg_codes[total] = ellipsoid.crsCode;
				++total;
			}
			*count = total;
			return CRSKIT_OK;
		});
	}
}
