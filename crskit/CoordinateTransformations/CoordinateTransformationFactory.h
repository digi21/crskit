#pragma once

#include <memory>
#include <string>
#include <vector>

#include "../CrsKitExport.h"
#include "../CoordinateSystems/GeocentricCoordinateSystem.h"
#include "../CoordinateSystems/GeographicCoordinateSystem.h"
#include "../CoordinateSystems/ProjectedCoordinateSystem.h"
#include "../CoordinateSystems/VerticalCoordinateSystem.h"
#include "../CoordinateTransformationOptions.h"
#include "CoordinateTransformation.h"
#include "ICoordinateTransformation.h"
#include "ICoordinateTransformationFactory.h"
#include "IMathTransform.h"

namespace CrsKit::CoordinateTransformations
{
	class _modeCrsKit CoordinateTransformationFactory final
		: public ICoordinateTransformationFactory
	{
	public:
		[[nodiscard]] auto CreateFromCoordinateSystems(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& sourceCS, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& targetCS) const->std::shared_ptr<ICoordinateTransformation> override;
		[[nodiscard]] auto CreateFromCoordinateSystems(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& sourceCS, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& targetCS, CoordinateTransformationOptions const& options) const->std::shared_ptr<ICoordinateTransformation> override;
		[[nodiscard]] auto CreateFromVerticalCoordinateSystems(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& sourceCS, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& targetCS, CoordinateTransformationOptions const& options) const->std::shared_ptr<ICoordinateTransformation> override;
		[[nodiscard]] auto CreateFrom3DCoordinateSystems(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& sourceCS, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& targetCS, CoordinateTransformationOptions const& options) const->std::shared_ptr<ICoordinateTransformation> override;
		[[nodiscard]] auto CreateFromHorizontalCoordinateSystems(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& geographic3D, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& target, CoordinateTransformationOptions const& options) const->std::shared_ptr<ICoordinateTransformation> override;
	};

	class _modeCrsKit StaticCoordinateTransformationFactory final
	{
	public:
		[[nodiscard]] static auto CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(std::string const& transformationName, std::string const& description, std::string const& areaName, std::shared_ptr<CoordinateSystems::VerticalCoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::VerticalCoordinateSystem> const& target, std::shared_ptr<IMathTransform> const& mathTransform, bool inverse, int authorityCode = 0) -> std::shared_ptr<CoordinateTransformation>;
		[[nodiscard]] static auto CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(std::string const& transformationName, std::string const& description, std::string const& areaName, std::shared_ptr<CoordinateSystems::GeocentricCoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::GeocentricCoordinateSystem> const& target, std::shared_ptr<IMathTransform> const& mathTransform, bool inverse, int authorityCode = 0) -> std::shared_ptr<CoordinateTransformation>;
		[[nodiscard]] static auto CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(std::string const& transformationName, std::string const& description, std::string const& areaName, std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> const& target, std::shared_ptr<IMathTransform> const& mathTransform, bool inverse, int authorityCode = 0) -> std::shared_ptr<CoordinateTransformation>;
		[[nodiscard]] static auto CreateProjectionTransforms(std::shared_ptr<CoordinateSystems::ProjectedCoordinateSystem> const& pcs) -> std::shared_ptr<IMathTransform>;
		// Returns true when the first axis of the geographic coordinate reference system points north or south and the second
		// axis points east or west, so the system lists latitude before longitude; the transformation methods expect
		// longitude first.
		[[nodiscard]] static auto HasLatitudeFirst(CoordinateSystems::ICoordinateSystem const& geographic) -> bool;

		[[nodiscard]] static auto CreateTransformsFromSystemToSystemCompatibleWithTransformMethods(std::shared_ptr<CoordinateSystems::VerticalCoordinateSystem> const& system) -> std::vector<std::shared_ptr<IMathTransform>>;
		[[nodiscard]] static auto CreateTransformsFromSystemCompatibleWithTransformMethodsToSystem(std::shared_ptr<CoordinateSystems::VerticalCoordinateSystem> const& system) -> std::vector<std::shared_ptr<IMathTransform>>;

		[[nodiscard]] static auto CreateTransformsFromSystemToSystemCompatibleWithTransformMethods(std::shared_ptr<CoordinateSystems::GeocentricCoordinateSystem> const& system) -> std::vector<std::shared_ptr<IMathTransform>>;
		[[nodiscard]] static auto CreateTransformsFromSystemCompatibleWithTransformMethodsToSystem(std::shared_ptr<CoordinateSystems::GeocentricCoordinateSystem> const& system) -> std::vector<std::shared_ptr<IMathTransform>>;

