// Transformations between CRSs: candidate operations, creation with and without an operation code, coordinates and inverse.

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "TestSupport.h"

using namespace CrsKitCTests;

namespace
{
	auto ListOperations(crskit_crs const* source, crskit_crs const* target) -> std::vector<crskit_operation_info>
	{
		std::size_t count{};
		EXPECT_EQ(CRSKIT_OK, crskit_list_operations(source, target, nullptr, 0, &count)) << LastErrorMessage();
		std::vector<crskit_operation_info> operations(count);
		if (0 == count)
			return operations;
		operations[0].struct_size = sizeof(crskit_operation_info);
		std::size_t total{};
		EXPECT_EQ(CRSKIT_OK, crskit_list_operations(source, target, operations.data(), operations.size(), &total)) << LastErrorMessage();
		EXPECT_EQ(count, total);
		return operations;
	}

	auto FindOperation(std::vector<crskit_operation_info> const& operations, int32_t code) -> crskit_operation_info const*
	{
		auto const found = std::ranges::find_if(operations, [code](crskit_operation_info const& operation) { return operation.epsg_code == code; });
		return found == operations.end() ? nullptr : &*found;
	}

	auto OperationText(crskit_status (*function)(int32_t, char*, size_t, size_t*), int32_t code) -> std::string
	{
		std::size_t required{};
		(void)function(code, nullptr, 0, &required);
		std::string text(required, '\0');
		EXPECT_EQ(CRSKIT_OK, function(code, text.data(), text.size(), &required)) << LastErrorMessage();
		text.resize(required - 1);
		return text;
	}
}

TEST(CApiTransformation, ListOperationsFromEd50ToEtrs89)
{
	auto const ed50 = CreateFromEpsg(4230);
	auto const etrs89 = CreateFromEpsg(4258);
	auto const operations = ListOperations(ed50.get(), etrs89.get());

	// The list leaves out the deprecated operations 8570 and 15895 and the concatenated operation 8654 (12 of the 15
	// operations of EPSG 12.057 remain; the count is not checked because it depends on the version of the database).
	EXPECT_FALSE(operations.empty());
	EXPECT_EQ(nullptr, FindOperation(operations, 8570));
	EXPECT_EQ(nullptr, FindOperation(operations, 8654));
	EXPECT_EQ(nullptr, FindOperation(operations, 15895));
	for (auto const& operation : operations)
		EXPECT_EQ(sizeof(crskit_operation_info), operation.struct_size);

	// 15932 needs SPED2ETV2.gsb, which the empty grid directory does not hold.
	auto const* grid = FindOperation(operations, 15932);
	ASSERT_NE(nullptr, grid);
	EXPECT_EQ(1, grid->grid_files_missing);
	EXPECT_EQ(9615, grid->method_epsg_code);
	EXPECT_LE(grid->south_latitude, 40.0);
	EXPECT_GE(grid->north_latitude, 40.0);
	EXPECT_LE(grid->west_longitude, -3.0);
	EXPECT_GE(grid->east_longitude, -3.0);

	auto const* helmert = FindOperation(operations, 1588);
	ASSERT_NE(nullptr, helmert);
	EXPECT_EQ(0, helmert->grid_files_missing);
	EXPECT_FALSE(std::isnan(helmert->accuracy));

	// Projected CRSs list the operations of their base geographic CRSs; the order of source and target does not matter.
	auto const ed50Utm = CreateFromEpsg(23030);
	auto const etrs89Utm = CreateFromEpsg(25830);
	EXPECT_EQ(operations.size(), ListOperations(ed50Utm.get(), etrs89Utm.get()).size());
	EXPECT_EQ(operations.size(), ListOperations(etrs89.get(), ed50.get()).size());

	// Same datum: no operation.
	EXPECT_TRUE(ListOperations(etrs89.get(), etrs89Utm.get()).empty());
}

TEST(CApiTransformation, ListOperationsWithASmallCapacityAndAWrongStructSize)
{
	auto const ed50 = CreateFromEpsg(4230);
	auto const etrs89 = CreateFromEpsg(4258);
	auto const all = ListOperations(ed50.get(), etrs89.get());
	ASSERT_GE(all.size(), 2u);

	crskit_operation_info two[2]{};
	two[0].struct_size = sizeof(crskit_operation_info);
	std::size_t total{};
	ASSERT_EQ(CRSKIT_OK, crskit_list_operations(ed50.get(), etrs89.get(), two, 2, &total));
	EXPECT_EQ(all.size(), total);
	EXPECT_EQ(all[0].epsg_code, two[0].epsg_code);
	EXPECT_EQ(all[1].epsg_code, two[1].epsg_code);

	two[0].struct_size = sizeof(crskit_operation_info) - 8;
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_list_operations(ed50.get(), etrs89.get(), two, 2, &total));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_list_operations(ed50.get(), etrs89.get(), nullptr, 2, &total));
}

