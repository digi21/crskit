#include "pch.h"
#include "ICoordinateTransformationAuthorityFactory.h"
#include "CoordinateTransformationAuthorityFactory.h"
#include "CoordinateTransformation.h"
#include "../CoordinateSystems/BaseInfo.h"
#include "../CoordinateSystems/VerticalDatum.h"
#include "../CoordinateSystems/CoordinateSystemAuthorityFactory.h"
#include "../CoordinateSystems/CoordinateSystem.h"
#include "../CoordinateSystems/HorizontalCoordinateSystem.h"
#include "Algorithms/Afine.h"
#include "CoordinateTransformationFactory.h"
#include "MathTransformFactory.h"
#include "Algorithms/Geographic2D2Geographic3D.h"
#include "Algorithms/Geographic2D2Geocentric.h"
#include "Algorithms/GeocentricTranslations.h"
#include "Algorithms/PositionVectorTransformation.h"
#include "Algorithms/CoordinateFrameRotation.h"
#include "Algorithms/MadridToEd50Polynomial.h"
#include "Algorithms/GeocentricTranslationsByGridIgn.h"
#include "../ExtensionManager.h"
#include "ConcatenatedTransform.h"
#include "CoordinateOperation.h"
#include "Passthrough.h"

#include <array>
#include <charconv>

using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::CoordinateTransformations;
using namespace CrsKit::CoordinateTransformations::Algorithms;
using namespace std;

namespace CrsKit::Epsg
{
	namespace
	{
		// The EPSG code an operation code resolves to through CrsContext::aliases (itself when it has no alias).
		auto ResolveOperationAlias(int code) -> int
		{
			return GetDefaultContext()->aliases.ResolveOperation(code);
		}

		// The EPSG code operations of a CRS are looked up by: the alias target of its authority and code, or its code.
		auto CatalogueCode(CoordinateSystem const& coordinateSystem) -> int
		{
			return GetDefaultContext()->aliases.FindCrs(coordinateSystem.GetAuthority(), coordinateSystem.GetAuthorityCode()).value_or(coordinateSystem.GetAuthorityCode());
		}

		// Returns the geographic 2D CRS of the catalogue with the first two axes of a geographic 3D CRS, or geographicSystem
		// when it is not three-dimensional. The geographic 2D CRS is the one whose base CRS is the geographic 3D CRS or, when
		// the catalogue has none, such as for EPSG 7042 (ETRS89-FRA [RGF93 v1] with longitude first), the geographic 2D CRS of
		// its datum. Throws TransformationNotFoundException when the catalogue has neither.
		auto CreateTwoDimensionalGeographicSystem(std::shared_ptr<GeographicCoordinateSystem> const& geographicSystem, Epsg::IAuthorityProvider& provider) -> std::shared_ptr<GeographicCoordinateSystem>
		{
			if (3 != geographicSystem->GetDimension())
				return geographicSystem;

			auto const code = CatalogueCode(*geographicSystem);
			if (0 != provider.GetGeographic2DCrsCodeForGeographic3DCrs(code))
				return GetCoordinateSystemAuthorityFactory()->CreateGeographic2DSystemForGeographic3DSystem(code, geographicSystem->GetAxis(0), geographicSystem->GetAxis(1));

			auto const datumGeographic2DCode = provider.GetGeographicCrsCodeForDatum(provider.GetDatumCodeForCrs(code));
			if (0 == datumGeographic2DCode)
				throw TransformationNotFoundException(std::format("The catalogue has no geographic 2D coordinate system for the geographic 3D coordinate system {} ({}).", code, geographicSystem->GetName()));

			auto geographic2D = GetCoordinateSystemAuthorityFactory()->CreateGeographicCoordinateSystem(datumGeographic2DCode);
			geographic2D->SetAxis(0, geographicSystem->GetAxis(0));
			geographic2D->SetAxis(1, geographicSystem->GetAxis(1));
			return geographic2D;
		}

		// EPSG method code of Geocentric translations (geog2D domain) by grid (IGN).
		constexpr int kGeocentricTranslationsByGridIgnMethodCode = 1087;

		// Returns the math transform of the EPSG operation operationCode, whose method is 1087. The parameters of the operation
		// give the interpolation coordinate reference system (CRS) (EPSG parameter 1048), the standard transformation T0 (1062),
		// which must use geocentric translations (EPSG method 9603 or 1031), and the grid file (8727). Throws
		// UnsupportedFormatException when a parameter is missing, when T0 uses another method, or when the interpolation CRS has
		// neither the source datum nor the target datum.
		auto CreateGeocentricTranslationsByGridIgn(Epsg::IAuthorityProvider& provider, int operationCode) -> std::shared_ptr<IMathTransform>
		{
			int interpolationCrsCode{};
			int standardTransformationCode{};
			std::string gridFileName;
			for (auto const& [parameterCode, value] : provider.GetOperationParameters(operationCode, kGeocentricTranslationsByGridIgnMethodCode))
			{
				if (1048 == parameterCode && std::holds_alternative<double>(value))
					interpolationCrsCode = static_cast<int>(std::get<double>(value));
				else if (1062 == parameterCode && std::holds_alternative<double>(value))
					standardTransformationCode = static_cast<int>(std::get<double>(value));
				else if (8727 == parameterCode && std::holds_alternative<std::string>(value))
					gridFileName = std::get<std::string>(value);
			}
			if (0 == interpolationCrsCode || 0 == standardTransformationCode || gridFileName.empty())
				throw UnsupportedFormatException{ std::format("The EPSG operation {} lacks the interpolation CRS, the standard transformation or the grid file of the method Geocentric translations by grid (IGN).", operationCode) };

			auto const standardTransformationMethodCode = provider.GetAlgorithmCodeForOperation(standardTransformationCode);
			if (9603 != standardTransformationMethodCode && 1031 != standardTransformationMethodCode)
				throw UnsupportedFormatException{ std::format("The standard transformation {} of the EPSG operation {} uses the method {}, not geocentric translations.", standardTransformationCode, operationCode, standardTransformationMethodCode) };
			auto const standardParameters = provider.GetTransformationParameters(standardTransformationCode, standardTransformationMethodCode);
			if (standardParameters.size() < 3 || !std::holds_alternative<double>(standardParameters[0]) || !std::holds_alternative<double>(standardParameters[1]) || !std::holds_alternative<double>(standardParameters[2]))
				throw UnsupportedFormatException{ std::format("The standard transformation {} of the EPSG operation {} lacks its three translations.", standardTransformationCode, operationCode) };
			std::array const standardTranslations{ std::get<double>(standardParameters[0]), std::get<double>(standardParameters[1]), std::get<double>(standardParameters[2]) };

			auto const sourceCrsCode = provider.GetCoordinateOperationSourceCrs(operationCode);
			auto const targetCrsCode = provider.GetCoordinateOperationTargetCrs(operationCode);
			auto const interpolationDatumCode = provider.GetDatumCodeForCrs(interpolationCrsCode);
			auto const interpolatesAtTarget = interpolationDatumCode == provider.GetDatumCodeForCrs(targetCrsCode);
			if (!interpolatesAtTarget && interpolationDatumCode != provider.GetDatumCodeForCrs(sourceCrsCode))
				throw UnsupportedFormatException{ std::format("The interpolation CRS {} of the EPSG operation {} has neither the source datum nor the target datum.", interpolationCrsCode, operationCode) };

			auto const getEllipsoidForCrs = [](int crsCode)
			{
				auto const geographic = std::dynamic_pointer_cast<GeographicCoordinateSystem>(GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(crsCode));
				if (nullptr == geographic)
					throw UnsupportedFormatException{ std::format("The coordinate reference system {} of an operation of the method Geocentric translations by grid (IGN) is not geographic.", crsCode) };
				return geographic->GetHorizontalDatum()->GetEllipsoid();
			};
			return std::make_shared<GeocentricTranslationsByGridIgn>(std::make_shared<GeocentricTranslationGridIgn const>(gridFileName), getEllipsoidForCrs(sourceCrsCode), getEllipsoidForCrs(targetCrsCode), standardTranslations, interpolatesAtTarget);
		}

