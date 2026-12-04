#include "CApiInternal.h"

#include <format>
#include <unordered_map>
#include <vector>

#include "ExtensionManager.h"

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::CoordinateTransformations::Algorithms::MapProjections;
using namespace CrsKit::Epsg;
using namespace CrsKitC;

namespace
{
	// COORD_REF_SYS_KIND of a CRSKIT_CRS_KIND_* value.
	auto GetEpsgCrsKindName(int32_t kind) -> char const*
	{
		switch (kind)
		{
		case CRSKIT_CRS_KIND_GEOGRAPHIC_2D: return "geographic 2D";
		case CRSKIT_CRS_KIND_GEOGRAPHIC_3D: return "geographic 3D";
		case CRSKIT_CRS_KIND_PROJECTED: return "projected";
		case CRSKIT_CRS_KIND_GEOCENTRIC: return "geocentric";
		case CRSKIT_CRS_KIND_VERTICAL: return "vertical";
		case CRSKIT_CRS_KIND_COMPOUND: return "compound";
		default: ThrowInvalidArgument(std::format("kind is {}; it must be between {} and {}.", kind, CRSKIT_CRS_KIND_GEOGRAPHIC_2D, CRSKIT_CRS_KIND_COMPOUND));
		}
	}

	auto IsKind(CatalogueCrs const& crs, char const* kindName) -> bool
	{
		return 0 == compareNoCase(crs.kind.c_str(), kindName);
	}

	// geographic_epsg_code of each CRS, computed from the catalogue rows as crskit_crs_info computes
	// geographic_epsg_code from a CRS created from its code.
	class Geographic2DCrsEpsgCodeResolver
	{
		std::unordered_map<int, CatalogueCrs const*> _crsByCode;
		// Lowest code of a geographic 2D CRS whose base is the geographic 3D CRS of the key, deprecated ones included: the row
		// that SQliteProvider::GetGeographic2DCrsCodeForGeographic3DCrs reads.
		std::unordered_map<int, int> _geographic2DCodeByGeographic3DCode;
		// Lowest code of a non-deprecated geographic 2D CRS of the datum of the key: the row that
		// SQliteProvider::GetGeographicCrsCodeForDatum reads.
		std::unordered_map<int, int> _geographic2DCodeByDatumCode;

		[[nodiscard]] auto FindCrsByEpsgCode(int code) const -> CatalogueCrs const*
		{
			auto const it = _crsByCode.find(code);
			return it == _crsByCode.end() ? nullptr : it->second;
		}

		// Datum of the CRS or, for a CRS without datum (projected), of its base.
		[[nodiscard]] auto GetDatumEpsgCode(CatalogueCrs const& crs, int depth) const -> int
		{
			if (0 != crs.datumCode || depth > 8)
				return crs.datumCode;
			auto const* base = FindCrsByEpsgCode(crs.baseCrsCode);
			return nullptr == base ? 0 : GetDatumEpsgCode(*base, depth + 1);
		}

	public:
		explicit Geographic2DCrsEpsgCodeResolver(std::vector<CatalogueCrs> const& crss)
		{
			for (auto const& crs : crss)
			{
				_crsByCode.emplace(crs.code, &crs);
				if (!IsKind(crs, "geographic 2D"))
					continue;
				if (0 != crs.baseCrsCode)
					_geographic2DCodeByGeographic3DCode.emplace(crs.baseCrsCode, crs.code);
				if (!crs.deprecated && 0 != crs.datumCode)
					_geographic2DCodeByDatumCode.emplace(crs.datumCode, crs.code);
			}
		}

		[[nodiscard]] auto GetGeographic2DCrsEpsgCode(CatalogueCrs const& crs, int depth = 0) const -> int
		{
			if (depth > 8 || IsKind(crs, "vertical"))
				return 0;
			if (IsKind(crs, "geographic 2D"))
				return crs.code;
			if (IsKind(crs, "compound"))
			{
				auto const* horizontal = FindCrsByEpsgCode(crs.horizontalCrsCode);
				return nullptr == horizontal ? 0 : GetGeographic2DCrsEpsgCode(*horizontal, depth + 1);
			}
			if (IsKind(crs, "geographic 3D"))
			{
				if (auto const it = _geographic2DCodeByGeographic3DCode.find(crs.code); it != _geographic2DCodeByGeographic3DCode.end())
					return it->second;
			}
			else if (auto const* base = FindCrsByEpsgCode(crs.baseCrsCode))
			{
				if (auto const code = GetGeographic2DCrsEpsgCode(*base, depth + 1); 0 != code)
					return code;
			}

			auto const it = _geographic2DCodeByDatumCode.find(GetDatumEpsgCode(crs, 0));
			return it == _geographic2DCodeByDatumCode.end() ? 0 : it->second;
		}
	};