TEST(CApiTransformation, OperationNameAndAreaOfUse)
{
	EXPECT_EQ("Madrid 1870 (Madrid) to ED50 (1)", OperationText(&crskit_operation_get_name, 1026));
	EXPECT_FALSE(OperationText(&crskit_operation_get_area_of_use_name, 1026).empty());
	std::size_t required{};
	EXPECT_EQ(CRSKIT_E_AUTHORITY_CODE_NOT_FOUND, crskit_operation_get_name(999999, nullptr, 0, &required));
	EXPECT_EQ(CRSKIT_E_AUTHORITY_CODE_NOT_FOUND, crskit_operation_get_area_of_use_name(999999, nullptr, 0, &required));
}

TEST(CApiTransformation, SeveralCandidatesRequireAnOperationCode)
{
	auto const ed50 = CreateFromEpsg(4230);
	auto const etrs89 = CreateFromEpsg(4258);
	crskit_transformation* transformation{};
	EXPECT_EQ(CRSKIT_E_MULTIPLE_TRANSFORMATIONS, crskit_transformation_create(ed50.get(), etrs89.get(), 0, &transformation));
	EXPECT_EQ(nullptr, transformation);

	// Method 9617 (Madrid to ED50 polynomial): operations 1026, 1027 and 1028.
	auto const madrid = CreateFromEpsg(4903);
	EXPECT_EQ(CRSKIT_E_MULTIPLE_TRANSFORMATIONS, crskit_transformation_create(madrid.get(), ed50.get(), 0, &transformation));
	EXPECT_EQ(3u, ListOperations(madrid.get(), ed50.get()).size());
}

TEST(CApiTransformation, MadridToEd50WithOperation1026)
{
	auto const madrid = CreateFromEpsg(4903);
	auto const ed50 = CreateFromEpsg(4230);
	auto const transformation = CreateTransformation(madrid.get(), ed50.get(), 1026);
	ASSERT_NE(nullptr, transformation);
	auto const info = TransformationInfo(transformation.get());
	EXPECT_EQ(1026, info.operation_epsg_code);
	EXPECT_EQ(2, info.source_dimension);
	EXPECT_EQ(2, info.target_dimension);
	EXPECT_EQ(0, info.is_identity);

	// (latitude, longitude from Madrid) in EPSG 4903.
	double const point[]{ 40.4, 0.0 };
	double ed50Point[2]{};
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_transform(transformation.get(), point, ed50Point, 1, nullptr)) << LastErrorMessage();
	EXPECT_NEAR(40.4, ed50Point[0], 0.01);
	EXPECT_NEAR(-3.69, ed50Point[1], 0.01);
}

namespace
{
	// Operation 1026 (Madrid 1870 (Madrid) to ED50 (1)): coefficients of the polynomial of EPSG method 9617; B00 in arc-seconds.
	struct Polynomial1026
	{
		double a0{ 8.4386918 }, a1{ -0.0972 }, a2{ -0.03672 }, a3{ 4.06e-05 };
		double b00{ -13276.58 }, b0{ 2.6620443 }, b1{ 0.07992 }, b2{ -0.0036 }, b3{ -1.09e-05 };

		// (latitude, longitude from Greenwich) in degrees for a position (latitude, longitude from Madrid) in degrees and H in metres.
		auto Apply(double latitude, double longitude, double height) const -> std::pair<double, double>
		{
			auto const deltaLatitude = a0 + a1 * latitude + a2 * longitude + a3 * height;
			auto const deltaLongitude = b00 + b0 + b1 * latitude + b2 * longitude + b3 * height;
			return { latitude + deltaLatitude / 3600.0, longitude + deltaLongitude / 3600.0 };
		}
	};

	// Compound CRS made of the catalogue CRS of the two codes, created from WKT 2.
	auto CreateCompoundFromEpsg(int32_t horizontalCode, int32_t verticalCode) -> Crs
	{
		auto const getWkt2_2019 = [](crskit_crs const* crs)
		{
			std::size_t required{};
			EXPECT_EQ(CRSKIT_E_BUFFER_TOO_SMALL, crskit_crs_get_wkt(crs, CRSKIT_WKT2_2019, nullptr, 0, &required));
			std::string wkt(required, '\0');
			EXPECT_EQ(CRSKIT_OK, crskit_crs_get_wkt(crs, CRSKIT_WKT2_2019, wkt.data(), wkt.size(), &required)) << LastErrorMessage();
			wkt.resize(required - 1);
			return wkt;
		};
		auto const wkt = "COMPOUNDCRS[\"compound\"," + getWkt2_2019(CreateFromEpsg(horizontalCode).get()) + "," + getWkt2_2019(CreateFromEpsg(verticalCode).get()) + "]";
		crskit_crs* crs{};
		EXPECT_EQ(CRSKIT_OK, crskit_crs_create_from_wkt(wkt.c_str(), &crs)) << LastErrorMessage() << ": " << wkt;
		return Crs{ crs };
	}
}