		// True when CreateMathTransform or CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems can create the
		// math transform of an operation of the EPSG method methodCode: true when methodCode is handled directly by
		// CreateMathTransform or CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems, or is registered in
		// ExtensionManager.
		auto IsMethodImplemented(int methodCode) -> bool
		{
			if (9603 == methodCode || 9606 == methodCode || 9607 == methodCode || 9636 == methodCode || kGeocentricTranslationsByGridIgnMethodCode == methodCode)
				return true;
			try
			{
				static_cast<void>(ExtensionManager::FindMathematicalOperation("EPSG", methodCode));
				return true;
			}
			catch (UnsupportedFormatException const&)
			{
				return false;
			}
		}

		// EPSG code of the coordinate operation of transformation, or 0 when transformation has none.
		auto GetOperationEpsgCode(ICoordinateTransformation const& transformation) -> int
		{
			auto const authorityCode = transformation.GetAuthorityCode();
			int code{};
			auto const [end, error] = std::from_chars(authorityCode.data(), authorityCode.data() + authorityCode.size(), code);
			return std::errc{} == error && end == authorityCode.data() + authorityCode.size() ? code : 0;
		}

		// Returns a copy of operations containing only entries whose methods IsMethodImplemented accepts. operations come from
		// FindDatumOperationCandidates for sourceCode and targetCode, which chose the direction that has implemented operations
		// when either has them. Throws UnsupportedFormatException naming the methods of the operations of both directions when
		// none is implemented.
		auto KeepImplementedOperations(Epsg::IAuthorityProvider& provider, std::vector<CoordinateOperation> const& operations, int sourceCode, int targetCode) -> std::vector<CoordinateOperation>
		{
			std::vector<CoordinateOperation> implementedOperations;
			std::ranges::copy_if(operations, std::back_inserter(implementedOperations), [](CoordinateOperation const& operation) { return IsMethodImplemented(operation.MethodCode); });
			if (!implementedOperations.empty())
				return implementedOperations;

			std::vector<int> methodCodes;
			for (auto const& operationList : { provider.OperationCodesToTransformSystemAtoB(sourceCode, targetCode), provider.OperationCodesToTransformSystemAtoB(targetCode, sourceCode) })
				for (auto const& operation : operationList)
					if (std::ranges::find(methodCodes, operation.MethodCode) == methodCodes.end())
						methodCodes.push_back(operation.MethodCode);
			std::string methodNames;
			for (auto const methodCode : methodCodes)
				methodNames += std::format("{}EPSG {} '{}'", methodNames.empty() ? "" : ", ", methodCode, provider.GetAlgorithmName(methodCode));
			throw UnsupportedFormatException{ std::format("The coordinate operations of the catalogue between the coordinate systems {} and {} use methods that crskit does not implement: {}.", sourceCode, targetCode, methodNames) };
		}

		// EPSG codes of the datum ensembles whose realizations crskit joins with a null transformation when the catalogue has no
		// coordinate operation between them: European Terrestrial Reference System 1989 (ETRS89) and World Geodetic System 1984
		// (WGS 84).
		constexpr std::array kDatumEnsembleCodesWithNullTransformation{ 6258, 6326 };

		// Returns the null transformation between source and target when the datums of both coordinate reference systems (CRSs)
		// belong to the same datum ensemble of kDatumEnsembleCodesWithNullTransformation; nullptr otherwise. The transformation
		// converts only the axes and units of the CRSs. The accuracy and the remarks of the transformation state the accuracy of
		// the datum ensemble.
		template <typename CoordinateSystemType>
		auto CreateNullTransformationIfSameDatumEnsemble(Epsg::IAuthorityProvider& provider, std::shared_ptr<CoordinateSystemType> const& source, std::shared_ptr<CoordinateSystemType> const& target) -> std::shared_ptr<CoordinateTransformation>
		{
			auto const sourceDatumCode = provider.GetDatumCodeForCrs(CatalogueCode(*source));
			auto const targetDatumCode = provider.GetDatumCodeForCrs(CatalogueCode(*target));
			if (0 == sourceDatumCode || 0 == targetDatumCode)
				return nullptr;

			auto const datumEnsembleCodeIterator = std::ranges::find_if(kDatumEnsembleCodesWithNullTransformation, [&](int code)
			{
				return provider.IsDatumInDatumEnsemble(sourceDatumCode, code) && provider.IsDatumInDatumEnsemble(targetDatumCode, code);
			});
			if (kDatumEnsembleCodesWithNullTransformation.end() == datumEnsembleCodeIterator)
				return nullptr;

			auto const accuracy = provider.GetDatumEnsembleAccuracyMetres(*datumEnsembleCodeIterator);
			auto const name = std::format("{} to {} (null transformation within {})", provider.GetDatumName(sourceDatumCode), provider.GetDatumName(targetDatumCode), provider.GetDatumName(*datumEnsembleCodeIterator));
			auto const remarks = std::format("The catalogue has no coordinate operation between these two realizations of the datum ensemble {} (EPSG {}); the coordinates are not shifted. Accuracy of the datum ensemble: {}.",
				provider.GetDatumName(*datumEnsembleCodeIterator), *datumEnsembleCodeIterator, accuracy ? std::format("{} m", *accuracy) : std::string{ "not stated" });
			return SetTransformationAccuracy(StaticCoordinateTransformationFactory::CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(name, remarks, "", source, target, nullptr, false), accuracy);
		}
	}

	auto IsOperationImplemented(CoordinateOperation const& operation) -> bool
	{
		return IsMethodImplemented(operation.MethodCode);
	}

	auto FindDatumOperationCandidates(Epsg::IAuthorityProvider& provider, int sourceCode, int targetCode) -> DatumOperationCandidates
	{
		auto forwardOperations = provider.OperationCodesToTransformSystemAtoB(sourceCode, targetCode);
		if (std::ranges::any_of(forwardOperations, IsOperationImplemented))
			return { std::move(forwardOperations), false };

		auto reverseOperations = provider.OperationCodesToTransformSystemAtoB(targetCode, sourceCode);
		if (std::ranges::any_of(reverseOperations, IsOperationImplemented))
			return { std::move(reverseOperations), true };

		if (!forwardOperations.empty())
			return { std::move(forwardOperations), false };
		return { std::move(reverseOperations), true };
	}

	auto CoordinateTransformationAuthorityFactory::SetTransformationAccuracyFromCatalogueOperation(std::shared_ptr<CoordinateTransformation> transformation) const -> std::shared_ptr<CoordinateTransformation>
	{
		if (auto const authorityCode = transformation->GetAuthorityCode(); !authorityCode.empty())
			transformation->SetAccuracy(_provider->GetCoordinateOperationAccuracy(std::stoi(authorityCode)));
		return transformation;
	}

	auto CoordinateTransformationAuthorityFactory::CreateNullTransformationWithinDatumEnsemble(std::shared_ptr<GeographicCoordinateSystem> const& source, std::shared_ptr<GeographicCoordinateSystem> const& target) const -> std::shared_ptr<CoordinateTransformation>
	{
		return CreateNullTransformationIfSameDatumEnsemble(*_provider, source, target);
	}

	auto CoordinateTransformationAuthorityFactory::CreateNullTransformationWithinDatumEnsemble(std::shared_ptr<GeocentricCoordinateSystem> const& source, std::shared_ptr<GeocentricCoordinateSystem> const& target) const -> std::shared_ptr<CoordinateTransformation>
	{
		return CreateNullTransformationIfSameDatumEnsemble(*_provider, source, target);
	}

