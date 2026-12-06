#pragma once

#include <memory>
#include <string>
#include <vector>

#include "../CrsKitExport.h"
#include "../CoordinateSystems/GeocentricCoordinateSystem.h"
#include "../IAuthorityProvider.h"
#include "ICoordinateTransformationAuthorityFactory.h"
#include "IMathTransform.h"

namespace CrsKit::Epsg
{
	// Catalogue operations between two coordinate reference systems considered for a datum change, and whether the
	// transformation applies their inverse.
	struct DatumOperationCandidates final
	{
		// The operations of the chosen direction, in the order of the catalogue.
		std::vector<CoordinateTransformations::CoordinateOperation> Operations;
		// False when Operations go from the source to the target CRS; true when they go from the target to the source CRS, so
		// that the transformation applies their inverse.
		bool Inverse{};
	};

	// True when crskit can create the math transform of operation: the factory handles operation.MethodCode directly or the
	// mathematical operation registry contains an implementation of that method.
	[[nodiscard]] _modeCrsKit auto IsOperationImplemented(CoordinateTransformations::CoordinateOperation const& operation) -> bool;

	// Returns the operations from sourceCode to targetCode when at least one is implemented (IsOperationImplemented); otherwise
	// the operations from targetCode to sourceCode when at least one of them is implemented; otherwise the operations from
	// sourceCode to targetCode when there are any, or else those from targetCode to sourceCode. The result holds every
	// operation of the chosen direction, implemented or not, and is empty only when the catalogue has no operation in either
	// direction. The factory and crskit_list_operations use this function to choose the search direction.
	[[nodiscard]] _modeCrsKit auto FindDatumOperationCandidates(Epsg::IAuthorityProvider& provider, int sourceCode, int targetCode) -> DatumOperationCandidates;

	class _modeCrsKit CoordinateTransformationAuthorityFactory final
	: public CoordinateTransformations::ICoordinateTransformationAuthorityFactory
	{
		std::shared_ptr<Epsg::IAuthorityProvider> _provider;
#pragma region ICoordinateTransformationAuthorityFactory members

	public:
		CoordinateTransformationAuthorityFactory(std::shared_ptr<Epsg::IAuthorityProvider> const& authorityProvider);

		[[nodiscard]] auto GetAuthority() const -> std::string override;

		[[nodiscard]] auto CreateFromTransformationCode(int code) -> std::shared_ptr<CoordinateTransformations::ICoordinateTransformation> override;
		[[nodiscard]] auto CreateFromCoordinateSystemsCodes(int sourceCode, int targetCode) -> std::shared_ptr<CoordinateTransformations::ICoordinateTransformation> override;
		[[nodiscard]] auto CreateFromCoordinateSystemsCodes(int sourceCode, int targetCode, CoordinateTransformationOptions const& options) -> std::shared_ptr<CoordinateTransformations::ICoordinateTransformation> override;
#pragma endregion

#pragma region Implementation
		auto StaticCreateFromTransformationCode(int code) const -> std::shared_ptr<CoordinateTransformations::ICoordinateTransformation>;
		auto StaticCreateFromCoordinateSystemsCodes(int sourceCode, int targetCode) const -> std::shared_ptr<CoordinateTransformations::ICoordinateTransformation>;
		auto StaticCreateFromCoordinateSystemsCodes(int sourceCode, int targetCode, CoordinateTransformationOptions const& options) const -> std::shared_ptr<CoordinateTransformations::ICoordinateTransformation>;
		[[nodiscard]] auto CreateFromCoordinateSystems(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& target) const -> std::shared_ptr<CoordinateTransformations::ICoordinateTransformation> override;
		[[nodiscard]] auto CreateFromCoordinateSystems(std::shared_ptr<CoordinateSystems::CoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& target, CoordinateTransformationOptions const& options) const -> std::shared_ptr<CoordinateTransformations::CoordinateTransformation> override;
		[[nodiscard]] auto CreateFromTransformationCode(int code, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& target, bool inverse) const -> std::shared_ptr<CoordinateTransformations::CoordinateTransformation>;
		[[nodiscard]] auto CreateMathTransform(int code) const -> std::shared_ptr<CoordinateTransformations::IMathTransform>;
		[[nodiscard]] auto CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> const& target, int operationCode, bool inverse) const -> std::shared_ptr<CoordinateTransformations::CoordinateTransformation>;
		[[nodiscard]] auto CreateCoordinateTransformBetweenHorizontalSystems(std::shared_ptr<CoordinateSystems::HorizontalCoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::HorizontalCoordinateSystem> const& target, CoordinateTransformationOptions const& options) const -> std::shared_ptr<CoordinateTransformations::CoordinateTransformation> override;