// Between the compound CRSs EPSG:4903 + EPSG:5782 and EPSG:4230 + EPSG:5782, operation 1026 gives a transformation with three
// coordinates (latitude, longitude, gravity-related height in metres) that uses H in the polynomial and returns it unchanged;
// the inverse transformation returns the Madrid position.
TEST(CApiTransformation, CompoundMadridToEd50WithOperation1026UsesTheGravityRelatedHeight)
{
	auto const madrid = CreateCompoundFromEpsg(4903, 5782);
	auto const ed50 = CreateCompoundFromEpsg(4230, 5782);
	ASSERT_NE(nullptr, madrid);
	ASSERT_NE(nullptr, ed50);
	EXPECT_EQ(3u, ListOperations(madrid.get(), ed50.get()).size());

	auto const transformation = CreateTransformation(madrid.get(), ed50.get(), 1026);
	ASSERT_NE(nullptr, transformation);
	auto const info = TransformationInfo(transformation.get());
	EXPECT_EQ(1026, info.operation_epsg_code);
	EXPECT_EQ(3, info.source_dimension);
	EXPECT_EQ(3, info.target_dimension);

	crskit_transformation* inverseHandle{};
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_create_inverse(transformation.get(), &inverseHandle)) << LastErrorMessage();
	Transformation const inverse{ inverseHandle };

	Polynomial1026 const polynomial;
	// (latitude, longitude from Madrid) in EPSG 4903, with H in metres.
	for (auto const& [latitude, longitude] : { std::pair{ 36.7, -2.0 }, std::pair{ 40.4, 0.0 }, std::pair{ 43.3, -3.0 } })
		for (auto const height : { 0.0, 600.0, 2500.0 })
		{
			double const point[]{ latitude, longitude, height };
			double ed50Point[3]{};
			ASSERT_EQ(CRSKIT_OK, crskit_transformation_transform(transformation.get(), point, ed50Point, 1, nullptr)) << LastErrorMessage();
			auto const [expectedLatitude, expectedLongitude] = polynomial.Apply(latitude, longitude, height);
			EXPECT_NEAR(expectedLatitude, ed50Point[0], 1e-9) << latitude << ' ' << longitude << ' ' << height;
			EXPECT_NEAR(expectedLongitude, ed50Point[1], 1e-9) << latitude << ' ' << longitude << ' ' << height;
			EXPECT_NEAR(height, ed50Point[2], 1e-9);

			// With H != 0 m, the A3 * H and B3 * H terms change the latitude and longitude relative to H = 0 m.
			if (0.0 != height)
			{
				auto const [latitudeAtZero, longitudeAtZero] = polynomial.Apply(latitude, longitude, 0.0);
				EXPECT_GT(std::fabs(expectedLatitude - latitudeAtZero) + std::fabs(expectedLongitude - longitudeAtZero), 1e-8);
			}

			double restored[3]{};
			ASSERT_EQ(CRSKIT_OK, crskit_transformation_transform(inverse.get(), ed50Point, restored, 1, nullptr)) << LastErrorMessage();
			EXPECT_NEAR(latitude, restored[0], 1e-11);
			EXPECT_NEAR(longitude, restored[1], 1e-11);
			EXPECT_NEAR(height, restored[2], 1e-9);
		}
}

TEST(CApiTransformation, OperationCodeThatDoesNotJoinTheCrsIsNotApplicable)
{
	auto const ed50 = CreateFromEpsg(4230);
	auto const etrs89 = CreateFromEpsg(4258);
	crskit_transformation* transformation{};
	EXPECT_EQ(CRSKIT_E_OPERATION_NOT_APPLICABLE, crskit_transformation_create(ed50.get(), etrs89.get(), 1026, &transformation));
	EXPECT_NE(std::string::npos, LastErrorMessage().find("1026")) << LastErrorMessage();
	EXPECT_EQ(nullptr, transformation);
	EXPECT_EQ(CRSKIT_E_OPERATION_NOT_APPLICABLE, crskit_transformation_create(etrs89.get(), CreateFromEpsg(25830).get(), 1588, &transformation));
	EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_transformation_create(ed50.get(), etrs89.get(), -5, &transformation));
}