	CoordinateTransformationAuthorityFactory::CoordinateTransformationAuthorityFactory(std::shared_ptr<Epsg::IAuthorityProvider> const& authorityProvider)
		: _provider{ authorityProvider }
	{
	}

	auto CoordinateTransformationAuthorityFactory::GetAuthority() const -> std::string
	{
		return "EPSG";
	}

	auto CoordinateTransformationAuthorityFactory::CreateFromTransformationCode(int code) -> std::shared_ptr<ICoordinateTransformation>
	{
		return StaticCreateFromTransformationCode(code);
	}

	auto CoordinateTransformationAuthorityFactory::CreateFromCoordinateSystemsCodes(int sourceCode, int targetCode) -> std::shared_ptr<ICoordinateTransformation>
	{
		return StaticCreateFromCoordinateSystemsCodes(sourceCode, targetCode);
	}

	auto CoordinateTransformationAuthorityFactory::CreateFromCoordinateSystemsCodes(int sourceCode, int targetCode, CoordinateTransformationOptions const& options) -> std::shared_ptr<ICoordinateTransformation>
	{
		return StaticCreateFromCoordinateSystemsCodes(sourceCode, targetCode, options);
	}

	auto CoordinateTransformationAuthorityFactory::CreateMathTransform(int code) const -> std::shared_ptr<IMathTransform>
	{
		code = ResolveOperationAlias(code);
		auto const algorithmCode = _provider->GetAlgorithmCodeForOperation(code);

		try
		{
			if (kGeocentricTranslationsByGridIgnMethodCode == algorithmCode)
				return CreateGeocentricTranslationsByGridIgn(*_provider, code);

			auto const projection = GetCoordinateSystemAuthorityFactory()->CreateProjection(code, algorithmCode);
			return MathTransformFactory::CreateParameterizedTransform(projection->GetClassName(), projection->GetParameters(), false);
		}
		catch (GridFileNotFoundException const& e)
		{
			// Enrich the missing-grid error with EPSG operation metadata so the caller can locate the file.
			std::string operationName, areaOfUse, informationSource;
			try
			{
				operationName = _provider->GetCoordinateOperationName(code);
				areaOfUse = _provider->GetAreaName(_provider->GetCoordinateOperationAreaOfUse(code));
				informationSource = _provider->GetCoordinateOperationInformationSource(code);
			}
			catch (...)
			{
				throw e; // metadata lookup failed: rethrow the basic exception
			}
			throw GridFileNotFoundException{ e.gridFileName, e.searchedPath, code, operationName, areaOfUse, informationSource };
		}
	}

	auto CoordinateTransformationAuthorityFactory::CreateFromTransformationCode(int code, std::shared_ptr<CoordinateSystem> const& source, std::shared_ptr<CoordinateSystem> const& target, bool inverse) const -> std::shared_ptr<CoordinateTransformation>
	{
		code = ResolveOperationAlias(code);
		auto const transformationName = _provider->GetCoordinateOperationName(code);
		if (transformationName.empty())
			throw AuthorityCodeNotFoundException(std::format("Could not locate the transformation with authority code: {}", code));

		auto const transformation = CreateMathTransform(code);

		if (nullptr == transformation)
			throw runtime_error(std::format("An error was found when instantiating the transformation with authority code: {}", code));

		return SetTransformationAccuracy(make_shared<CoordinateTransformation>(
			transformationName,
			_provider->GetCoordinateOperationDescription(code),
			_provider->GetAreaName(_provider->GetCoordinateOperationAreaOfUse(code)),
			source,
			target,
			inverse ? transformation->GetInverse() : transformation,
			code), _provider->GetCoordinateOperationAccuracy(code));
	}

	auto CoordinateTransformationAuthorityFactory::StaticCreateFromTransformationCode(int code) const -> std::shared_ptr<ICoordinateTransformation>
	{
		code = ResolveOperationAlias(code);
		return CreateFromTransformationCode(
			code,
			GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(_provider->GetCoordinateOperationSourceCrs(code)),
			GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(_provider->GetCoordinateOperationTargetCrs(code)),
			false);
	}

	auto CoordinateTransformationAuthorityFactory::CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(std::shared_ptr<GeographicCoordinateSystem> const& source, std::shared_ptr<GeographicCoordinateSystem> const& target, int operationCode, bool inverse) const -> std::shared_ptr<CoordinateTransformation>
	{
		operationCode = ResolveOperationAlias(operationCode);
		auto const algorithmCode = _provider->GetAlgorithmCodeForOperation(operationCode);

		// When source and target are three-dimensional, the math operation receives and returns longitude and latitude in
		// degrees and the ellipsoidal height in metres; otherwise it receives and returns longitude and latitude in degrees.
		auto const requiresThreeCoordinates = 3 == source->GetDimension() && 3 == target->GetDimension();

		// geocentricDatumShift receives and returns geocentric coordinates. When source or target is two-dimensional, the
		// chain inserts an ellipsoidal height of 0 metres before the geocentric conversion of source and removes the
		// ellipsoidal height after the inverse geocentric conversion of target.
		auto const createDatumShiftThroughGeocentricCoordinates = [&](std::shared_ptr<IMathTransform> const& geocentricDatumShift) -> std::shared_ptr<IMathTransform>
		{
			vector<shared_ptr<IMathTransform>> transformations;
			if (!requiresThreeCoordinates)
				transformations.push_back(make_shared<Geographic2D2Geographic3D>());
			transformations.push_back(make_shared<GeographicToGeocentric>(source->GetHorizontalDatum()->GetEllipsoid(), false));
			transformations.push_back(geocentricDatumShift);
			transformations.push_back(make_shared<GeographicToGeocentric>(target->GetHorizontalDatum()->GetEllipsoid(), true));
			if (!requiresThreeCoordinates)
				transformations.push_back(make_shared<Geographic2D2Geographic3D>(true));
			return make_shared<ConcatenatedTransform>(transformations);
		};

		std::shared_ptr<IMathTransform> mathTransform;
		if (9603 == algorithmCode)
		{
			auto parameters = _provider->GetTransformationParameters(operationCode, algorithmCode);
			mathTransform = createDatumShiftThroughGeocentricCoordinates(make_shared<GeocentricTranslations>(
				get<double>(parameters[0]),
				get<double>(parameters[1]),
				get<double>(parameters[2])));
		}
		else if (9606 == algorithmCode)
		{
			auto parameters = _provider->GetTransformationParameters(operationCode, algorithmCode);
			mathTransform = createDatumShiftThroughGeocentricCoordinates(make_shared<PositionVectorTransformation>(
				get<double>(parameters[0]),
				get<double>(parameters[1]),
				get<double>(parameters[2]),
				get<double>(parameters[3]),
				get<double>(parameters[4]),
				get<double>(parameters[5]),
				get<double>(parameters[6])));
		}
		else if (9607 == algorithmCode)
		{
			auto parameters = _provider->GetTransformationParameters(operationCode, algorithmCode);
			mathTransform = createDatumShiftThroughGeocentricCoordinates(make_shared<CoordinateFrameRotation>(
				get<double>(parameters[0]),
				get<double>(parameters[1]),
				get<double>(parameters[2]),
				get<double>(parameters[3]),
				get<double>(parameters[4]),
				get<double>(parameters[5]),
				get<double>(parameters[6])));
		}
		// Molodensky-Badekas (Coordinate Frame, geographic 2D domain): the math transform of the operation receives and
		// returns geocentric coordinates.
		else if (9636 == algorithmCode)
			mathTransform = createDatumShiftThroughGeocentricCoordinates(CreateMathTransform(operationCode));
		else
		{
			mathTransform = CreateMathTransform(operationCode);

			// Madrid to ED50 polynomial: the third coordinate is H, the input of the polynomial, and the transform returns it unchanged.
			if (requiresThreeCoordinates)
				if (auto const polynomial = dynamic_pointer_cast<MadridToEd50Polynomial>(mathTransform))
					mathTransform = make_shared<MadridToEd50Polynomial>(polynomial->GetCoefficients(), polynomial->GetIsInverse(), true);

			// With three coordinates, an operation that receives longitude and latitude leaves the ellipsoidal height unchanged:
			// TransformXyzToZxy moves the height to the first coordinate, which PassThrough does not change.
			if (requiresThreeCoordinates && 2 == mathTransform->GetSourceDimension())
				mathTransform = make_shared<ConcatenatedTransform>(vector<shared_ptr<IMathTransform>>{
					Affine::TransformXyzToZxy(),
					make_shared<PassThrough>(1, mathTransform),
					Affine::TransformXyzToZxy()->GetInverse() });
		}

		return SetTransformationAccuracy(StaticCoordinateTransformationFactory::CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(
			_provider->GetCoordinateOperationName(operationCode),
			_provider->GetCoordinateOperationDescription(operationCode),
			_provider->GetAreaName(_provider->GetCoordinateOperationAreaOfUse(operationCode)),
			source,
			target,
			mathTransform,
			inverse,
			operationCode), _provider->GetCoordinateOperationAccuracy(operationCode));
	}