		// Returns the steps that convert the first two coordinates from the axes and angular unit of system to longitude
		// and latitude in degrees. For three coordinates, the conversions of the axis order and the angular unit keep the third
		// coordinate; if CreateHeightConversionToMetres returns a step, a final step converts the third coordinate to metres.
		[[nodiscard]] static auto CreateTransformsFromSystemToSystemCompatibleWithTransformMethods(std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> const& system, int pointDimensions) -> std::vector<std::shared_ptr<IMathTransform>>;
		// Returns the step that converts the third of three coordinates from the unit of the ellipsoidal height of system
		// to metres and keeps the first two. Returns nullptr when system does not have three axes or has fewer than three
		// units, when its third unit is not linear, or when the conversion factor of that unit to metres differs from 1 by
		// 1e-15 or less.
		[[nodiscard]] static auto CreateHeightConversionToMetres(CoordinateSystems::GeographicCoordinateSystem const& system) -> std::shared_ptr<IMathTransform>;
		// Returns the step that adds the longitude of the prime meridian of geographicSystem, in degrees, to the first of
		// pointDimensionCount coordinates, a longitude in degrees from that prime meridian, so that the first coordinate
		// becomes the longitude from Greenwich in [-180, 180] degrees; the inverse step returns the longitude from the prime
		// meridian in [-180, 180] degrees. Returns nullptr when the prime meridian of geographicSystem is Greenwich.
		[[nodiscard]] static auto CreatePrimeMeridianToGreenwichLongitudeConversion(CoordinateSystems::GeographicCoordinateSystem const& geographicSystem, int pointDimensionCount) -> std::shared_ptr<IMathTransform>;
		// Returns the step that converts the first of pointDimensionCount coordinates, a longitude in degrees from primeMeridian,
		// to the longitude from Greenwich in [-180, 180] degrees; the inverse step converts the longitude from Greenwich to the
		// longitude from primeMeridian in [-180, 180] degrees. Returns nullptr when primeMeridian is Greenwich.
		[[nodiscard]] static auto CreatePrimeMeridianToGreenwichLongitudeConversion(CoordinateSystems::PrimeMeridian const& primeMeridian, int pointDimensionCount) -> std::shared_ptr<IMathTransform>;
		[[nodiscard]] static auto CreateTransformsFromSystemCompatibleWithTransformMethodsToSystem(std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> const& system) -> std::vector<std::shared_ptr<IMathTransform>>;

		// The functions below return the steps of a transformation and write to accuracy the sum of the accuracies of the
		// steps in metres, or std::nullopt when the accuracy of a step is unknown or when they return no steps.
		static auto LocateFromVerticalCoordinateSystems(std::shared_ptr<CoordinateSystems::VerticalCoordinateSystem> const& sourceCS, std::shared_ptr<CoordinateSystems::VerticalCoordinateSystem> const& targetCS, CoordinateTransformationOptions const& options, std::optional<double>& accuracy) -> std::vector<std::shared_ptr<IMathTransform>>;
		static auto LocateFromVerticalCoordinateSystems(std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> const& sourceCS, std::shared_ptr<CoordinateSystems::VerticalCoordinateSystem> const& targetCS, CoordinateTransformationOptions const& options, bool inverse, std::optional<double>& accuracy) -> std::vector<std::shared_ptr<IMathTransform>>;

		[[nodiscard]] static auto FindTransformsGeographic3DToCompound(std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> const& sourceCS, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& horizontalTarget, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& verticalTarget, CoordinateTransformationOptions const& options, std::optional<double>& accuracy) -> std::vector<std::shared_ptr<IMathTransform>>;
		[[nodiscard]] static auto FindTransformsCompoundToGeographic3D(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& horizontalSource, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& verticalSource, std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> const& target, CoordinateTransformationOptions const& options, std::optional<double>& accuracy) -> std::vector<std::shared_ptr<IMathTransform>>;
		[[nodiscard]] static auto FindTransformsCompoundToCompound(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& horizontalSource, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& verticalSource, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& horizontalTarget, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& verticalTarget, CoordinateTransformationOptions const& options, std::optional<double>& accuracy) -> std::vector<std::shared_ptr<IMathTransform>>;
		[[nodiscard]] static auto FindTransformsToTransformBetween3DCrs(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& sourceCS, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& targetCS, CoordinateTransformationOptions const& options, std::optional<double>& accuracy) -> std::vector<std::shared_ptr<IMathTransform>>;

	public:
		// Identity (or axis swap) transform to place data "as-is" in the working frame.
		[[nodiscard]] static auto CreateAssumeWorkingFrameTransform(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& a, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& b) -> std::shared_ptr<IMathTransform>;
		// Resolves the "exactly one side is local/unknown" case per the options
		// (resolveTransform delegate wins; otherwise unknownCrsPolicy). Returns the transform or throws (reject).
		[[nodiscard]] static auto ResolveUnknownCrs(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& target, CoordinateTransformationOptions const& options) -> std::shared_ptr<IMathTransform>;

