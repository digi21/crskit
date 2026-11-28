#include "pch.h"
#include "Ntv2.h"
#include "../../CrsContext.h"

#include <cstring>
#include <limits>

using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::Math;
using namespace std;

namespace CrsKit::CoordinateTransformations::Algorithms
{
	auto sgn(double x) -> int
	{
		if (0.0 == x)
			return 0;
		if (0.0 > x)
			return -1;
		return 1;
	}

	auto Fix(double x) -> int
	{
		return sgn(x) * static_cast<int>(abs(x));
	}

	auto Ntv2Grid::GetFileName() const -> std::string
	{
		return _fileName;
	}

	namespace
	{
		static_assert(sizeof(GridHeader) == 11 * 16);
		static_assert(sizeof(SubGridHeader) == 11 * 16);
		static_assert(sizeof(Node) == 16);

		// Reads the whole grid file; throws GridFileNotFoundException when it cannot be opened.
		auto ReadGridFile(std::string const& file) -> std::vector<std::byte>
		{
			std::string const filePath = GetDefaultContext()->dataDirectory + file;

			std::ifstream is(CreatePathFromUtf8(filePath), std::ios::binary);

			if (!is.is_open())
				throw CrsKit::GridFileNotFoundException{ file, filePath };

			is.seekg(0, std::ios::end);
			auto const size = is.tellg();
			is.seekg(0, std::ios::beg);

			std::vector<std::byte> bytes(size > 0 ? static_cast<std::size_t>(size) : 0);
			if (!is || (!bytes.empty() && !is.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))))
				throw UnsupportedFormatException(std::format("Could not read the file: {}. Its format may be incorrect.", filePath.c_str()));