	auto CoordinateTransformationAuthorityFactory::CreateCoordinateTransformBetweenVerticalSystems(std::shared_ptr<VerticalCoordinateSystem> const& source, std::shared_ptr<VerticalCoordinateSystem> const& target, CoordinateTransformationOptions const& options) const -> std::shared_ptr<CoordinateTransformation>
	{
		// If there is no vertical datum change we transform axes and units
		// We compare by DATUM, not by CRS code: two different vertical CRSs (height and
		// depth of the same datum, e.g. EPSG 5611 and 5706 over Caspian Sea 5106) share
		// datum and only differ in the axis direction (handled by the Affine -1). Without this
		// it looked for a non-existent EPSG operation and tried to create a datum with code 0.
		auto const verticalSourceDatum = std::dynamic_pointer_cast<VerticalDatum>(source->GetVerticalDatum());
		auto const sameVerticalDatum = nullptr != verticalSourceDatum && 0 == verticalSourceDatum->CompareTo(target->GetVerticalDatum());

		if (CatalogueCode(*source) == CatalogueCode(*target) || sameVerticalDatum)
			return SetTransformationAccuracyFromCatalogueOperation(StaticCoordinateTransformationFactory::CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(
				"",
				"",
				"",
				source,
				target,
				nullptr,
				false));

		// If there is a vertical datum change, we locate the best transformation:

		// We first try from source to target
		auto const transformations = _provider->OperationCodesToTransformSystemAtoB(
			CatalogueCode(*source), CatalogueCode(*target));

		if (transformations.size() > 1)
		{
			if (nullptr == options.selectOperation)
				throw MultipleTransformationsFoundException(std::format("Multiple transformations between the {} coordinate system and the {} coordinate system were located.", source->GetAuthorityCode(), target->GetAuthorityCode()));

			auto const operationCode = ResolveOperationAlias(options.selectOperation(source->GetName(), target->GetName(), transformations));

			return SetTransformationAccuracyFromCatalogueOperation(StaticCoordinateTransformationFactory::CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(
				_provider->GetCoordinateOperationName(operationCode),
				_provider->GetCoordinateOperationDescription(operationCode),
				_provider->GetAreaName(_provider->GetCoordinateOperationAreaOfUse(operationCode)),
				source,
				target,
				CreateMathTransform(operationCode),
				false,
				operationCode));
		}

		if (1 == transformations.size())
		{
			auto const operationCode = ResolveOperationAlias(transformations[0].Code);

			return SetTransformationAccuracyFromCatalogueOperation(StaticCoordinateTransformationFactory::CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(
				_provider->GetCoordinateOperationName(operationCode),
				_provider->GetCoordinateOperationDescription(operationCode),
				_provider->GetAreaName(_provider->GetCoordinateOperationAreaOfUse(operationCode)),
				source,
				target,
				CreateMathTransform(operationCode),
				false,
				operationCode));
		}

		// There is no direct source->target operation. We try the INVERSE (target->source) and the
		// we invert them: EPSG operations are reversible and are often only defined in one
		// direction (e.g. "Baltic to Caspian" exists but not "Caspian to Baltic"). The query already
		// it filters out deprecated operations, so only current operations are used.
		auto const inverseTransformations = _provider->OperationCodesToTransformSystemAtoB(
			CatalogueCode(*target), CatalogueCode(*source));

		if (inverseTransformations.size() > 1)
		{
			if (nullptr == options.selectOperation)
				throw MultipleTransformationsFoundException(std::format("Multiple transformations between the {} coordinate system and the {} coordinate system were located.", target->GetAuthorityCode(), source->GetAuthorityCode()));

			auto const operationCode = ResolveOperationAlias(options.selectOperation(target->GetName(), source->GetName(), inverseTransformations));
			return SetTransformationAccuracyFromCatalogueOperation(StaticCoordinateTransformationFactory::CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(
				_provider->GetCoordinateOperationName(operationCode),
				_provider->GetCoordinateOperationDescription(operationCode),
				_provider->GetAreaName(_provider->GetCoordinateOperationAreaOfUse(operationCode)),
				source,
				target,
				CreateMathTransform(operationCode)->GetInverse(),
				false,
				operationCode));
		}

		if (1 == inverseTransformations.size())
		{
			auto const operationCode = ResolveOperationAlias(inverseTransformations[0].Code);

			return SetTransformationAccuracyFromCatalogueOperation(StaticCoordinateTransformationFactory::CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(
				_provider->GetCoordinateOperationName(operationCode),
				_provider->GetCoordinateOperationDescription(operationCode),
				_provider->GetAreaName(_provider->GetCoordinateOperationAreaOfUse(operationCode)),
				source,
				target,
				CreateMathTransform(operationCode)->GetInverse(),
				false,
				operationCode));
		}

		throw TransformationNotFoundException(std::format("No transformations between the coordinate system {} and {} have been found.", source->GetName().c_str(), target->GetName().c_str()));
	}