		[[nodiscard]] static auto CreateFromCoordinateSystems(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& sourceCS, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& targetCS) -> std::shared_ptr<ICoordinateTransformation>;
		// Applies options.trimOutputToTargetDimension to the result of CreateFromCoordinateSystemsWithoutTrimming.
		[[nodiscard]] static auto CreateFromCoordinateSystems(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& sourceCS, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& targetCS, CoordinateTransformationOptions const& options) -> std::shared_ptr<ICoordinateTransformation>;
		// Creates the transformation without reducing its output dimension to targetCS->GetDimension(), ignoring
		// options.trimOutputToTargetDimension. The factory uses it for the steps that it composes into a longer transformation.
		[[nodiscard]] static auto CreateFromCoordinateSystemsWithoutTrimming(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& sourceCS, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& targetCS, CoordinateTransformationOptions const& options) -> std::shared_ptr<ICoordinateTransformation>;
		[[nodiscard]] static auto CreateFromVerticalCoordinateSystems(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& sourceCS, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& targetCS, CoordinateTransformationOptions const& options) -> std::shared_ptr<ICoordinateTransformation>;
		[[nodiscard]] static auto CreateFrom3DCoordinateSystems(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& sourceCS, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& targetCS, CoordinateTransformationOptions const& options) -> std::shared_ptr<ICoordinateTransformation>;
		[[nodiscard]] static auto CreateFromHorizontalCoordinateSystems(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& geographic3D, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& target, CoordinateTransformationOptions const& options) -> std::shared_ptr<ICoordinateTransformation>;

#pragma region Vertical transformations
		// If we run the following query to the database:
		//
		//SELECT DISTINCT X.COORD_REF_SYS_KIND, Y.COORD_REF_SYS_KIND AS Expr1
		//	FROM            Coordinate_Operation AS A INNER JOIN
		//	[Coordinate Reference System] AS X ON A.SOURCE_CRS_CODE = X.COORD_REF_SYS_CODE INNER JOIN
		//	[Coordinate Reference System] AS Y ON A.TARGET_CRS_CODE = Y.COORD_REF_SYS_CODE
		//	WHERE        (A.SOURCE_CRS_CODE IN
		//	(SELECT        COORD_REF_SYS_CODE
		//	FROM            [Coordinate Reference System]
		//WHERE        (COORD_REF_SYS_KIND = 'vertical'))) OR
		//	(A.TARGET_CRS_CODE IN
		//	(SELECT        COORD_REF_SYS_CODE
		//	FROM            [Coordinate Reference System] AS [Coordinate Reference System_1]
		//WHERE        (COORD_REF_SYS_KIND = 'vertical')))
		// 
		// We check that there are transformations between the following systems:
		//
		// Geographic 2D -> Vertical
		// Geographic 3D -> Vertical
		// vertical -> vertical
		//
		//
		// But if we show the transformation names:
		//
		//SELECT        X.COORD_REF_SYS_NAME, Y.COORD_REF_SYS_NAME AS Expr2, X.COORD_REF_SYS_KIND, Y.COORD_REF_SYS_KIND AS Expr1
		//	FROM            Coordinate_Operation AS A INNER JOIN
		//	[Coordinate Reference System] AS X ON A.SOURCE_CRS_CODE = X.COORD_REF_SYS_CODE INNER JOIN
		//	[Coordinate Reference System] AS Y ON A.TARGET_CRS_CODE = Y.COORD_REF_SYS_CODE
		//	WHERE        (A.SOURCE_CRS_CODE IN
		//	(SELECT        COORD_REF_SYS_CODE
		//	FROM            [Coordinate Reference System]
		//WHERE        (COORD_REF_SYS_KIND = 'vertical'))) OR
		//	(A.TARGET_CRS_CODE IN
		//	(SELECT        COORD_REF_SYS_CODE
		//	FROM            [Coordinate Reference System] AS [Coordinate Reference System_1]
		//WHERE        (COORD_REF_SYS_KIND = 'vertical')))
		//
		// We check that the only geographic-2D-to-vertical transformations are NAD83 to NAVD88, which I have not implemented and probably will not, so that
		// there are only Vertical-to-Vertical and geographic-3D-to-vertical transformations.
		//
		// We are at this point because the CRSs had no EPSG code, which means one (or both) are compound systems.
		// Here we analyze the systems by decomposing them 
		[[nodiscard]] static auto CreateFromVerticalCoordinateSystems(std::shared_ptr<CoordinateSystems::VerticalCoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::VerticalCoordinateSystem> const& target, CoordinateTransformationOptions const& options) -> std::shared_ptr<ICoordinateTransformation>;
		[[nodiscard]] static auto CreateFromVerticalCoordinateSystems(std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::VerticalCoordinateSystem> const& target, CoordinateTransformationOptions const& options) -> std::shared_ptr<ICoordinateTransformation>;
		[[nodiscard]] static auto CreateFromVerticalCoordinateSystems(std::shared_ptr<CoordinateSystems::VerticalCoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> const& target, CoordinateTransformationOptions const& options) -> std::shared_ptr<ICoordinateTransformation>;
#pragma endregion
	};
}