// ETRS89-NOR [EUREF89] (EPSG 10875) and EUREF89 / NTM zone 5 (EPSG 5105) to NGO 1948 (EPSG 4273): the only operation from 10875
// to 4273, 10854, uses EPSG method 1145, which crskit does not implement, so the transformation applies the inverse of the
// operation 1653 from 4273 to 10875. The list holds 1653 and not 10854; the transformation created with operation code 0 and
// the one created with operation code 1653 report 1653 and its accuracy.
TEST(CApiTransformation, UsesInverseOperationWhenForwardMethodsAreUnimplemented)
{
	auto const target = CreateFromEpsg(4273);
	for (auto const sourceCode : { 10875, 5105 })
	{
		auto const source = CreateFromEpsg(sourceCode);
		auto const operations = ListOperations(source.get(), target.get());
		EXPECT_EQ(nullptr, FindOperation(operations, 10854)) << sourceCode;
		auto const* applied = FindOperation(operations, 1653);
		ASSERT_NE(nullptr, applied) << sourceCode;
		EXPECT_FALSE(std::isnan(applied->accuracy));

		auto const byDefault = CreateTransformation(source.get(), target.get(), 0);
		ASSERT_NE(nullptr, byDefault) << sourceCode;
		auto const defaultInfo = TransformationInfo(byDefault.get());
		EXPECT_EQ(1653, defaultInfo.operation_epsg_code) << sourceCode;
		EXPECT_EQ(applied->accuracy, defaultInfo.accuracy) << sourceCode;

		auto const requested = CreateTransformation(source.get(), target.get(), 1653);
		ASSERT_NE(nullptr, requested) << sourceCode;
		auto const requestedInfo = TransformationInfo(requested.get());
		EXPECT_EQ(1653, requestedInfo.operation_epsg_code) << sourceCode;
		EXPECT_EQ(applied->accuracy, requestedInfo.accuracy) << sourceCode;

		// The operation 10854 is not a candidate.
		crskit_transformation* transformation{};
		EXPECT_EQ(CRSKIT_E_OPERATION_NOT_APPLICABLE, crskit_transformation_create(source.get(), target.get(), 10854, &transformation)) << sourceCode;
		EXPECT_EQ(nullptr, transformation);
	}
}

// IGS08 geocentric (EPSG 6934) to IGRS (EPSG 3887): of the operations 6935 (method 1061, not implemented) and 6936 (method
// 1033), crskit_transformation_create with operation code 0 uses 6936 instead of returning CRSKIT_E_MULTIPLE_TRANSFORMATIONS.
TEST(CApiTransformation, GeocentricOperationOfAnImplementedMethodNeedsNoOperationCode)
{
	auto const source = CreateFromEpsg(6934);
	auto const target = CreateFromEpsg(3887);
	auto const transformation = CreateTransformation(source.get(), target.get(), 0);
	ASSERT_NE(nullptr, transformation);
	EXPECT_EQ(6936, TransformationInfo(transformation.get()).operation_epsg_code);

	// crskit_transformation_create accepts operation code 6936 although crskit_list_operations, which holds the operations
	// between the geographic CRSs of the datums, does not list it; it returns CRSKIT_E_OPERATION_NOT_APPLICABLE for code 1588.
	auto const requested = CreateTransformation(source.get(), target.get(), 6936);
	ASSERT_NE(nullptr, requested);
	EXPECT_EQ(6936, TransformationInfo(requested.get()).operation_epsg_code);
	crskit_transformation* unrelated{};
	EXPECT_EQ(CRSKIT_E_OPERATION_NOT_APPLICABLE, crskit_transformation_create(source.get(), target.get(), 1588, &unrelated));
	EXPECT_EQ(nullptr, unrelated);
}

// ETRS89-FRA [RGF93 v1] with longitude first (EPSG 7084) to WGS 84 (EPSG 4326): the catalogue has no operation for 7084, so the
// factory uses operation 1671 of the geographic 2D CRS associated with the datum of EPSG 7084, which the list for the pair does
// not show. crskit_transformation_create accepts code 1671 and returns CRSKIT_E_OPERATION_NOT_APPLICABLE for code 1588.
TEST(CApiTransformation, OperationOfTheDatumGeographicCrsCanBeRequested)
{
	auto const source = CreateFromEpsg(7084);
	auto const target = CreateFromEpsg(4326);
	EXPECT_TRUE(ListOperations(source.get(), target.get()).empty());
	auto const byDefault = CreateTransformation(source.get(), target.get(), 0);
	ASSERT_NE(nullptr, byDefault);
	EXPECT_EQ(1671, TransformationInfo(byDefault.get()).operation_epsg_code);

	auto const requested = CreateTransformation(source.get(), target.get(), 1671);
	ASSERT_NE(nullptr, requested);
	EXPECT_EQ(1671, TransformationInfo(requested.get()).operation_epsg_code);
	crskit_transformation* unrelated{};
	EXPECT_EQ(CRSKIT_E_OPERATION_NOT_APPLICABLE, crskit_transformation_create(source.get(), target.get(), 1588, &unrelated));
	EXPECT_EQ(nullptr, unrelated);
}