	auto CoordinateTransformationAuthorityFactory::CreateCoordinateTransformBetweenGeographicSystems(std::shared_ptr<GeographicCoordinateSystem> source, std::shared_ptr<GeographicCoordinateSystem> target, CoordinateTransformationOptions const& options) const -> std::shared_ptr<CoordinateTransformation>
	{
		// We first check whether there is a datum change
		if (0 == source->GetHorizontalDatum()->CompareTo(target->GetHorizontalDatum()))
		{
			return SetTransformationAccuracyFromCatalogueOperation(StaticCoordinateTransformationFactory::CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(
				"",
				"",
				"",
				source,
				target,
				nullptr,
				false));
		}

		// If we run the following query:
		//
		//SELECT        COUNT(COORD_OP_CODE) AS Expr1
		//	FROM            Coordinate_Operation
		//	WHERE        (SOURCE_CRS_CODE IN
		//	(SELECT        COORD_REF_SYS_CODE
		//	FROM            [Coordinate Reference System]
		//WHERE        (COORD_REF_SYS_KIND = 'geographic 2D'))) AND (TARGET_CRS_CODE IN
		//	(SELECT        COORD_REF_SYS_CODE
		//	FROM            [Coordinate Reference System] AS [Coordinate Reference System_1]
		//WHERE        (COORD_REF_SYS_KIND = 'geographic 3D')))
		//
		// The result is 0
		// If we run the following:
		//
		//SELECT        COUNT(COORD_OP_CODE) AS Expr1
		//	FROM            Coordinate_Operation
		//	WHERE        (SOURCE_CRS_CODE IN
		//	(SELECT        COORD_REF_SYS_CODE
		//	FROM            [Coordinate Reference System]
		//WHERE        (COORD_REF_SYS_KIND = 'geographic 3D'))) AND (TARGET_CRS_CODE IN
		//	(SELECT        COORD_REF_SYS_CODE
		//	FROM            [Coordinate Reference System] AS [Coordinate Reference System_1]
		//WHERE        (COORD_REF_SYS_KIND = 'geographic 2D')))
		//
		// The result is 0 as well
		//
		// And if finally we run this query:
		//
		//SELECT        COORD_OP_CODE, COORD_OP_NAME, COORD_OP_TYPE, SOURCE_CRS_CODE, TARGET_CRS_CODE, COORD_TFM_VERSION, COORD_OP_VARIANT, AREA_OF_USE_CODE, COORD_OP_SCOPE, 
		//	COORD_OP_ACCURACY, COORD_OP_METHOD_CODE, UOM_CODE_SOURCE_COORD_DIFF, UOM_CODE_TARGET_COORD_DIFF, REMARKS, INFORMATION_SOURCE, DATA_SOURCE, REVISION_DATE, 
		//	CHANGE_ID, SHOW_OPERATION, DEPRECATED
		//	FROM            Coordinate_Operation
		//	WHERE        (SOURCE_CRS_CODE IN
		//	(SELECT        COORD_REF_SYS_CODE
		//	FROM            [Coordinate Reference System]
		//WHERE        (COORD_REF_SYS_KIND = 'geographic 3D'))) AND (TARGET_CRS_CODE IN
		//	(SELECT        COORD_REF_SYS_CODE
		//	FROM            [Coordinate Reference System] AS [Coordinate Reference System_1]
		//WHERE        (COORD_REF_SYS_KIND = 'geographic 3D')))
		//
		//
		// This query returns only "RGPF to WGS 84 (1)" and "RGPF to WGS 84 (2)". The operation lookup uses the geographic 2D
		// equivalents of source and target; the transformation receives the coordinates of source and returns the coordinates
		// of target, including the ellipsoidal height of a three-dimensional CRS.
		auto const sourceForOperationLookup = CreateTwoDimensionalGeographicSystem(source, *_provider);
		auto const targetForOperationLookup = CreateTwoDimensionalGeographicSystem(target, *_provider);

		// There is a datum change. findOperations returns the operations of the direction that FindDatumOperationCandidates
		// chooses, and true when they go from targetCode to sourceCode.
		auto const findOperations = [this](int sourceCode, int targetCode) -> std::pair<std::vector<CoordinateOperation>, bool>
		{
			auto candidates = FindDatumOperationCandidates(*_provider, sourceCode, targetCode);
			return { std::move(candidates.Operations), candidates.Inverse };
		};

		auto sourceLookupCode = CatalogueCode(*sourceForOperationLookup);
		auto targetLookupCode = CatalogueCode(*targetForOperationLookup);
		auto [transformations, inverse] = findOperations(sourceLookupCode, targetLookupCode);

		// A geographic CRS without operations to the other CRS, such as EPSG 7084 (ETRS89-FRA [RGF93 v1] with longitude
		// first), takes the operations of the geographic 2D CRS of its datum in the catalogue. The transformation keeps the
		// axes of source and target.
		if (transformations.empty())
		{
			auto const findDatumGeographic2DCodeOrOriginalCrsCode = [this](int code)
			{
				auto const datumGeographic2DCode = _provider->GetGeographicCrsCodeForDatum(_provider->GetDatumCodeForCrs(code));
				return 0 == datumGeographic2DCode ? code : datumGeographic2DCode;
			};
			auto const sourceDatumLookupCode = findDatumGeographic2DCodeOrOriginalCrsCode(sourceLookupCode);
			auto const targetDatumLookupCode = findDatumGeographic2DCodeOrOriginalCrsCode(targetLookupCode);
			if (sourceDatumLookupCode != sourceLookupCode || targetDatumLookupCode != targetLookupCode)
			{
				std::tie(transformations, inverse) = findOperations(sourceDatumLookupCode, targetDatumLookupCode);
				sourceLookupCode = sourceDatumLookupCode;
				targetLookupCode = targetDatumLookupCode;
			}
		}

		// Without selectOperation, KeepImplementedOperations returns only operations whose methods crskit implements and throws
		// UnsupportedFormatException if none is implemented. With selectOperation, the caller chooses among every operation of the
		// direction, and an operation with a method that crskit does not implement throws UnsupportedFormatException.
		if (!transformations.empty() && nullptr == options.selectOperation)
			transformations = KeepImplementedOperations(*_provider, transformations, sourceLookupCode, targetLookupCode);

		if (transformations.empty())
		{
			// A geographic 2D CRS whose prime meridian is not Greenwich, such as EPSG 4807 (NTF (Paris)), reaches the other CRS
			// through the CRS that a longitude rotation (EPSG method 9601) of the catalogue converts it to, such as EPSG 4275
			// (NTF). Only geographic 2D CRSs have a prime meridian other than Greenwich in the catalogue.
			// findLongitudeRotation returns the longitude rotation and the CRS it converts to. If geographic is not two-dimensional
			// or has no longitude rotation in the catalogue, findLongitudeRotation returns {nullptr, geographic}.
			auto const findLongitudeRotation = [this](std::shared_ptr<GeographicCoordinateSystem> const& geographic) -> std::pair<std::shared_ptr<CoordinateTransformation>, std::shared_ptr<GeographicCoordinateSystem>>
			{
				if (2 != geographic->GetDimension())
					return { nullptr, geographic };
				auto const operationCodes = _provider->GetLongitudeRotationOperationCodesForSourceCrs(CatalogueCode(*geographic));
				if (operationCodes.empty())
					return { nullptr, geographic };
				auto const greenwichGeographic = GetCoordinateSystemAuthorityFactory()->CreateGeographicCoordinateSystem(_provider->GetCoordinateOperationTargetCrs(operationCodes.front()));
				return { CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(geographic, greenwichGeographic, operationCodes.front(), false), greenwichGeographic };
			};

			auto const [sourceLongitudeRotation, greenwichSource] = findLongitudeRotation(source);
			auto const [targetLongitudeRotation, greenwichTarget] = findLongitudeRotation(target);
			if (sourceLongitudeRotation || targetLongitudeRotation)
			{

				vector<shared_ptr<IMathTransform>> steps;
				std::optional<double> accuracy{ 0.0 };
				if (sourceLongitudeRotation)
				{
					steps.push_back(sourceLongitudeRotation->GetMathTransform());
					accuracy = AddAccuracies(accuracy, sourceLongitudeRotation->GetAccuracy());
				}
				auto const greenwichTransformation = CreateCoordinateTransformBetweenGeographicSystems(greenwichSource, greenwichTarget, options);
				steps.push_back(greenwichTransformation->GetMathTransform());
				accuracy = AddAccuracies(accuracy, greenwichTransformation->GetAccuracy());
				if (targetLongitudeRotation)
				{
					steps.push_back(targetLongitudeRotation->GetMathTransform()->GetInverse());
					accuracy = AddAccuracies(accuracy, targetLongitudeRotation->GetAccuracy());
				}
				return SetTransformationAccuracy(make_shared<CoordinateTransformation>("", "", "", source, target, make_shared<ConcatenatedTransform>(steps)), accuracy);
			}

			if (auto const nullTransformation = CreateNullTransformationWithinDatumEnsemble(source, target))
				return nullTransformation;

			auto const getDatumName = [](GeographicCoordinateSystem const& geographic)
			{
				auto const datum = dynamic_pointer_cast<BaseInfo>(geographic.GetHorizontalDatum());
				return nullptr == datum ? std::string{} : datum->GetName();
			};
			throw TransformationNotFoundException(std::format(
				"The catalogue has no coordinate operation between the datum '{}' of the coordinate system {} ({}) and the datum '{}' of the coordinate system {} ({}).",
				getDatumName(*source),
				source->GetAuthorityCode(),
				source->GetName(),
				getDatumName(*target),
				target->GetAuthorityCode(),
				target->GetName()));
		}

		if (inverse)
		{
			if (transformations.size() > 1)
			{
				if (nullptr == options.selectOperation)
					throw MultipleTransformationsFoundException(std::format("Multiple transformations between the {} coordinate system and the {} coordinate system were located.", source->GetAuthorityCode(), target->GetAuthorityCode()));

				return CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(
					dynamic_pointer_cast<GeographicCoordinateSystem>(target),
					dynamic_pointer_cast<GeographicCoordinateSystem>(source),
					options.selectOperation(source->GetName(), target->GetName(), transformations),
					true);
			}

			return CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(
				dynamic_pointer_cast<GeographicCoordinateSystem>(target),
				dynamic_pointer_cast<GeographicCoordinateSystem>(source),
				transformations[0].Code,
				true);
		}

		if (transformations.size() > 1)
		{
			if (nullptr == options.selectOperation)
			{
				throw MultipleTransformationsFoundException(
					std::format("Multiple transformations were located between the {} ({}) coordinate system and the {} ({}) coordinate system.",
						source->GetAuthorityCode(),
						source->GetName().c_str(),
						target->GetAuthorityCode(),
						target->GetName().c_str()));
			}

			return CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(
				dynamic_pointer_cast<GeographicCoordinateSystem>(source),
				dynamic_pointer_cast<GeographicCoordinateSystem>(target),
				options.selectOperation(source->GetName(), target->GetName(), transformations),
				false);
		}

		return CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(
			dynamic_pointer_cast<GeographicCoordinateSystem>(source),
			dynamic_pointer_cast<GeographicCoordinateSystem>(target),
			transformations[0].Code,
			false);
	}