	// True when the map projection of the first projected CRS of the method that crskit can create computes the point scale factor and meridian convergence.
	// The result is kept in the library state.
	auto MethodSupportsPointScaleFactorAndConvergence(LibraryState& state, int methodCode, std::vector<CatalogueCrs> const& crss) -> bool
	{
		if (auto const it = state.pointScaleFactorAndConvergenceSupportByMethodCode.find(methodCode); it != state.pointScaleFactorAndConvergenceSupportByMethodCode.end())
			return it->second;

		auto supported = false;
		for (auto const& crs : crss)
		{
			if (methodCode != crs.projectionConversionMethodCode || !IsKind(crs, "projected"))
				continue;
			try
			{
				auto const projected = std::dynamic_pointer_cast<ProjectedCoordinateSystem>(GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(crs.code));
				if (nullptr == projected)
					continue;
				auto const projection = std::dynamic_pointer_cast<MapProjectionBase const>(ExtensionManager::CreateMathTransform(projected->GetProjection(), false));
				supported = nullptr != projection && projection->SupportsPointScaleFactorAndConvergence();
				break;
			}
			catch (std::exception const&)
			{
				// A CRS that crskit cannot create (an unimplemented method, a projected 3D CRS): the next one is tried.
			}
		}
		state.pointScaleFactorAndConvergenceSupportByMethodCode.emplace(methodCode, supported);
		return supported;
	}

	auto RequireCrsInCatalogue(LibraryState& state, int32_t epsgCode) -> void
	{
		if (state.provider->GetCoordinateSystemType(epsgCode).empty())
			throw AuthorityCodeNotFoundException{ std::format("The EPSG catalogue has no CRS with code {}.", epsgCode) };
	}
}

extern "C"
{
	CRSKIT_C_API crskit_status crskit_catalog_list(int32_t kind, crskit_catalog_entry* entries, size_t capacity, size_t* count) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			RequireNotNull(count, "count");
			auto const* kindName = GetEpsgCrsKindName(kind);
			std::size_t stride{};
			if (0 != capacity)
			{
				RequireStructSize(entries, "entries");
				stride = entries->struct_size;
				if (0 != stride % alignof(crskit_catalog_entry))
					ThrowInvalidArgument(std::format("entries->struct_size is {}, not a multiple of {}.", stride, alignof(crskit_catalog_entry)));
			}
			RequireInitialized(state);

			auto const crss = state.provider->GetCatalogueCrss();
			Geographic2DCrsEpsgCodeResolver const resolver{ crss };
			auto const boxes = state.provider->GetCatalogueCrsAreaOfUseBoundingBoxes();
			auto const isProjected = CRSKIT_CRS_KIND_PROJECTED == kind;
			auto const axesByCoordinateSystem = isProjected ? state.provider->GetCatalogueAxes() : std::unordered_map<int, std::vector<CatalogueAxis>>{};

			auto* bytes = reinterpret_cast<unsigned char*>(entries);
			std::size_t matchingCrsCount{};
			for (auto const& crs : crss)
			{
				if (!IsKind(crs, kindName))
					continue;
				if (matchingCrsCount < capacity)
				{
					crskit_catalog_entry entry{};
					entry.epsg_code = crs.code;
					entry.kind = kind;
					entry.geographic_epsg_code = resolver.GetGeographic2DCrsEpsgCode(crs);
					entry.is_deprecated = crs.deprecated ? 1 : 0;
					if (isProjected)
					{
						entry.method_epsg_code = crs.projectionConversionMethodCode;
						if (auto const it = axesByCoordinateSystem.find(crs.coordinateSystemCode); it != axesByCoordinateSystem.end() && 2 == it->second.size())
						{
							auto const& axes = it->second;
							entry.has_two_axes_in_metres = MEASURE_UNIT_METRE == axes[0].unitCode && MEASURE_UNIT_METRE == axes[1].unitCode ? 1 : 0;
							entry.axes_are_east_north = 0 == compareNoCase(axes[0].orientation.c_str(), "east") && 0 == compareNoCase(axes[1].orientation.c_str(), "north") ? 1 : 0;
						}
						entry.supports_point_scale_factor_and_convergence = 0 != crs.projectionConversionMethodCode && MethodSupportsPointScaleFactorAndConvergence(state, crs.projectionConversionMethodCode, crss) ? 1 : 0;
					}
					entry.south_latitude = entry.north_latitude = entry.west_longitude = entry.east_longitude = kNaN;
					if (auto const it = boxes.find(crs.code); it != boxes.end())
					{
						entry.south_latitude = it->second.SouthBoundLatitudeDegrees;
						entry.north_latitude = it->second.NorthBoundLatitudeDegrees;
						entry.west_longitude = it->second.WestBoundLongitudeDegrees;
						entry.east_longitude = it->second.EastBoundLongitudeDegrees;
					}
					WriteOutputStructureBytes(bytes + matchingCrsCount * stride, stride, entry);
				}
				++matchingCrsCount;
			}
			*count = matchingCrsCount;
			return CRSKIT_OK;
		});
	}

	CRSKIT_C_API crskit_status crskit_catalog_get_name(int32_t epsg_code, char* buffer, size_t buffer_size, size_t* required_size) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			RequireInitialized(state);
			auto const name = state.provider->GetCoordinateReferenceSystemName(epsg_code, false);
			if (name.empty())
				throw AuthorityCodeNotFoundException{ std::format("The EPSG catalogue has no CRS with code {}.", epsg_code) };
			return WriteString(name, buffer, buffer_size, required_size);
		});
	}

	CRSKIT_C_API crskit_status crskit_catalog_get_area_of_use(int32_t epsg_code, char* buffer, size_t buffer_size, size_t* required_size) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			RequireInitialized(state);
			RequireCrsInCatalogue(state, epsg_code);
			return WriteString(state.provider->GetApplicationAreaDescription(epsg_code), buffer, buffer_size, required_size);
		});
	}
}
