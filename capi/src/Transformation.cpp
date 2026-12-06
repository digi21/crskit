#include "CApiInternal.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <optional>
#include <vector>

using namespace CrsKit;
using namespace CrsKit::CoordinateTransformations;
using namespace CrsKitC;

namespace
{
	// The candidates of the factory for a datum change, the operations that it chooses among without selectOperation: those of
	// FindDatumOperationCandidates between the geographic 2D CRS of source and that of target, without the operations whose
	// method crskit does not implement. When none is implemented, every operation of the direction that the factory chooses,
	// so that the caller sees the methods; crskit_transformation_create fails for them.
	auto ListCandidateOperations(LibraryState& state, crskit_crs const& source, crskit_crs const& target) -> std::vector<CoordinateOperation>
	{
		auto const sourceCode = source.info.geographic_epsg_code;
		auto const targetCode = target.info.geographic_epsg_code;
		if (0 == sourceCode || 0 == targetCode || sourceCode == targetCode)
			return {};

		auto operations = Epsg::FindDatumOperationCandidates(*state.provider, sourceCode, targetCode).Operations;
		if (std::ranges::any_of(operations, Epsg::IsOperationImplemented))
			std::erase_if(operations, [](CoordinateOperation const& operation) { return !Epsg::IsOperationImplemented(operation); });
		return operations;
	}

	auto ContainsOperation(std::vector<CoordinateOperation> const& operations, int code) -> bool
	{
		return std::ranges::any_of(operations, [code](CoordinateOperation const& operation) { return operation.Code == code; });
	}

	auto ParseOperationCode(std::string const& text) -> int
	{
		int code{};
		auto const [end, error] = std::from_chars(text.data(), text.data() + text.size(), code);
		return std::errc{} == error && end == text.data() + text.size() ? code : 0;
	}

	auto RequireTransformation(crskit_transformation const* transformation) -> crskit_transformation const&
	{
		RequireNotNull(transformation, "transformation");
		return *transformation;
	}

	// Computes the inverse when the handle is created, so that no transform creates objects later.
	auto ComputeInverseTransformAndStoreFailure(crskit_transformation& handle) -> void
	{
		try
		{
			handle.inverseMathTransform = handle.mathTransform->GetInverse();
			if (nullptr == handle.inverseMathTransform)
				throw OperationNotSupportedException{ "The transformation has no inverse." };
		}
		catch (...)
		{
			handle.inverseMathTransform = nullptr;
			handle.inverseStatus = StatusOfCurrentException(handle.inverseErrorMessage);
		}
	}

	// Body of crskit_transformation_create and crskit_transformation_create_with_options. The caller holds the library mutex.
	auto CreateTransformationHandle(LibraryState& state, crskit_crs const* source, crskit_crs const* target, int32_t operationEpsgCode,
		bool trimOutputToTargetDimension, crskit_transformation** transformation) -> crskit_status
	{
		RequireNotNull(transformation, "transformation");
		*transformation = nullptr;
		RequireNotNull(source, "source");
		RequireNotNull(target, "target");
		if (operationEpsgCode < 0)
			ThrowInvalidArgument(std::format("operation_epsg_code is {}; it must be 0 or an EPSG code.", operationEpsgCode));
		RequireInitialized(state);

		auto const candidates = ListCandidateOperations(state, *source, *target);
		auto const notApplicable = [&]
		{
			return ApiError{ CRSKIT_E_OPERATION_NOT_APPLICABLE,
				std::format("The EPSG operation {} is not among the candidate operations for the transformation from '{}' to '{}'.",
					operationEpsgCode, source->crs->GetName(), target->crs->GetName()) };
		};

		CoordinateTransformationOptions options;
		options.trimOutputToTargetDimension = trimOutputToTargetDimension;
		std::optional<int> selectedCode;
		if (0 != operationEpsgCode)
		{
			// The operations that the factory offers decide whether the code applies, not the candidates of the list, which hold
			// only the operations between the geographic CRSs of the datums. The check after creation rejects the requested code when
			// selectOperation did not receive it and the created transformation has another code.
			options.selectOperation = [&](std::string const&, std::string const&, std::vector<CoordinateOperation> const& operations) -> int
			{
				if (!ContainsOperation(operations, operationEpsgCode))
					throw notApplicable();
				selectedCode = operationEpsgCode;
				return operationEpsgCode;
			};
		}

		auto created = GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(source->crs, target->crs, options);
		if (nullptr == created)
			throw TransformationNotFoundException{ std::format("No transformation from '{}' to '{}' was found.", source->crs->GetName(), target->crs->GetName()) };

		auto usedCode = selectedCode.value_or(0);
		if (0 == usedCode)
			usedCode = ParseOperationCode(created->GetAuthorityCode());
		if (0 == usedCode && 1 == candidates.size())
			usedCode = candidates[0].Code;
		if (0 != operationEpsgCode && usedCode != operationEpsgCode)
			throw notApplicable();

		auto handle = std::make_unique<crskit_transformation>();
		handle->source = source->crs;
		handle->target = target->crs;
		handle->coordinateTransformation = created;
		handle->mathTransform = created->GetMathTransform();
		ComputeInverseTransformAndStoreFailure(*handle);

		auto& info = handle->info;
		info.struct_size = sizeof(crskit_transformation_info);
		info.source_dimension = handle->mathTransform->GetSourceDimension();
		info.target_dimension = handle->mathTransform->GetTargetDimension();
		info.operation_epsg_code = usedCode;
		info.is_identity = handle->mathTransform->GetIsIdentity() ? 1 : 0;
		info.accuracy = created->GetAccuracy().value_or(kNaN);

		*transformation = handle.release();
		return CRSKIT_OK;
	}
}