		// Sets the accuracy of transformation to the accuracy that the catalogue states for its EPSG coordinate operation, when
		// GetAuthorityCode returns a code; otherwise keeps the accuracy of transformation. Returns transformation.
		[[nodiscard]] auto SetTransformationAccuracyFromCatalogueOperation(std::shared_ptr<CoordinateTransformations::CoordinateTransformation> transformation) const -> std::shared_ptr<CoordinateTransformations::CoordinateTransformation>;

		// Returns the null transformation between source and target, which converts the axes and coordinate units without
		// applying a datum shift, when the datums of both coordinate reference systems belong to the datum ensemble of the
		// European Terrestrial Reference System 1989 (ETRS89, EPSG 6258) or both belong to that of the World Geodetic
		// System 1984 (WGS 84, EPSG 6326), as IAuthorityProvider::IsDatumInDatumEnsemble decides. Returns nullptr otherwise.
		// The callers use the null transformation only when the catalogue has no coordinate operation between the source and
		// target coordinate reference systems.
		[[nodiscard]] auto CreateNullTransformationWithinDatumEnsemble(std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> const& target) const -> std::shared_ptr<CoordinateTransformations::CoordinateTransformation>;
		[[nodiscard]] auto CreateNullTransformationWithinDatumEnsemble(std::shared_ptr<CoordinateSystems::GeocentricCoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::GeocentricCoordinateSystem> const& target) const -> std::shared_ptr<CoordinateTransformations::CoordinateTransformation>;

		[[nodiscard]] auto CreateCoordinateTransformBetweenVerticalSystems(std::shared_ptr<CoordinateSystems::VerticalCoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::VerticalCoordinateSystem> const& target, CoordinateTransformationOptions const& options) const -> std::shared_ptr<CoordinateTransformations::CoordinateTransformation>;
		[[nodiscard]] auto CreateCoordinateTransformBetweenGeographicSystems(std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> source, std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> target, CoordinateTransformationOptions const& options) const -> std::shared_ptr<CoordinateTransformations::CoordinateTransformation>;
		[[nodiscard]] auto CreateCoordinateTransformBetweenGeocentricSystems(std::shared_ptr<CoordinateSystems::GeocentricCoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::GeocentricCoordinateSystem> const& target, CoordinateTransformationOptions const& options) const -> std::shared_ptr<CoordinateTransformations::CoordinateTransformation>;

		[[nodiscard]] auto CreateCoordinateTransformBetweenGeographicVerticalSystems(std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::VerticalCoordinateSystem> const& target, bool inverse, CoordinateTransformationOptions const& options) const -> std::shared_ptr<CoordinateTransformations::CoordinateTransformation> override;
		[[nodiscard]] auto CreateCoordinateTransformBetweenGeographicVerticalSystems(std::shared_ptr<CoordinateSystems::GeographicCoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::VerticalCoordinateSystem> const& target, int operationCode, bool inverse) const -> std::shared_ptr<CoordinateTransformations::CoordinateTransformation> override;

		///	<summary>
		///		Creates a transformation between two coordinate reference systems with the same authority code, taking into account that they may have swapped axes.
		///	</summary>
		[[nodiscard]] static auto CreateCoordinateTransformWithinSameCrs(std::shared_ptr<CoordinateSystems::HorizontalCoordinateSystem> const& source, std::shared_ptr<CoordinateSystems::HorizontalCoordinateSystem> const& target) -> std::shared_ptr<CoordinateTransformations::CoordinateTransformation>;
#pragma endregion
	};
}
