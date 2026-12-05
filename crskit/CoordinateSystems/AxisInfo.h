#pragma once

#include <algorithm>
#include <compare>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "../StringUtil.h"
#include "../TokenWkt.h"
#include "AxisOrientationEnum.h"

namespace CrsKit::CoordinateSystems
{
	class AxisInfo final
	{
		std::string _name;
		AxisOrientationEnum _orientation;

	public:
		AxisInfo() = default;

		AxisInfo(std::string const& name, AxisOrientationEnum orientation)
			: _name{name}
			, _orientation{orientation}
		{
		}

		auto operator<=>(AxisInfo const&) const = default;

		// The AXIS children of token in coordinate order. A WKT 2 AXIS can carry ORDER[n], the position n (from 1) of the axis
		// in the coordinate tuple, and the text can list the axes in another order; an AXIS without ORDER uses its one-based position among the
		// AXIS children as its sort key.
		static auto GetAxisNodesInCoordinateOrder(Wkt::TokenWkt const& token) -> std::vector<Wkt::TokenWkt const*>
		{
			std::vector<std::pair<int, Wkt::TokenWkt const*>> positionsAndAxisNodes;
			for (std::size_t childIndex = 0; childIndex < token.GetChildCount(); ++childIndex)
			{
				auto const& child = token.GetChild(childIndex);
				if (0 != compareNoCase(child.GetName().c_str(), "AXIS"))
					continue;
				auto const writtenPosition = static_cast<int>(positionsAndAxisNodes.size()) + 1;
				positionsAndAxisNodes.emplace_back(child.HasChild("ORDER") ? child.GetChild("ORDER").GetChild(0).GetInt() : writtenPosition, &child);
			}
			std::ranges::stable_sort(positionsAndAxisNodes, {}, [](auto const& positionAndAxisNode) { return positionAndAxisNode.first; });

			std::vector<Wkt::TokenWkt const*> axisNodes;
			for (auto const& [position, axisNode] : positionsAndAxisNodes)
				axisNodes.push_back(axisNode);
			return axisNodes;
		}

		static auto FromWkt(Wkt::TokenWkt const& tokenPROJCS) -> std::vector<AxisInfo>
		{
			std::vector<AxisInfo> axis;

			for (auto const* axisNode : GetAxisNodesInCoordinateOrder(tokenPROJCS))
			{
				try
				{
					auto const orientationName = axisNode->GetChild(1).GetString();
					AxisOrientationEnum orientation;

					if (0 == compareNoCase(orientationName.c_str(), "NORTH"))
						orientation = AxisOrientationEnum::North;
					else if (0 == compareNoCase(orientationName.c_str(), "SOUTH"))
						orientation = AxisOrientationEnum::South;
					else if (0 == compareNoCase(orientationName.c_str(), "EAST"))
						orientation = AxisOrientationEnum::East;
					else if (0 == compareNoCase(orientationName.c_str(), "WEST"))
						orientation = AxisOrientationEnum::West;
					else if (0 == compareNoCase(orientationName.c_str(), "UP"))
						orientation = AxisOrientationEnum::Up;
					else if (0 == compareNoCase(orientationName.c_str(), "DOWN"))
						orientation = AxisOrientationEnum::Down;
					else
						orientation = AxisOrientationEnum::Other;

					axis.push_back(AxisInfo(axisNode->GetChild(0).GetString(), orientation));
				}
				catch (...)
				{
				}
			}

			return axis;
		}

	public:
		auto GetName() const -> std::string { return _name; }
		auto SetName(std::string const& name) -> void { _name = name; }

		auto GetOrientation() const -> AxisOrientationEnum { return _orientation; }
		auto SetOrientation(AxisOrientationEnum orientation) -> void { _orientation = orientation; }

		auto GetWkt() const -> std::string
		{
			return std::format("AXIS[\"{}\",{}]",
						GetName().c_str(),
						ToString(GetOrientation()).c_str());
		}

		auto CompareTo(AxisInfo const& obj) const -> int
		{
			auto const value = compareNoCase(_name.c_str(), obj._name.c_str());
			if (0 != value)
				return value;

			return static_cast<int>(_orientation) - static_cast<int>(obj.GetOrientation());
		}
	};
}