	auto CoordinateTransformationAuthorityFactory::CreateCoordinateTransformBetweenGeocentricSystems(std::shared_ptr<GeocentricCoordinateSystem> const& source, std::shared_ptr<GeocentricCoordinateSystem> const& target, CoordinateTransformationOptions const& options) const -> std::shared_ptr<CoordinateTransformation>
	{
		// When the source and target datums are equal, create the transformation without a datum operation.
		if (0 == source->GetHorizontalDatum()->CompareTo(target->GetHorizontalDatum()))
			return StaticCoordinateTransformationFactory::CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems("", "", "", source, target, nullptr, false);

		auto const sourceLookupCode = CatalogueCode(*source);
		auto const targetLookupCode = CatalogueCode(*target);
		auto candidates = FindDatumOperationCandidates(*_provider, sourceLookupCode, targetLookupCode);

		if (candidates.Operations.empty())
		{
			if (auto const nullTransformation = CreateNullTransformationWithinDatumEnsemble(source, target))
				return nullTransformation;

			throw TransformationNotFoundException(
				std::format("No transformations were found between the coordinate system {} ({}) and the coordinate system {} ({}).",
					source->GetAuthorityCode(),
					source->GetName().c_str(),
					target->GetAuthorityCode(),
					target->GetName().c_str()));
		}

		// Without selectOperation, KeepImplementedOperations returns only operations whose methods crskit implements and throws
		// UnsupportedFormatException if none is implemented. With selectOperation, the caller chooses among every operation of the
		// direction.
		if (nullptr == options.selectOperation)
			candidates.Operations = KeepImplementedOperations(*_provider, candidates.Operations, sourceLookupCode, targetLookupCode);

		if (candidates.Operations.size() > 1 && nullptr == options.selectOperation)
		{
			throw MultipleTransformationsFoundException(
				std::format("Multiple transformations were located between the {} ({}) coordinate system and the {} ({}) coordinate system.",
					source->GetAuthorityCode(),
					source->GetName().c_str(),
					target->GetAuthorityCode(),
					target->GetName().c_str()));
		}

		auto const operationCode = ResolveOperationAlias(candidates.Operations.size() > 1 ? options.selectOperation(source->GetName(), target->GetName(), candidates.Operations) : candidates.Operations[0].Code);
		return SetTransformationAccuracyFromCatalogueOperation(StaticCoordinateTransformationFactory::CreateAxisUnitChangeAndMathOperationTransformBetweenCoordinateSystems(
			_provider->GetCoordinateOperationName(operationCode),
			_provider->GetCoordinateOperationDescription(operationCode),
			_provider->GetAreaName(_provider->GetCoordinateOperationAreaOfUse(operationCode)),
			source,
			target,
			CreateMathTransform(operationCode),
			candidates.Inverse,
			operationCode));
	}

	auto CoordinateTransformationAuthorityFactory::CreateFromCoordinateSystems(std::shared_ptr<CoordinateSystem> const& source, std::shared_ptr<CoordinateSystem> const& target, CoordinateTransformationOptions const& options) const -> std::shared_ptr<CoordinateTransformation>
	{
		if ((nullptr != dynamic_pointer_cast<LocalCoordinateSystem>(source) || nullptr != dynamic_pointer_cast<LocalCoordinateSystem>(target)) &&
			(nullptr == dynamic_pointer_cast<LocalCoordinateSystem>(source) || nullptr == dynamic_pointer_cast<LocalCoordinateSystem>(target)))
			throw runtime_error("It is not possible to transform between two reference coordinate systems if one of them is unknown or local.");

		if (0 != compareNoCase(source->GetAuthority().c_str(), "EPSG"))
			throw runtime_error("The origin coordinate system authority is not \"EPSG\".");

		if (0 != compareNoCase(target->GetAuthority().c_str(), "EPSG"))
			throw runtime_error("The target coordinate system authority is not \"EPSG\".");

		//bool aIsProjected = nullptr != dynamic_pointer_cast<ProjectedCoordinateSystem>(source);
		auto const aIsGeographic = nullptr != dynamic_pointer_cast<GeographicCoordinateSystem>(source);
		//bool aIsGeocentric = nullptr != dynamic_pointer_cast<GeocentricCoordinateSystem>(source);
		auto const aIsVertical = nullptr != dynamic_pointer_cast<VerticalCoordinateSystem>(source);

		//bool bIsProjected = nullptr != dynamic_pointer_cast<ProjectedCoordinateSystem>(target);
		auto const bIsGeographic = nullptr != dynamic_pointer_cast<GeographicCoordinateSystem>(target);
		//bool bIsGeocentric = nullptr != dynamic_pointer_cast<GeocentricCoordinateSystem>(target);
		auto const bIsVertical = nullptr != dynamic_pointer_cast<VerticalCoordinateSystem>(target);

		if (aIsVertical && bIsVertical)
		{
			return CreateCoordinateTransformBetweenVerticalSystems(
				dynamic_pointer_cast<VerticalCoordinateSystem>(source),
				dynamic_pointer_cast<VerticalCoordinateSystem>(target),
				options);
		}

		if (aIsGeographic && bIsVertical)
		{
			return CreateCoordinateTransformBetweenGeographicVerticalSystems(
				dynamic_pointer_cast<GeographicCoordinateSystem>(source),
				dynamic_pointer_cast<VerticalCoordinateSystem>(target),
				false,
				options);
		}

		if (aIsVertical && bIsGeographic)
		{
			return CreateCoordinateTransformBetweenGeographicVerticalSystems(
				dynamic_pointer_cast<GeographicCoordinateSystem>(target),
				dynamic_pointer_cast<VerticalCoordinateSystem>(source),
				true,
				options);
		}

		// A geocentric CRS is not a HorizontalCoordinateSystem.
		auto const aIsGeocentric = nullptr != dynamic_pointer_cast<GeocentricCoordinateSystem>(source);
		auto const bIsGeocentric = nullptr != dynamic_pointer_cast<GeocentricCoordinateSystem>(target);
		if (aIsGeocentric && bIsGeocentric)
		{
			return CreateCoordinateTransformBetweenGeocentricSystems(
				dynamic_pointer_cast<GeocentricCoordinateSystem>(source),
				dynamic_pointer_cast<GeocentricCoordinateSystem>(target),
				options);
		}

		return CreateCoordinateTransformBetweenHorizontalSystems(
			dynamic_pointer_cast<HorizontalCoordinateSystem>(source),
			dynamic_pointer_cast<HorizontalCoordinateSystem>(target),
			options);
	}