TEST(CApiTransformation, MissingGridFile)
{
	auto const ed50 = CreateFromEpsg(4230);
	auto const etrs89 = CreateFromEpsg(4258);
	crskit_transformation* transformation{};
	EXPECT_EQ(CRSKIT_E_GRID_FILE_NOT_FOUND, crskit_transformation_create(ed50.get(), etrs89.get(), 15932, &transformation));
	auto const message = LastErrorMessage();
	EXPECT_NE(std::string::npos, message.find("SPED2ETV2.gsb")) << message;
	EXPECT_NE(std::string::npos, message.find("crskit_c_tests_empty_grid_directory")) << message;
	EXPECT_EQ(nullptr, transformation);
}

TEST(CApiTransformation, Ed50UtmToEtrs89UtmWithHelmert1588AndItsInverse)
{
	auto const ed50Utm = CreateFromEpsg(23030);
	auto const etrs89Utm = CreateFromEpsg(25830);
	auto const transformation = CreateTransformation(ed50Utm.get(), etrs89Utm.get(), 1588);
	ASSERT_NE(nullptr, transformation);
	auto const info = TransformationInfo(transformation.get());
	EXPECT_EQ(1588, info.operation_epsg_code);
	auto const operations = ListOperations(ed50Utm.get(), etrs89Utm.get());
	auto const* helmert = FindOperation(operations, 1588);
	ASSERT_NE(nullptr, helmert);
	EXPECT_EQ(helmert->accuracy, info.accuracy);

	double const points[]{ 440000.0, 4474000.0, 500000.0, 4200000.0 };
	double transformed[4]{};
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_transform(transformation.get(), points, transformed, 2, nullptr)) << LastErrorMessage();
	// ED50 to ETRS89 in Spain: about -110 m in easting and -200 m in northing.
	EXPECT_NEAR(points[0] - 110.0, transformed[0], 30.0);
	EXPECT_NEAR(points[1] - 207.0, transformed[1], 30.0);

	crskit_transformation* inverseHandle{};
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_create_inverse(transformation.get(), &inverseHandle)) << LastErrorMessage();
	Transformation const inverse{ inverseHandle };
	auto const inverseInfo = TransformationInfo(inverse.get());
	EXPECT_EQ(1588, inverseInfo.operation_epsg_code);
	double back[4]{};
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_transform(inverse.get(), transformed, back, 2, nullptr));
	for (auto i = 0; i < 4; ++i)
		EXPECT_NEAR(points[i], back[i], 1e-3) << i;

	// The inverse of the inverse transforms as the original.
	crskit_transformation* againHandle{};
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_create_inverse(inverse.get(), &againHandle));
	Transformation const again{ againHandle };
	double transformedAgain[4]{};
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_transform(again.get(), points, transformedAgain, 2, nullptr));
	for (auto i = 0; i < 4; ++i)
		EXPECT_EQ(transformed[i], transformedAgain[i]) << i;
}

// ETRS89-ESP [REGENTE] geographic 3D (EPSG 11130) to ETRS89 geocentric (EPSG 4936): the catalogue has no operation between
// the datums, both in the ETRS89 datum ensemble, so the transformation uses no EPSG operation and its accuracy is the
// accuracy of the ensemble, 0.1 metres. The inverse keeps the accuracy.
TEST(CApiTransformation, NullTransformationWithinTheEtrs89EnsembleHasTheEnsembleAccuracy)
{
	auto const regente = CreateFromEpsg(11130);
	auto const geocentric = CreateFromEpsg(4936);
	auto const transformation = CreateTransformation(regente.get(), geocentric.get(), 0);
	ASSERT_NE(nullptr, transformation);
	auto const info = TransformationInfo(transformation.get());
	EXPECT_EQ(0, info.operation_epsg_code);
	EXPECT_DOUBLE_EQ(0.1, info.accuracy);

	crskit_transformation* inverseHandle{};
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_create_inverse(transformation.get(), &inverseHandle)) << LastErrorMessage();
	Transformation const inverse{ inverseHandle };
	EXPECT_DOUBLE_EQ(0.1, TransformationInfo(inverse.get()).accuracy);
}

