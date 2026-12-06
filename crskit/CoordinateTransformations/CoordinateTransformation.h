#pragma once

#include <memory>
#include <optional>
#include <string>

#include "../CrsKitExport.h"
#include "../CoordinateSystems/CoordinateSystem.h"
#include "ICoordinateTransformation.h"
#include "IMathTransform.h"

namespace CrsKit::CoordinateTransformations
{
	class _modeCrsKit CoordinateTransformation final : public ICoordinateTransformation
	{
#pragma region Private fields
		std::string _name;
		std::string _comentarios;
		std::string _areaOfUse;
		// EPSG coordinate-operation code, or 0 when this transformation is synthetic
		// (axis/unit change, composed projections, user-resolved) and carries no authority code.
		int _authorityCode{};
		std::shared_ptr<CoordinateSystems::CoordinateSystem> _sourceCoordinateSystem;
		std::shared_ptr<CoordinateSystems::CoordinateSystem> _targetCoordinateSystem;
		std::shared_ptr<IMathTransform> _transformation;
		// Optionally keeps a precomputed inverse math-transform alive (3D/compound case) so that
		// GetMathTransform()->GetInverse() returns it without a shared_ptr cycle between the direct
		// and inverse ConcatenatedTransform (which cache each other weakly).
		std::shared_ptr<IMathTransform> _inverseTransformation;
		// Accuracy in metres; std::nullopt, the value of a new object, means unknown.
		std::optional<double> _accuracy;
#pragma endregion
#pragma region Internal fields

	public:
		CoordinateTransformation(std::string const& name, std::string const& comentarios, std::string const& areaOfUse, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& sourceCoordinateSystem, std::shared_ptr<CoordinateSystems::CoordinateSystem> const& targetCoordinateSystem, std::shared_ptr<IMathTransform> const& transformation, int authorityCode = 0);

		void SetInverseMathTransform(std::shared_ptr<IMathTransform> const& inverse) { _inverseTransformation = inverse; }
		// Returns the inverse math transform set with SetInverseMathTransform; nullptr when none was set.
		[[nodiscard]] auto GetInverseMathTransform() const -> std::shared_ptr<IMathTransform> { return _inverseTransformation; }
		void SetAccuracy(std::optional<double> accuracy) { _accuracy = accuracy; }
#pragma endregion
#pragma region ICoordinateTransformation members

	public:
		auto GetName() const -> std::string override;

		auto GetAuthority() const -> std::string override;

		auto GetAuthorityCode() const -> std::string override;

		auto GetRemarks() const -> std::string override;

		auto GetAreaOfUse() const -> std::string override;

		auto GetTransformType() const -> TransformType override;

		auto GetSourceCS() const -> std::shared_ptr<CoordinateSystems::ICoordinateSystem> override;

		auto GetTargetCS() const -> std::shared_ptr<CoordinateSystems::ICoordinateSystem> override;

		auto GetMathTransform() const -> std::shared_ptr<IMathTransform> override;

		auto GetAccuracy() const -> std::optional<double> override { return _accuracy; }
#pragma endregion
	};

	// Accuracy in metres of two consecutive steps: the sum of their accuracies; std::nullopt when either is unknown.
	[[nodiscard]] inline auto AddAccuracies(std::optional<double> firstAccuracy, std::optional<double> secondAccuracy) -> std::optional<double>
	{
		if (!firstAccuracy || !secondAccuracy)
			return std::nullopt;
		return *firstAccuracy + *secondAccuracy;
	}

	// Sets the accuracy of transformation and returns transformation.
	inline auto SetTransformationAccuracy(std::shared_ptr<CoordinateTransformation> transformation, std::optional<double> accuracy) -> std::shared_ptr<CoordinateTransformation>
	{
		transformation->SetAccuracy(accuracy);
		return transformation;
	}
}