			return bytes;
		}

		// Text of an 8-byte header field with non-printable bytes replaced by '?', for exception messages.
		auto FormatHeaderFieldForException(char const* field) -> std::string
		{
			std::string text(field, 8);
			for (auto& c : text)
				if (c < 0x20 || c > 0x7e)
					c = '?';
			return text;
		}
	}

	Ntv2Grid::Ntv2Grid(std::string const& file)
		: Ntv2Grid(ReadGridFile(file), file)
	{
	}

	Ntv2Grid::Ntv2Grid(std::span<std::byte const> bytes, std::string name, Ntv2Limits limits)
		: _fileName{ std::move(name) }
	{
		auto const throwMalformedGridException = [this](std::string const& detail)
		{
			throw UnsupportedFormatException(std::format("The NTv2 grid \"{}\" is malformed: {}.", _fileName, detail));
		};

		if (bytes.size() < sizeof(GridHeader))
			throwMalformedGridException(std::format("the data has {} bytes, fewer than the {} bytes of the overview header", bytes.size(), sizeof(GridHeader)));

		std::memcpy(&_cab, bytes.data(), sizeof(GridHeader));

		if (_cab.NUM_OREC != 11)
			throwMalformedGridException(std::format("NUM_OREC is {}, expected 11", _cab.NUM_OREC));
		if (_cab.NUM_SREC != 11)
			throwMalformedGridException(std::format("NUM_SREC is {}, expected 11", _cab.NUM_SREC));
		if (_cab.NUM_FILE < 1)
			throwMalformedGridException(std::format("NUM_FILE is {}, expected at least 1", _cab.NUM_FILE));
		if (_cab.NUM_FILE > limits.maximumSubgridCount)
			throw LimitExceededException(std::format("The NTv2 grid \"{}\" has {} subgrids (NUM_FILE), more than the limit of {}.",
				_fileName, _cab.NUM_FILE, limits.maximumSubgridCount));
		// Some grids pad GS_TYPE with a NUL instead of a blank.
		if (std::memcmp(_cab.GS_TYPE, "SECONDS", 7) != 0 || (_cab.GS_TYPE[7] != ' ' && _cab.GS_TYPE[7] != '\0'))
			throwMalformedGridException(std::format("GS_TYPE is \"{}\", expected \"SECONDS\" followed by a space or a zero byte", FormatHeaderFieldForException(_cab.GS_TYPE)));

		// Each subgrid occupies at least its header, so NUM_FILE is bounded by the size of the data.
		if (static_cast<std::uint64_t>(_cab.NUM_FILE) * sizeof(SubGridHeader) > bytes.size() - sizeof(GridHeader))
			throwMalformedGridException(std::format("NUM_FILE is {}, but the data cannot hold that many subgrid headers", _cab.NUM_FILE));

		_subGrids.reserve(static_cast<std::size_t>(_cab.NUM_FILE));

		auto offset = sizeof(GridHeader);
		std::int64_t nodeCount{};
		for (auto i = 0; i < _cab.NUM_FILE; i++)
		{
			if (bytes.size() - offset < sizeof(SubGridHeader))
				throwMalformedGridException(std::format("the header of subgrid {} is truncated", i));

			SubGrid subGrid{};
			std::memcpy(&subGrid.CabSub, bytes.data() + offset, sizeof(SubGridHeader));
			offset += sizeof(SubGridHeader);

			auto const& header = subGrid.CabSub;
			auto const subgridDescription = std::format("subgrid {} (SUB_NAME \"{}\")", i, FormatHeaderFieldForException(header.SUB_NAME));

			if (!std::isfinite(header.S_LAT) || !std::isfinite(header.N_LAT) || !std::isfinite(header.E_LONG) || !std::isfinite(header.W_LONG))
				throwMalformedGridException(std::format("{}: S_LAT, N_LAT, E_LONG and W_LONG must be finite", subgridDescription));
			if (!(header.LAT_INC > 0.0) || !std::isfinite(header.LAT_INC))
				throwMalformedGridException(std::format("{}: LAT_INC is {}, expected a finite value greater than 0", subgridDescription, header.LAT_INC));
			if (!(header.LONG_INC > 0.0) || !std::isfinite(header.LONG_INC))
				throwMalformedGridException(std::format("{}: LONG_INC is {}, expected a finite value greater than 0", subgridDescription, header.LONG_INC));
			if (!(header.S_LAT < header.N_LAT))
				throwMalformedGridException(std::format("{}: S_LAT ({}) must be less than N_LAT ({})", subgridDescription, header.S_LAT, header.N_LAT));
			if (!(header.E_LONG < header.W_LONG))
				throwMalformedGridException(std::format("{}: E_LONG ({}) must be less than W_LONG ({})", subgridDescription, header.E_LONG, header.W_LONG));

			auto const latitudeStepCount = (header.N_LAT - header.S_LAT) / header.LAT_INC;
			auto const longitudeStepCount = (header.W_LONG - header.E_LONG) / header.LONG_INC;
			constexpr auto maximumStepCount = 2147483647.0;
			if (!(latitudeStepCount <= maximumStepCount) || !(longitudeStepCount <= maximumStepCount))
				throwMalformedGridException(std::format("{}: LAT_INC and LONG_INC are too small for the extent of the subgrid", subgridDescription));

			// Round (not truncate) the node count: the increment may not divide the span exactly in
			// floating point (e.g. 119.99999 instead of 120), which would drop a whole row/column.
			auto const latitudeCount = 1 + std::llround(latitudeStepCount);
			auto const longitudeCount = 1 + std::llround(longitudeStepCount);
			if (header.GSCOUNT != latitudeCount * longitudeCount)
				throwMalformedGridException(std::format("{}: GS_COUNT is {}, but the extent and the increments give {} x {} = {} nodes",
					subgridDescription, header.GSCOUNT, latitudeCount, longitudeCount, latitudeCount * longitudeCount));

			nodeCount += header.GSCOUNT;
			if (nodeCount > limits.maximumNodeCount)
				throw LimitExceededException(std::format("The NTv2 grid \"{}\" has more than {} nodes (the total of GS_COUNT reaches {} in subgrid {}).",
					_fileName, limits.maximumNodeCount, nodeCount, i));

			auto const nodeBytes = static_cast<std::size_t>(header.GSCOUNT) * sizeof(Node);
			if (bytes.size() - offset < nodeBytes)
				throwMalformedGridException(std::format("{}: the data holds fewer than the {} bytes of the {} nodes declared by GS_COUNT", subgridDescription, nodeBytes, header.GSCOUNT));

			subGrid.nLats = static_cast<int>(latitudeCount);
			subGrid.nLons = static_cast<int>(longitudeCount);
			subGrid.NodeSet.resize(static_cast<std::size_t>(header.GSCOUNT));
			std::memcpy(subGrid.NodeSet.data(), bytes.data() + offset, nodeBytes);
			offset += nodeBytes;

			_subGrids.push_back(std::move(subGrid));
		}
	}

	auto Ntv2Grid::SelectSubGrid(double latitudeSeconds, double positiveWestLongitudeSeconds) const -> int
	{
		auto selectedSubgridIndex = -1;
		auto smallestLatitudeIncrement = std::numeric_limits<double>::infinity();
		for (auto subgridIndex = 0; subgridIndex < static_cast<int>(_subGrids.size()); subgridIndex++)
		{
			auto const& header = _subGrids[subgridIndex].CabSub;
			if (latitudeSeconds > header.N_LAT || latitudeSeconds < header.S_LAT)
				continue;
			if (positiveWestLongitudeSeconds > header.W_LONG || positiveWestLongitudeSeconds < header.E_LONG)
				continue;
			// A tie keeps the lowest index because the comparison is strict.
			if (header.LAT_INC < smallestLatitudeIncrement)
			{
				smallestLatitudeIncrement = header.LAT_INC;
				selectedSubgridIndex = subgridIndex;
			}
		}
		return selectedSubgridIndex;
	}

	auto Ntv2Grid::Direct(vector<Point3D<double>> const& points) const -> vector<Point3D<double>>
	{
		auto const maxPoints = points.size();
		vector<Point3D<double>> result;
		result.reserve(maxPoints);

		for (size_t i = 0; i < maxPoints; i++)
			result.push_back(Direct(points[i]));

		return result;
	}

	auto Ntv2Grid::Direct(Point3D<double> const& coordinate) const -> Point3D<double>
	{
		if (!std::isfinite(coordinate.x) || !std::isfinite(coordinate.y))
			throw CoordinateOutsideDomainException(std::format("Non-finite geographical coordinates passed to the geoid model file: \"{}\".", _fileName.c_str()));

		auto LonF = coordinate.x;
		auto LatF = coordinate.y;

		LonF = LonF * 3600;
		LatF = LatF * 3600;

		LonF = -LonF;   // We change its sign. (Does not modify the original data)
		auto const selectedSubgridIndex = SelectSubGrid(LatF, LonF); // Subgrid with the smallest LAT_INC containing the point

		if (-1 == selectedSubgridIndex) {
			throw CoordinateOutsideDomainException(std::format(
				"The geographical coordinates Longitude={:f}, Latitude={:f} are outside the range covered by the geoid model file: \"{}\".",
				coordinate.x,
				coordinate.y,
				_fileName.c_str()));
		}

		//We compute the row and column where the point is
		auto const row = Fix((LatF - _subGrids[selectedSubgridIndex].CabSub.S_LAT) / _subGrids[selectedSubgridIndex].CabSub.LAT_INC);
		auto const col = Fix((LonF - _subGrids[selectedSubgridIndex].CabSub.E_LONG) / _subGrids[selectedSubgridIndex].CabSub.LONG_INC);
		// Clamp the +1 neighbour on BOTH axes. Previously only the row (row+1) was clamped while
		// the column (col+1) was not, so a point on the eastern edge read the first node of the
		// next row instead of the edge node.
		auto const col1 = cellUpperClamped(col, _subGrids[selectedSubgridIndex].nLons);
		auto const row1 = cellUpperClamped(row, _subGrids[selectedSubgridIndex].nLats);
		int p[4];
		p[0] = _subGrids[selectedSubgridIndex].nLons * row + col;
		p[1] = _subGrids[selectedSubgridIndex].nLons * row + col1;
		p[2] = _subGrids[selectedSubgridIndex].nLons * row1 + col;
		p[3] = _subGrids[selectedSubgridIndex].nLons * row1 + col1;

		Node point[4];

		point[0] = _subGrids[selectedSubgridIndex].NodeSet[p[0]];
		point[1] = _subGrids[selectedSubgridIndex].NodeSet[p[1]];
		point[2] = _subGrids[selectedSubgridIndex].NodeSet[p[2]];
		point[3] = _subGrids[selectedSubgridIndex].NodeSet[p[3]];

		auto const lata = _subGrids[selectedSubgridIndex].CabSub.S_LAT + row * _subGrids[selectedSubgridIndex].CabSub.LAT_INC;
		auto const lona = _subGrids[selectedSubgridIndex].CabSub.E_LONG + col * _subGrids[selectedSubgridIndex].CabSub.LONG_INC;
		auto const y = (LatF - lata) / _subGrids[selectedSubgridIndex].CabSub.LAT_INC;
		auto const x = (LonF - lona) / _subGrids[selectedSubgridIndex].CabSub.LONG_INC;

		// Bilinear over the cell (x,y already normalised to [0,1]); same single evaluator as the rest.
		auto const ip = Interpolations<double>::BilinearInterpolation(
			point[0].ilat, point[1].ilat, point[2].ilat, point[3].ilat, 0, 1, 0, 1, x, y);
		auto LatT = LatF + ip;

		auto const ib = Interpolations<double>::BilinearInterpolation(
			point[0].ilon, point[1].ilon, point[2].ilon, point[3].ilon, 0, 1, 0, 1, x, y);
		auto LonT = LonF + ib;

		LonT = -LonT;

		LatT = LatT / 3600;
		LonT = LonT / 3600;

		return { LonT, LatT, coordinate.z };
	}

	auto Ntv2Grid::Direct(std::vector<double> const& coordinate) const -> std::vector<double>
	{
		if (!std::isfinite(coordinate[0]) || !std::isfinite(coordinate[1]))
			throw CoordinateOutsideDomainException(std::format("Non-finite geographical coordinates passed to the geoid model file: \"{}\".", _fileName.c_str()));

		auto LonF = coordinate[0];
		auto LatF = coordinate[1];

		LonF = LonF * 3600;
		LatF = LatF * 3600;

		LonF = -LonF;   // We change its sign. (Does not modify the original data)
		auto const selectedSubgridIndex = SelectSubGrid(LatF, LonF); // Subgrid with the smallest LAT_INC containing the point

		if (-1 == selectedSubgridIndex) {
			throw CoordinateOutsideDomainException(std::format(
				"The geographical coordinates Longitude={:f}, Latitude={:f} are outside the range covered by the geoid model file: \"{}\".",
				coordinate[0],
				coordinate[1],
				_fileName.c_str()));
		}

		//We compute the row and column where the point is
		auto const row = Fix((LatF - _subGrids[selectedSubgridIndex].CabSub.S_LAT) / _subGrids[selectedSubgridIndex].CabSub.LAT_INC);
		auto const col = Fix((LonF - _subGrids[selectedSubgridIndex].CabSub.E_LONG) / _subGrids[selectedSubgridIndex].CabSub.LONG_INC);
		// Clamp the +1 neighbour on BOTH axes. Previously only the row (row+1) was clamped while
		// the column (col+1) was not, so a point on the eastern edge read the first node of the
		// next row instead of the edge node.
		auto const col1 = cellUpperClamped(col, _subGrids[selectedSubgridIndex].nLons);
		auto const row1 = cellUpperClamped(row, _subGrids[selectedSubgridIndex].nLats);
		int p[4];
		p[0] = _subGrids[selectedSubgridIndex].nLons * row + col;
		p[1] = _subGrids[selectedSubgridIndex].nLons * row + col1;
		p[2] = _subGrids[selectedSubgridIndex].nLons * row1 + col;
		p[3] = _subGrids[selectedSubgridIndex].nLons * row1 + col1;

		Node point[4];

		point[0] = _subGrids[selectedSubgridIndex].NodeSet[p[0]];
		point[1] = _subGrids[selectedSubgridIndex].NodeSet[p[1]];
		point[2] = _subGrids[selectedSubgridIndex].NodeSet[p[2]];
		point[3] = _subGrids[selectedSubgridIndex].NodeSet[p[3]];

		auto const lata = _subGrids[selectedSubgridIndex].CabSub.S_LAT + row * _subGrids[selectedSubgridIndex].CabSub.LAT_INC;
		auto const lona = _subGrids[selectedSubgridIndex].CabSub.E_LONG + col * _subGrids[selectedSubgridIndex].CabSub.LONG_INC;
		auto const y = (LatF - lata) / _subGrids[selectedSubgridIndex].CabSub.LAT_INC;
		auto const x = (LonF - lona) / _subGrids[selectedSubgridIndex].CabSub.LONG_INC;

		// Bilinear over the cell (x,y already normalised to [0,1]); same single evaluator as the rest.
		auto const ip = Interpolations<double>::BilinearInterpolation(
			point[0].ilat, point[1].ilat, point[2].ilat, point[3].ilat, 0, 1, 0, 1, x, y);
		auto LatT = LatF + ip;

		auto const ib = Interpolations<double>::BilinearInterpolation(
			point[0].ilon, point[1].ilon, point[2].ilon, point[3].ilon, 0, 1, 0, 1, x, y);
		auto LonT = LonF + ib;

		LonT = -LonT;

		LatT = LatT / 3600;
		LonT = LonT / 3600;

		return { LonT, LatT };
	}


	auto Ntv2Grid::Inverse(vector<Point3D<double>> const& points) const -> vector<Point3D<double>>
	{
		auto const maxPoints = points.size();
		vector<Point3D<double>> result;
		result.resize(maxPoints);

		for (size_t i = 0; i < maxPoints; i++)
		{
			auto const t(points[i]);
			auto f(points[i]);

			auto iter = 0;                                   //counter de iteraciones
			constexpr auto tol = 0.0001 * M_PI / 180 / 3600; //we stop at the ten-thousandth of a second

			Point3D<double> computed;
			do
			{
				computed = Direct(f);

				f.x = f.x - (computed.x - t.x);
				f.y = f.y - (computed.y - t.y);
				iter = iter + 1;
			} while (iter < 15 && (abs(computed.x - t.x) > tol || abs(computed.y - t.y) > tol));

			result[i] = f;
		}

		return result;
	}

	auto Ntv2Grid::Inverse(std::vector<double> const& coordinate) const -> std::vector<double>
	{
		vector<double> t;
		t.resize(2);
		t[0] = coordinate[0];
		t[1] = coordinate[1];

		vector<double> f;
		f.resize(2);
		f[0] = coordinate[0];
		f[1] = coordinate[1];

		auto iter = 0;                                   //counter de iteraciones
		constexpr auto tol = 0.0001 * M_PI / 180 / 3600; //we stop at the ten-thousandth of a second

		std::vector<double> computed;
		do
		{
			computed = Direct(f);

			f[0] = f[0] - (computed[0] - t[0]);
			f[1] = f[1] - (computed[1] - t[1]);
			iter = iter + 1;
		} while (iter < 15 && (abs(computed[0] - t[0]) > tol || abs(computed[1] - t[1]) > tol));

		return f;
	}

	Ntv2::Ntv2(std::string const& latitudeAndLongitudeDifferenceFile)
		: _file{new Ntv2Grid(latitudeAndLongitudeDifferenceFile)}
		, _inverse{ false }
	{
	}

	Ntv2::Ntv2(std::string const& latitudeAndLongitudeDifferenceFile, bool inverse)
		: _file{new Ntv2Grid(latitudeAndLongitudeDifferenceFile)}
		, _inverse{inverse}
	{
	}

	Ntv2::Ntv2(std::shared_ptr<IProjection> const& parameters, bool inverse)
		: _file{new Ntv2Grid(get<std::string>(parameters->GetParameter("Latitude_and_longitude_difference_file").GetValue()))}
		, _inverse{inverse}
	{
	}

	Ntv2::Ntv2(std::shared_ptr<IProjection> const& parameters)
		: _file{new Ntv2Grid(get<std::string>(parameters->GetParameter("Latitude_and_longitude_difference_file").GetValue()))}
		, _inverse{ false }
	{
	}