// ETRS89 geocentric (EPSG 4936) to ETRS89 geographic 2D (EPSG 4258) returns three values per point without options and two
// with trim_output_to_target_dimension; the inverse of the trimmed transformation inserts an ellipsoidal height of 0 metres.
TEST(CApiTransformation, TrimOutputToTwoDimensionalTarget)
{
	auto const geocentric = CreateFromEpsg(4936);
	auto const geographic = CreateFromEpsg(4258);
	EXPECT_EQ(3, TransformationInfo(CreateTransformation(geocentric.get(), geographic.get(), 0).get()).target_dimension);

	crskit_transformation_options options{};
	options.struct_size = sizeof(crskit_transformation_options);
	options.trim_output_to_target_dimension = 1;
	crskit_transformation* handle{};
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_create_with_options(geocentric.get(), geographic.get(), &options, &handle)) << LastErrorMessage();
	Transformation const trimmed{ handle };
	auto const info = TransformationInfo(trimmed.get());
	EXPECT_EQ(3, info.source_dimension);
	EXPECT_EQ(2, info.target_dimension);
	EXPECT_EQ(0.0, info.accuracy);

	// 40 degrees north, 3 degrees west, ellipsoidal height 0 metres, on the GRS 1980 ellipsoid.
	double const xyz[]{ 4886002.3144, -256064.5309, 4077985.5721 };
	double latitudeLongitude[2]{};
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_transform(trimmed.get(), xyz, latitudeLongitude, 1, nullptr)) << LastErrorMessage();
	EXPECT_NEAR(40.0, latitudeLongitude[0], 1e-6);
	EXPECT_NEAR(-3.0, latitudeLongitude[1], 1e-6);

	crskit_transformation* inverseHandle{};
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_create_inverse(trimmed.get(), &inverseHandle)) << LastErrorMessage();
	Transformation const inverse{ inverseHandle };
	double restoredGeocentricCoordinates[3]{};
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_transform(inverse.get(), latitudeLongitude, restoredGeocentricCoordinates, 1, nullptr)) << LastErrorMessage();
	for (auto coordinateIndex = 0; coordinateIndex < 3; ++coordinateIndex)
		EXPECT_NEAR(xyz[coordinateIndex], restoredGeocentricCoordinates[coordinateIndex], 1e-2) << coordinateIndex;

	// Passing NULL as options produces the same transformation as crskit_transformation_create with operation_epsg_code
	// set to 0.
	crskit_transformation* defaultHandle{};
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_create_with_options(geocentric.get(), geographic.get(), nullptr, &defaultHandle)) << LastErrorMessage();
	Transformation const untrimmed{ defaultHandle };
	EXPECT_EQ(3, TransformationInfo(untrimmed.get()).target_dimension);
}

TEST(CApiTransformation, HandlesCanBeReleasedInAnyOrder)
{
	auto ed50 = CreateFromEpsg(4230);
	auto etrs89 = CreateFromEpsg(4258);
	auto transformation = CreateTransformation(ed50.get(), etrs89.get(), 1588);
	ASSERT_NE(nullptr, transformation);
	crskit_transformation* inverseHandle{};
	ASSERT_EQ(CRSKIT_OK, crskit_transformation_create_inverse(transformation.get(), &inverseHandle));
	Transformation inverse{ inverseHandle };

	// The CRS and the forward transformation are released before the inverse is used.
	ed50.reset();
	etrs89.reset();
	transformation.reset();
	double const point[]{ 40.0, -3.0 };
	double result[2]{};
	EXPECT_EQ(CRSKIT_OK, crskit_transformation_transform(inverse.get(), point, result, 1, nullptr)) << LastErrorMessage();
	EXPECT_NEAR(40.0, result[0], 0.01);
}

TEST(CApiTransformation, ConversionWithoutDatumChange)
{
	auto const etrs89 = CreateFromEpsg(4258);
	auto const utm = CreateFromEpsg(25830);
	auto const conversion = CreateTransformation(etrs89.get(), utm.get(), 0);
	ASSERT_NE(nullptr, conversion);
	auto const info = TransformationInfo(conversion.get());
	EXPECT_EQ(0, info.operation_epsg_code);
	EXPECT_EQ(0, info.is_identity);
	// A conversion without a change of datum has an accuracy of 0 metres.
	EXPECT_EQ(0.0, info.accuracy);

	auto const identity = CreateTransformation(etrs89.get(), etrs89.get(), 0);
	EXPECT_EQ(1, TransformationInfo(identity.get()).is_identity);

	// The dimensions are those of the math transform of crskit. When they differ, the arrays cannot be shared.
	Transformation changesDimension;
	for (auto const [sourceCode, targetCode] : { std::pair{ 4937, 4258 }, std::pair{ 4258, 4937 }, std::pair{ 4258, 4936 }, std::pair{ 4936, 4258 } })
	{
		auto const source = CreateFromEpsg(sourceCode);
		auto const target = CreateFromEpsg(targetCode);
		auto candidate = CreateTransformation(source.get(), target.get(), 0);
		ASSERT_NE(nullptr, candidate);
		auto const candidateInfo = TransformationInfo(candidate.get());
		std::cout << "[ INFO ] " << sourceCode << " -> " << targetCode << ": " << candidateInfo.source_dimension << " -> " << candidateInfo.target_dimension << "\n";
		if (candidateInfo.source_dimension != candidateInfo.target_dimension && nullptr == changesDimension)
			changesDimension = std::move(candidate);
	}
	// crskit 0.8.3 gives the same dimension on both sides for these four pairs (2 for 4937 and 4258, 3 for 4936).
	if (nullptr != changesDimension)
	{
		double point[3]{ 40.0, -3.0, 0.0 };
		double other[3]{};
		EXPECT_EQ(CRSKIT_E_INVALID_ARGUMENT, crskit_transformation_transform(changesDimension.get(), point, point, 1, nullptr));
		EXPECT_EQ(CRSKIT_OK, crskit_transformation_transform(changesDimension.get(), point, other, 1, nullptr)) << LastErrorMessage();
	}
}