	auto CoordinateTransformationAuthorityFactory::CreateCoordinateTransformBetweenHorizontalSystems(std::shared_ptr<HorizontalCoordinateSystem> const& source, std::shared_ptr<HorizontalCoordinateSystem> const& target, CoordinateTransformationOptions const& options) const -> std::shared_ptr<CoordinateTransformation>
	{
		// A compound CRS, or a geocentric one paired with a horizontal one, is not a HorizontalCoordinateSystem and arrives here as null.
		if (nullptr == source || nullptr == target)
			throw TransformationNotFoundException("The source or target is null or is not a HorizontalCoordinateSystem; this method requires two HorizontalCoordinateSystem instances. A compound CRS is transformed component by component by the CoordinateTransformationFactory.");

		auto const aIsProjected = nullptr != dynamic_pointer_cast<ProjectedCoordinateSystem>(source);
		auto const aIsGeographic = nullptr != dynamic_pointer_cast<GeographicCoordinateSystem>(source);
		auto const aIsGeocentric = nullptr != dynamic_pointer_cast<GeocentricCoordinateSystem>(source);
		if (!aIsProjected && !aIsGeographic && !aIsGeocentric)
			throw runtime_error(std::format("The coordinate system origin: {} is neither projected nor 2D geographic nor vertical nor geocentric.", source->GetName().c_str()));

		auto const bIsProjected = nullptr != dynamic_pointer_cast<ProjectedCoordinateSystem>(target);
		auto const bIsGeographic = nullptr != dynamic_pointer_cast<GeographicCoordinateSystem>(target);
		auto const bIsGeocentric = nullptr != dynamic_pointer_cast<GeocentricCoordinateSystem>(target);
		if (!bIsProjected && !bIsGeographic && !bIsGeocentric)
			throw runtime_error(std::format("The target coordinate system: {} is neither projected nor 2D geographic nor vertical nor geocentric.", target->GetName().c_str()));

		// If the AuthorityCodes match, the axis orientation may still differ. We call CreateCoordinateTransformWithinSameCrs which takes care of
		// that particular case.
		if (0 == source->GetAuthorityCode() - target->GetAuthorityCode())
			return CreateCoordinateTransformWithinSameCrs(source, target);

		if (aIsGeographic && bIsProjected)
		{
			auto const s = dynamic_pointer_cast<GeographicCoordinateSystem>(source);
			auto const t = dynamic_pointer_cast<ProjectedCoordinateSystem>(target);

			if (0 == s->CompareTo(t->GetGeographicCoordinateSystem()))
				return SetTransformationAccuracy(make_shared<CoordinateTransformation>("", "", "", s, t, StaticCoordinateTransformationFactory::CreateProjectionTransforms(t)), 0.0);

			// The projection is a conversion: the accuracy and the operation code are those of the transformation between the
			// geographic systems.
			auto const geographicTransformation = CreateCoordinateTransformBetweenGeographicSystems(CreateTwoDimensionalGeographicSystem(s, *_provider), CreateTwoDimensionalGeographicSystem(dynamic_pointer_cast<GeographicCoordinateSystem>(t->GetGeographicCoordinateSystem()), *_provider), options);
			vector<shared_ptr<IMathTransform>> transformations;
			transformations.push_back(geographicTransformation->GetMathTransform());
			transformations.push_back(StaticCoordinateTransformationFactory::CreateProjectionTransforms(t));

			return SetTransformationAccuracy(make_shared<CoordinateTransformation>("", "", "", s, t, make_shared<ConcatenatedTransform>(transformations), GetOperationEpsgCode(*geographicTransformation)), geographicTransformation->GetAccuracy());
		}

		if (aIsProjected && bIsGeographic)
		{
			auto const s = dynamic_pointer_cast<ProjectedCoordinateSystem>(source);
			auto t = dynamic_pointer_cast<GeographicCoordinateSystem>(target);

			vector<shared_ptr<IMathTransform>> transformations;
			std::optional<double> accuracy{ 0.0 };
			int operationCode{};

			if (0 == t->CompareTo(s->GetGeographicCoordinateSystem()))
				transformations.push_back(StaticCoordinateTransformationFactory::CreateProjectionTransforms(s)->GetInverse());
			else
			{
				transformations.push_back(StaticCoordinateTransformationFactory::CreateProjectionTransforms(s)->GetInverse());
				auto const geographicTransformation = CreateCoordinateTransformBetweenGeographicSystems(CreateTwoDimensionalGeographicSystem(dynamic_pointer_cast<GeographicCoordinateSystem>(s->GetGeographicCoordinateSystem()), *_provider), CreateTwoDimensionalGeographicSystem(t, *_provider), options);
				transformations.push_back(geographicTransformation->GetMathTransform());
				accuracy = geographicTransformation->GetAccuracy();
				operationCode = GetOperationEpsgCode(*geographicTransformation);
			}

			return SetTransformationAccuracy(make_shared<CoordinateTransformation>("", "", "", s, t, make_shared<ConcatenatedTransform>(transformations), operationCode), accuracy);
		}

		if (aIsProjected && bIsProjected)
		{
			// We check whether they are compatible
			auto s = dynamic_pointer_cast<ProjectedCoordinateSystem>(source);
			auto const t = dynamic_pointer_cast<ProjectedCoordinateSystem>(target);

			if (0 == s->GetGeographicCoordinateSystem()->CompareTo(t->GetGeographicCoordinateSystem()))
			{
				// They share the geographic coordinate system, so we concatenate the projection transform of proj
				vector<shared_ptr<IMathTransform>> transformations;
				transformations.push_back(StaticCoordinateTransformationFactory::CreateProjectionTransforms(s)->GetInverse());
				transformations.push_back(StaticCoordinateTransformationFactory::CreateProjectionTransforms(t));

				return SetTransformationAccuracy(make_shared<CoordinateTransformation>("", "", "", s, t, make_shared<ConcatenatedTransform>(transformations)), 0.0);
			}

			vector<shared_ptr<IMathTransform>> transformations;
			transformations.push_back(StaticCoordinateTransformationFactory::CreateProjectionTransforms(s)->GetInverse());
			auto const geographicTransformation = CreateCoordinateTransformBetweenGeographicSystems(CreateTwoDimensionalGeographicSystem(dynamic_pointer_cast<GeographicCoordinateSystem>(s->GetGeographicCoordinateSystem()), *_provider), CreateTwoDimensionalGeographicSystem(dynamic_pointer_cast<GeographicCoordinateSystem>(t->GetGeographicCoordinateSystem()), *_provider), options);
			transformations.push_back(geographicTransformation->GetMathTransform());
			transformations.push_back(StaticCoordinateTransformationFactory::CreateProjectionTransforms(t));

			return SetTransformationAccuracy(make_shared<CoordinateTransformation>("", "", "", s, t, make_shared<ConcatenatedTransform>(transformations), GetOperationEpsgCode(*geographicTransformation)), geographicTransformation->GetAccuracy());
		}

		if (aIsGeographic && bIsGeographic)
		{
			return CreateCoordinateTransformBetweenGeographicSystems(dynamic_pointer_cast<GeographicCoordinateSystem>(source), dynamic_pointer_cast<GeographicCoordinateSystem>(target), options);
		}

		if (aIsGeocentric && bIsGeocentric)
		{
			return CreateCoordinateTransformBetweenGeocentricSystems(dynamic_pointer_cast<GeocentricCoordinateSystem>(source), dynamic_pointer_cast<GeocentricCoordinateSystem>(target), options);
		}

		throw TransformationNotFoundException(std::format("No transformations between the coordinate system {} and {} have been found.", source->GetName().c_str(), target->GetName().c_str()));
	}