#pragma endregion

#pragma region IMathTransform members
	auto Ntv2::GetWkt() const -> std::string
	{
		if (_inverse)
			return std::format("INVERSE_MT[PARAM_MT[\"ntv2\", PARAMETER[\"Latitude_and_longitude_difference_file\", {}]]]",
				_file->GetFileName().c_str());

		return std::format("PARAM_MT[\"ntv2\", PARAMETER[\"Latitude_and_longitude_difference_file\", {}]]",
			_file->GetFileName().c_str());
	}

	auto Ntv2::GetSourceDimension() const -> int
	{
		return 2;
	}

	auto Ntv2::GetTargetDimension() const -> int
	{
		return 2;
	}

	auto Ntv2::GetIsIdentity() const -> bool
	{
		return false;
	}

	auto Ntv2::Transform(std::vector<double> const& point) const -> std::vector<double>
	{
		if (point.size() != this->GetSourceDimension())
			throw DimensionMismatchException(std::format("The point passed by parameters does not have {} dimensions", this->GetSourceDimension()));

		if (!_inverse)
			return _file->Direct(point);

		return _file->Inverse(point);
	}

	auto Ntv2::GetInverse() -> std::shared_ptr<IMathTransform>
	{
		return make_shared<Ntv2>(_file->GetFileName(), !_inverse);
	}
#pragma endregion
}