TEST(CApiTransformation, BatchWithAFailingPointAndInPlace)
{
	auto const ed50 = CreateFromEpsg(4230);
	auto const etrs89 = CreateFromEpsg(4258);
	auto const transformation = CreateTransformation(ed50.get(), etrs89.get(), 1588);
	ASSERT_NE(nullptr, transformation);

	double points[]{ 40.0, -3.0, std::nan(""), -3.0, 42.0, -1.0 };
	double separate[6]{};
	int32_t status[3]{ 99, 99, 99 };
	ASSERT_EQ(CRSKIT_SOME_POINTS_FAILED, crskit_transformation_transform(transformation.get(), points, separate, 3, status));
	EXPECT_EQ(CRSKIT_OK, status[0]);
	EXPECT_EQ(CRSKIT_E_COORDINATE_OUTSIDE_DOMAIN, status[1]);
	EXPECT_EQ(CRSKIT_OK, status[2]);
	EXPECT_TRUE(std::isnan(separate[2]));
	EXPECT_TRUE(std::isnan(separate[3]));
	EXPECT_NE(std::string::npos, LastErrorMessage().find("Point 1")) << LastErrorMessage();

	ASSERT_EQ(CRSKIT_SOME_POINTS_FAILED, crskit_transformation_transform(transformation.get(), points, points, 3, nullptr));
	EXPECT_EQ(separate[0], points[0]);
	EXPECT_EQ(separate[1], points[1]);
	EXPECT_EQ(separate[4], points[4]);
	EXPECT_EQ(separate[5], points[5]);
}

TEST(CApiTransformation, UnknownDatumCannotChangeDatum)
{
	auto const unknown = CreateGeographicFromEllipsoid("Hayford", 6378388.0, 297.0);
	auto const etrs89 = CreateFromEpsg(4258);
	crskit_transformation* transformation{};
	auto const status = crskit_transformation_create(unknown.get(), etrs89.get(), 0, &transformation);
	EXPECT_EQ(CRSKIT_E_TRANSFORMATION_NOT_FOUND, status) << LastErrorMessage();
	EXPECT_EQ(nullptr, transformation);
	crskit_transformation_release(transformation);
}

namespace
{
	// Creates a transformation from the CRS to itself and checks that it does not change the point.
	auto ExpectIdentityTransformation(crskit_crs const* source, crskit_crs const* target, std::vector<double> const& point, double tolerance, std::string const& description) -> void
	{
		SCOPED_TRACE(description);
		crskit_transformation* transformationHandle{};
		ASSERT_EQ(CRSKIT_OK, crskit_transformation_create(source, target, 0, &transformationHandle)) << LastErrorMessage();
		Transformation const transformation{ transformationHandle };
		auto const info = TransformationInfo(transformation.get());
		ASSERT_EQ(static_cast<int32_t>(point.size()), info.source_dimension);
		ASSERT_EQ(static_cast<int32_t>(point.size()), info.target_dimension);

		std::vector<double> result(point.size());
		ASSERT_EQ(CRSKIT_OK, crskit_transformation_transform(transformation.get(), point.data(), result.data(), 1, nullptr)) << LastErrorMessage();
		for (std::size_t pointCoordinateIndex = 0; pointCoordinateIndex < point.size(); ++pointCoordinateIndex)
			EXPECT_NEAR(point[pointCoordinateIndex], result[pointCoordinateIndex], tolerance) << pointCoordinateIndex;

		crskit_transformation* inverseTransformationHandle{};
		ASSERT_EQ(CRSKIT_OK, crskit_transformation_create_inverse(transformation.get(), &inverseTransformationHandle)) << LastErrorMessage();
		Transformation const inverse{ inverseTransformationHandle };
		ASSERT_EQ(CRSKIT_OK, crskit_transformation_transform(inverse.get(), point.data(), result.data(), 1, nullptr)) << LastErrorMessage();
		for (std::size_t pointCoordinateIndex = 0; pointCoordinateIndex < point.size(); ++pointCoordinateIndex)
			EXPECT_NEAR(point[pointCoordinateIndex], result[pointCoordinateIndex], tolerance) << pointCoordinateIndex;
	}

	struct SameCrsCase
	{
		int32_t epsgCode;
		std::vector<double> point;
		double tolerance;
	};
}