extern "C"
{
	CRSKIT_C_API crskit_status crskit_list_operations(const crskit_crs* source, const crskit_crs* target,
		crskit_operation_info* operations, size_t capacity, size_t* count) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			RequireNotNull(source, "source");
			RequireNotNull(target, "target");
			RequireNotNull(count, "count");
			std::size_t stride{};
			if (0 != capacity)
			{
				RequireStructSize(operations, "operations");
				stride = operations->struct_size;
				if (0 != stride % alignof(crskit_operation_info))
					ThrowInvalidArgument(std::format("operations->struct_size is {}, not a multiple of {}.", stride, alignof(crskit_operation_info)));
			}
			RequireInitialized(state);

			auto const candidates = ListCandidateOperations(state, *source, *target);
			auto* bytes = reinterpret_cast<unsigned char*>(operations);
			for (std::size_t operationIndex = 0; operationIndex < std::min(capacity, candidates.size()); ++operationIndex)
			{
				auto const& operation = candidates[operationIndex];
				crskit_operation_info item{};
				item.epsg_code = operation.Code;
				item.method_epsg_code = operation.MethodCode;
				item.grid_files_missing = GetMissingGridFiles(operation).empty() ? 0 : 1;
				item.accuracy = operation.Accuracy.value_or(kNaN);
				item.south_latitude = item.north_latitude = item.west_longitude = item.east_longitude = kNaN;
				if (auto const& box = operation.AreaOfUseBoundingBox)
				{
					item.south_latitude = box->SouthBoundLatitudeDegrees;
					item.north_latitude = box->NorthBoundLatitudeDegrees;
					item.west_longitude = box->WestBoundLongitudeDegrees;
					item.east_longitude = box->EastBoundLongitudeDegrees;
				}
				WriteOutputStructureBytes(bytes + operationIndex * stride, stride, item);
			}
			*count = candidates.size();
			return CRSKIT_OK;
		});
	}

	CRSKIT_C_API crskit_status crskit_operation_get_name(int32_t operation_epsg_code, char* buffer, size_t buffer_size, size_t* required_size) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			RequireInitialized(state);
			auto const name = state.provider->GetCoordinateOperationName(operation_epsg_code);
			if (name.empty())
				throw AuthorityCodeNotFoundException{ std::format("The EPSG catalogue has no coordinate operation with code {}.", operation_epsg_code) };
			return WriteString(name, buffer, buffer_size, required_size);
		});
	}

	CRSKIT_C_API crskit_status crskit_operation_get_area_of_use_name(int32_t operation_epsg_code, char* buffer, size_t buffer_size, size_t* required_size) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			RequireInitialized(state);
			if (state.provider->GetCoordinateOperationName(operation_epsg_code).empty())
				throw AuthorityCodeNotFoundException{ std::format("The EPSG catalogue has no coordinate operation with code {}.", operation_epsg_code) };
			return WriteString(state.provider->GetAreaName(state.provider->GetCoordinateOperationAreaOfUse(operation_epsg_code)), buffer, buffer_size, required_size);
		});
	}

	CRSKIT_C_API crskit_status crskit_transformation_create(const crskit_crs* source, const crskit_crs* target,
		int32_t operation_epsg_code, crskit_transformation** transformation) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			return CreateTransformationHandle(state, source, target, operation_epsg_code, false, transformation);
		});
	}

	CRSKIT_C_API crskit_status crskit_transformation_create_with_options(const crskit_crs* source, const crskit_crs* target,
		const crskit_transformation_options* options, crskit_transformation** transformation) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState& state)
		{
			RequireNotNull(transformation, "transformation");
			*transformation = nullptr;
			auto const transformationOptions = nullptr == options ? crskit_transformation_options{} : ReadInputStructure(options, "options");
			return CreateTransformationHandle(state, source, target, transformationOptions.operation_epsg_code, 0 != transformationOptions.trim_output_to_target_dimension, transformation);
		});
	}

	CRSKIT_C_API crskit_status crskit_transformation_get_info(const crskit_transformation* transformation, crskit_transformation_info* info) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&]
		{
			auto const& handle = RequireTransformation(transformation);
			WriteOutputStructure(info, handle.info, "info");
			return CRSKIT_OK;
		});
	}

	CRSKIT_C_API crskit_status crskit_transformation_transform(const crskit_transformation* transformation, const double* source_coordinates,
		double* target_coordinates, size_t point_count, int32_t* point_status) noexcept
	{
		return InvokeAndConvertExceptionsToStatus([&]
		{
			auto const& handle = RequireTransformation(transformation);
			auto const sourceDimension = static_cast<std::size_t>(handle.info.source_dimension);
			auto const targetDimension = static_cast<std::size_t>(handle.info.target_dimension);
			RequireBatch(point_count, std::max(sourceDimension, targetDimension), source_coordinates, target_coordinates);
			if (sourceDimension != targetDimension && 0 != point_count && static_cast<void const*>(source_coordinates) == static_cast<void const*>(target_coordinates))
				ThrowInvalidArgument("source_coordinates and target_coordinates are the same array, but the dimensions differ.");

			auto const& mathTransform = *handle.mathTransform;
			std::vector<double> point(sourceDimension);
			return RunBatch(point_count, point_status,
				[&](std::size_t i)
				{
					auto const* input = source_coordinates + i * sourceDimension;
					if (!std::all_of(input, input + sourceDimension, [](double value) { return std::isfinite(value); }))
						throw CoordinateOutsideDomainException{ "The point has a non-finite coordinate." };
					point.assign(input, input + sourceDimension);
					auto const result = mathTransform.Transform(point);
					if (result.size() != targetDimension)
						throw DimensionMismatchException{ std::format("The transformation returned {} coordinates instead of {}.", result.size(), targetDimension) };
					if (!std::ranges::all_of(result, [](double value) { return std::isfinite(value); }))
						throw CoordinateOutsideDomainException{ "The result is not finite." };
					std::ranges::copy(result, target_coordinates + i * targetDimension);
				},
				[&](std::size_t i) { std::fill_n(target_coordinates + i * targetDimension, targetDimension, kNaN); });
		});
	}

	CRSKIT_C_API crskit_status crskit_transformation_create_inverse(const crskit_transformation* transformation, crskit_transformation** inverse) noexcept
	{
		return InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState&)
		{
			RequireNotNull(inverse, "inverse");
			*inverse = nullptr;
			auto const& forward = RequireTransformation(transformation);
			if (nullptr == forward.inverseMathTransform)
				throw ApiError{ forward.inverseStatus, forward.inverseErrorMessage };

			auto handle = std::make_unique<crskit_transformation>();
			handle->source = forward.target;
			handle->target = forward.source;
			handle->coordinateTransformation = forward.coordinateTransformation;
			handle->mathTransform = forward.inverseMathTransform;
			handle->inverseMathTransform = forward.mathTransform;
			handle->info = forward.info;
			handle->info.source_dimension = forward.info.target_dimension;
			handle->info.target_dimension = forward.info.source_dimension;
			handle->info.is_identity = handle->mathTransform->GetIsIdentity() ? 1 : 0;

			*inverse = handle.release();
			return CRSKIT_OK;
		});
	}

	CRSKIT_C_API void crskit_transformation_release(crskit_transformation* transformation) noexcept
	{
		if (nullptr == transformation)
			return;
		(void)InvokeUnderLibraryMutexAndConvertExceptionsToStatus([&](LibraryState&)
		{
			delete transformation;
			return CRSKIT_OK;
		});
	}
}
