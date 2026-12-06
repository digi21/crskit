// ICoordinateTransformation::GetAccuracy: 0 metres for a conversion without a change of datum, the accuracy that the
// catalogue states for a single operation, the sum of the accuracies of the steps of a chain, and std::nullopt when the
// accuracy of a step is unknown. Not part of the GIGS suite (no "Test5xxx" prefix).

#include "TestBase.h"
#include "../crskit/SqliteProvider.h"

#include <cstdlib>
#include <optional>

using namespace CrsKit;
using namespace CrsKit::CoordinateSystems;
using namespace CrsKit::CoordinateTransformations;

namespace
{
	auto CreateCoordinateSystemFromEpsgCode(int code) -> std::shared_ptr<CoordinateSystem>
	{
		return GetCoordinateSystemAuthorityFactory()->CreateCoordinateSystem(code);
	}

	auto CreateTransformation(std::shared_ptr<CoordinateSystem> const& source, std::shared_ptr<CoordinateSystem> const& target, CoordinateTransformationOptions const& options = {}) -> std::shared_ptr<ICoordinateTransformation>
	{
		return GetCoordinateTransformationFactory()->CreateFromCoordinateSystems(source, target, options);
	}

	// Accuracy that the catalogue in DIGI21_EPSG_SQLITE states for the coordinate operation operationCode, in metres.
	auto GetCoordinateOperationAccuracy(int operationCode) -> std::optional<double>
	{
		static Epsg::SQliteProvider provider{ std::string{ nullptr != std::getenv("DIGI21_EPSG_SQLITE") ? std::getenv("DIGI21_EPSG_SQLITE") : "" } };
		return provider.GetCoordinateOperationAccuracy(operationCode);
	}

	// Selects the candidate operation with the given code.
	auto CreateOptionsWithOperationSelection(int operationCode) -> CoordinateTransformationOptions
	{
		return { .selectOperation = [operationCode](std::string const&, std::string const&, std::vector<CoordinateOperation> const&) { return operationCode; } };
	}
}

// Conversions without a change of datum: a projection (ETRS89 to ETRS89 / UTM zone 30N), a change of dimension (ETRS89
// geographic 3D to 2D), a geocentric conversion (ETRS89 geographic 3D to geocentric) and an identity.
TEST(TransformationAccuracy, ConversionWithoutDatumChangeHasAccuracyZero)
{
	for (auto const [sourceCode, targetCode] : { std::pair{ 4258, 25830 }, std::pair{ 25830, 4258 }, std::pair{ 4937, 4258 }, std::pair{ 4937, 4936 }, std::pair{ 4936, 4937 }, std::pair{ 4258, 4258 }, std::pair{ 25830, 25829 } })
	{
		auto const accuracy = CreateTransformation(CreateCoordinateSystemFromEpsgCode(sourceCode), CreateCoordinateSystemFromEpsgCode(targetCode))->GetAccuracy();
		ASSERT_TRUE(accuracy.has_value()) << sourceCode << " -> " << targetCode;
		EXPECT_EQ(0.0, *accuracy) << sourceCode << " -> " << targetCode;
	}
}

// ED50 / UTM zone 30N (EPSG 23030) to ETRS89 / UTM zone 30N (EPSG 25830) with the operation 1588: the accuracy of the
// operation in the catalogue, since the projections add 0 metres.
TEST(TransformationAccuracy, SingleOperationTransformationHasTheCataloguedOperationAccuracy)
{
	auto const expected = GetCoordinateOperationAccuracy(1588);
	ASSERT_TRUE(expected.has_value());
	auto const accuracy = CreateTransformation(CreateCoordinateSystemFromEpsgCode(23030), CreateCoordinateSystemFromEpsgCode(25830), CreateOptionsWithOperationSelection(1588))->GetAccuracy();
	ASSERT_TRUE(accuracy.has_value());
	EXPECT_EQ(*expected, *accuracy);
}