namespace
{
	// Each EPSG CRS to itself, with the same handle and with two handles.
	auto ExpectIdentityTransformationForEachEpsgCrs(std::vector<SameCrsCase> const& cases) -> void
	{
		for (auto const& sameCrsCase : cases)
		{
			auto const firstCrs = CreateFromEpsg(sameCrsCase.epsgCode);
			auto const secondCrs = CreateFromEpsg(sameCrsCase.epsgCode);
			ASSERT_NE(nullptr, firstCrs);
			ASSERT_NE(nullptr, secondCrs);
			ExpectIdentityTransformation(firstCrs.get(), firstCrs.get(), sameCrsCase.point, sameCrsCase.tolerance, "EPSG " + std::to_string(sameCrsCase.epsgCode) + ", same handle");
			ExpectIdentityTransformation(firstCrs.get(), secondCrs.get(), sameCrsCase.point, sameCrsCase.tolerance, "EPSG " + std::to_string(sameCrsCase.epsgCode) + ", two handles");
		}
	}
}

TEST(CApiTransformation, TransformationFromAGeographicOrProjectedCrsToItselfIsTheIdentity)
{
	// Geographic coordinate reference systems in two and three dimensions, and projected coordinate reference systems with
	// axes ordered as easting/northing or northing/easting.
	ExpectIdentityTransformationForEachEpsgCrs({
		{ 4258, { 40.0, -3.0 }, 1e-12 },
		{ 4326, { 40.0, -3.0 }, 1e-12 },
		{ 4937, { 40.0, -3.0, 100.0 }, 1e-9 },
		{ 4979, { 40.0, -3.0, 100.0 }, 1e-9 },
		{ 25830, { 440000.0, 4474000.0 }, 1e-4 },
		{ 3035, { 2000000.0, 3300000.0 }, 1e-4 },
	});
}

TEST(CApiTransformation, TransformationFromAGeocentricCrsToItselfIsTheIdentity)
{
	ExpectIdentityTransformationForEachEpsgCrs({
		{ 4936, { 4850000.0, -250000.0, 4120000.0 }, 1e-6 },
		{ 4978, { 4850000.0, -250000.0, 4120000.0 }, 1e-6 },
	});
}

TEST(CApiTransformation, TransformationFromAVerticalCrsToItselfIsTheIdentity)
{
	// Transforming EPSG:5706 to itself preserves the sign of the depth coordinate.
	ExpectIdentityTransformationForEachEpsgCrs({
		{ 5782, { 12.5 }, 1e-12 },
		{ 5703, { 12.5 }, 1e-12 },
		{ 5773, { 12.5 }, 1e-12 },
		{ 5706, { 12.5 }, 1e-12 },
	});
}

TEST(CApiTransformation, TransformationFromACrsWithoutEpsgCodeToItselfIsTheIdentity)
{
	auto const geographic = CreateGeographicFromEllipsoid("Hayford", 6378388.0, 297.0);
	ExpectIdentityTransformation(geographic.get(), geographic.get(), { 40.0, -3.0 }, 1e-12, "geographic from ellipsoid");

	crskit_projection_parameters parameters{};
	parameters.method_epsg_code = CRSKIT_METHOD_TRANSVERSE_MERCATOR;
	parameters.central_meridian = -3.0;
	parameters.scale_factor = 0.9996;
	parameters.false_easting = 500000.0;
	auto const projected = CreateProjected(geographic.get(), parameters);
	ASSERT_NE(nullptr, projected);
	ExpectIdentityTransformation(projected.get(), projected.get(), { 440000.0, 4474000.0 }, 1e-4, "projected without code");

	// ED50 has no EPSG geocentric CRS, so the geocentric CRS has no code.
	auto const ed50 = CreateFromEpsg(4230);
	crskit_crs* geocentricHandle{};
	ASSERT_EQ(CRSKIT_OK, crskit_crs_create_geocentric(ed50.get(), &geocentricHandle)) << LastErrorMessage();
	Crs const geocentric{ geocentricHandle };
	ExpectIdentityTransformation(geocentric.get(), geocentric.get(), { 4850000.0, -250000.0, 4120000.0 }, 1e-6, "geocentric without code");
}

TEST(CApiTransformation, TransformationFromACompoundCrsToItselfIsTheIdentity)
{
	crskit_crs* compoundCrsHandle{};
	ASSERT_EQ(CRSKIT_OK, crskit_crs_create_from_wkt(CompoundProjectedAndVerticalWkt2().c_str(), &compoundCrsHandle)) << LastErrorMessage();
	Crs const compound{ compoundCrsHandle };
	ASSERT_EQ(CRSKIT_CRS_KIND_COMPOUND, CrsInfo(compound.get()).kind);
	ExpectIdentityTransformation(compound.get(), compound.get(), { 440000.0, 4474000.0, 20.0 }, 1e-4, "compound");
}