	auto CoordinateTransformationAuthorityFactory::CreateCoordinateTransformBetweenGeographicVerticalSystems(std::shared_ptr<GeographicCoordinateSystem> const& source, std::shared_ptr<VerticalCoordinateSystem> const& target, bool inverse, CoordinateTransformationOptions const& options) const -> std::shared_ptr<CoordinateTransformation>
	{
		auto const transformations = _provider->OperationCodesToTransformSystemAtoB(
			CatalogueCode(*source),
			CatalogueCode(*target));

		if (0 == transformations.size())
		{
			// Datum-equivalent geoid fallback: the geoid operation may be catalogued against a specific
			// geographic realization (e.g. Alicante height -> EPSG 9410, whose source is ETRS89-ESP
			// [REGENTE], not the generic ETRS89/WGS 84 requested here), so the exact (source, target)
			// pair finds nothing. Locate the geoid operation by the vertical target and reuse it: the
			// grid is interpolated at the point's lat/lon, so the source realization is immaterial.
			auto const geoidOperations = _provider->GeographicToVerticalOperationCodes(CatalogueCode(*target));

			// Several geoid models may serve the same vertical system (EGM2008 height has two: a 1' grid
			// and a 2.5' one), and they are not interchangeable. Ambiguity is the caller's to resolve
			// here exactly as it is below, when the pair IS catalogued: ask, and refuse to guess when
			// there is nobody to ask. Taking the first would silently pick a grid the caller never chose.
			if (geoidOperations.size() > 1)
			{
				if (nullptr == options.selectOperation)
					throw MultipleTransformationsFoundException(std::format("Multiple transformations between the {} coordinate system and the {} coordinate system were located.", source->GetAuthorityCode(), target->GetAuthorityCode()));

				return CreateCoordinateTransformBetweenGeographicVerticalSystems(
					source,
					target,
					options.selectOperation(source->GetName(), target->GetName(), geoidOperations),
					inverse);
			}

			if (1 == geoidOperations.size())
				return CreateCoordinateTransformBetweenGeographicVerticalSystems(source, target, geoidOperations.front().Code, inverse);

			auto const transformation = options.resolveTransform ? options.resolveTransform(source, target) : nullptr;

			if (nullptr != transformation)
				return make_shared<CoordinateTransformation>("", "", "", source, target, transformation);

			throw TransformationNotFoundException(std::format("No transformations between the coordinate system {} and {} have been found.", source->GetName().c_str(), target->GetName().c_str()));
		}

		if (transformations.size() > 1)
		{
			if (nullptr == options.selectOperation)
				throw MultipleTransformationsFoundException(std::format("Multiple transformations between the {} coordinate system and the {} coordinate system were located.", source->GetAuthorityCode(), target->GetAuthorityCode()));

			return CreateCoordinateTransformBetweenGeographicVerticalSystems(
				dynamic_pointer_cast<GeographicCoordinateSystem>(source),
				dynamic_pointer_cast<VerticalCoordinateSystem>(target),
				options.selectOperation(source->GetName(), target->GetName(), transformations),
				inverse);
		}

		if (transformations.size() == 1)
		{
			return CreateCoordinateTransformBetweenGeographicVerticalSystems(
				dynamic_pointer_cast<GeographicCoordinateSystem>(source),
				dynamic_pointer_cast<VerticalCoordinateSystem>(target),
				transformations[0].Code,
				inverse);
		}

		throw TransformationNotFoundException(std::format("No transformations between the coordinate system {} and {} have been found.", source->GetName().c_str(), target->GetName().c_str()));
	}

	auto CoordinateTransformationAuthorityFactory::CreateCoordinateTransformBetweenGeographicVerticalSystems(std::shared_ptr<GeographicCoordinateSystem> const& source, std::shared_ptr<VerticalCoordinateSystem> const& target, int operationCode, bool inverse) const -> std::shared_ptr<CoordinateTransformation>
	{
		operationCode = ResolveOperationAlias(operationCode);
		if (inverse)
		{
			return SetTransformationAccuracyFromCatalogueOperation(make_shared<CoordinateTransformation>(
				_provider->GetCoordinateOperationName(operationCode),
				_provider->GetCoordinateOperationDescription(operationCode),
				_provider->GetAreaName(_provider->GetCoordinateOperationAreaOfUse(operationCode)),
				target,
				source,
				CreateMathTransform(operationCode)->GetInverse(),
				operationCode));
		}

		return SetTransformationAccuracyFromCatalogueOperation(make_shared<CoordinateTransformation>(
			_provider->GetCoordinateOperationName(operationCode),
			_provider->GetCoordinateOperationDescription(operationCode),
			_provider->GetAreaName(_provider->GetCoordinateOperationAreaOfUse(operationCode)),
			source,
			target,
			CreateMathTransform(operationCode),
			operationCode));
	}

	auto CoordinateTransformationAuthorityFactory::CreateFromCoordinateSystems(std::shared_ptr<CoordinateSystem> const& source, std::shared_ptr<CoordinateSystem> const& target) const -> std::shared_ptr<ICoordinateTransformation>
	{
		return CreateFromCoordinateSystems(source, target, {});
	}

	auto CoordinateTransformationAuthorityFactory::StaticCreateFromCoordinateSystemsCodes(int sourceCode, int targetCode) const -> std::shared_ptr<ICoordinateTransformation>
	{
		return CreateFromCoordinateSystems(
			GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(sourceCode),
			GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(targetCode),
			{});
	}

	auto CoordinateTransformationAuthorityFactory::StaticCreateFromCoordinateSystemsCodes(int sourceCode, int targetCode, CoordinateTransformationOptions const& options) const -> std::shared_ptr<ICoordinateTransformation>
	{
		return CreateFromCoordinateSystems(
			GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(sourceCode),
			GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(targetCode),
			options);
	}

	auto CoordinateTransformationAuthorityFactory::CreateCoordinateTransformWithinSameCrs(std::shared_ptr<HorizontalCoordinateSystem> const& source, std::shared_ptr<HorizontalCoordinateSystem> const& target) -> std::shared_ptr<CoordinateTransformation>
	{
		if (source->GetAxis(0).GetOrientation() == target->GetAxis(0).GetOrientation() && source->GetAxis(1).GetOrientation() == target->GetAxis(1).GetOrientation())
			return SetTransformationAccuracy(make_shared<CoordinateTransformation>("", "", "", source, target, Affine::AffineMainDiagonalTransform(1.0, source->GetDimension())), 0.0);

		if (3 == source->GetDimension())
			return SetTransformationAccuracy(make_shared<CoordinateTransformation>("", "", "", source, target, Affine::TransformXyzToYxz()), 0.0);

		return SetTransformationAccuracy(make_shared<CoordinateTransformation>("", "", "", source, target, Affine::AffineSwapAxesTransform(2)), 0.0);
	}
}