// ETRS89 / UTM zone 30N + Alicante height (EPSG 25830 + 5782) to WGS 84 geographic 3D (EPSG 4979): the datum shift from
// ETRS89 to WGS 84 (EPSG 1149) followed by the height transformation with the REDNAP geoid model (EPSG 9410). The accuracy
// is the sum of both accuracies, and the transformation from EPSG 25830 + 5782 to ETRS89 geographic 3D (EPSG 4937) has the
// accuracy of the geoid height transformation only.
TEST(TransformationAccuracy, DatumShiftAndGeoidHeightTransformationSumAccuracies)
{
	if (!IsGridFileInstalled("EGM08_REDNAP.txt"))
		GTEST_SKIP() << "EGM08_REDNAP.txt not installed in the data directory";

	auto const datumShiftAccuracy = GetCoordinateOperationAccuracy(1149);
	auto const geoidAccuracy = GetCoordinateOperationAccuracy(9410);
	ASSERT_TRUE(datumShiftAccuracy.has_value());
	ASSERT_TRUE(geoidAccuracy.has_value());

	auto const compound = GetCoordinateSystemAuthorityFactory()->CreateCompoundCoordinateSystem(25830, 5782);
	auto const toWgs84Accuracy = CreateTransformation(compound, CreateCoordinateSystemFromEpsgCode(4979))->GetAccuracy();
	ASSERT_TRUE(toWgs84Accuracy.has_value());
	EXPECT_DOUBLE_EQ(*datumShiftAccuracy + *geoidAccuracy, *toWgs84Accuracy);

	auto const toEtrs89Accuracy = CreateTransformation(compound, CreateCoordinateSystemFromEpsgCode(4937))->GetAccuracy();
	ASSERT_TRUE(toEtrs89Accuracy.has_value());
	EXPECT_DOUBLE_EQ(*geoidAccuracy, *toEtrs89Accuracy);

	// The inverse direction, from WGS 84 geographic 3D to the compound CRS, has the same accuracy.
	auto const fromWgs84Accuracy = CreateTransformation(CreateCoordinateSystemFromEpsgCode(4979), compound)->GetAccuracy();
	ASSERT_TRUE(fromWgs84Accuracy.has_value());
	EXPECT_DOUBLE_EQ(*toWgs84Accuracy, *fromWgs84Accuracy);
}

// NTF (Paris) (EPSG 4807) to WGS 84 (EPSG 4326) goes through the longitude rotation 1763 to NTF (EPSG 4275) and the datum
// shift 1193 from NTF to WGS 84: the accuracy is the sum of both accuracies.
TEST(TransformationAccuracy, LongitudeRotationAndDatumShiftSumAccuracies)
{
	auto const rotationAccuracy = GetCoordinateOperationAccuracy(1763);
	auto const datumShiftAccuracy = GetCoordinateOperationAccuracy(1193);
	ASSERT_TRUE(rotationAccuracy.has_value());
	ASSERT_TRUE(datumShiftAccuracy.has_value());

	auto const accuracy = CreateTransformation(CreateCoordinateSystemFromEpsgCode(4807), CreateCoordinateSystemFromEpsgCode(4326), CreateOptionsWithOperationSelection(1193))->GetAccuracy();
	ASSERT_TRUE(accuracy.has_value());
	EXPECT_DOUBLE_EQ(*rotationAccuracy + *datumShiftAccuracy, *accuracy);
}

// ETRS89-ESP [REGENTE] geographic 3D (EPSG 11130) to ETRS89 geocentric (EPSG 4936): the null transformation within the
// ETRS89 datum ensemble, whose accuracy in the catalogue is 0.1 metres; the geocentric conversion adds 0 metres.
TEST(TransformationAccuracy, NullTransformationWithinDatumEnsembleHasTheEnsembleAccuracy)
{
	auto const accuracy = CreateTransformation(CreateCoordinateSystemFromEpsgCode(11130), CreateCoordinateSystemFromEpsgCode(4936))->GetAccuracy();
	ASSERT_TRUE(accuracy.has_value());
	EXPECT_DOUBLE_EQ(0.1, *accuracy);

	// WGS 84 (G1762) (EPSG 7665) to WGS 84 (EPSG 4979): the accuracy of the WGS 84 ensemble, 2 metres.
	auto const wgs84Accuracy = CreateTransformation(CreateCoordinateSystemFromEpsgCode(7665), CreateCoordinateSystemFromEpsgCode(4979))->GetAccuracy();
	ASSERT_TRUE(wgs84Accuracy.has_value());
	EXPECT_DOUBLE_EQ(2.0, *wgs84Accuracy);
}

// A datum shift built from the TOWGS84 parameters of a Well-Known Text definition has an unknown accuracy.
TEST(TransformationAccuracy, Towgs84DatumShiftHasUnknownAccuracy)
{
	auto const ed50 = GetCoordinateSystemFactory()->CreateFromWkt(
		R"WKT(GEOGCS["ED50",DATUM["European_Datum_1950",SPHEROID["International 1924",6378388,297],TOWGS84[-87,-98,-121,0,0,0,0]],PRIMEM["Greenwich",0],UNIT["degree",0.0174532925199433]])WKT");
	auto const wgs84 = GetCoordinateSystemFactory()->CreateFromWkt(
		R"WKT(GEOGCS["WGS 84",DATUM["WGS_1984",SPHEROID["WGS 84",6378137,298.257223563]],PRIMEM["Greenwich",0],UNIT["degree",0.0174532925199433]])WKT");
	EXPECT_FALSE(CreateTransformation(ed50, wgs84)->GetAccuracy().has_value());
}
