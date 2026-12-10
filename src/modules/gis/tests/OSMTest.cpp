/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "gis/GMLParser.h"
#include "gis/GlobeProjection.h"
#include "gis/OSMDataLoader.h"
#include "gis/OSMParser.h"
#include <gtest/gtest.h>

namespace gis {

class OSMTest : public app::AbstractTest {};

TEST_F(OSMTest, testRoundTripAcrossDateLine) {
	const GlobeProjection globe(20.0f, 175.0f);
	const math::Vec3f pin = globe.project(40.0f, -170.0f);
	ASSERT_GT(pin.z, 0.0f);
	const math::Vec2f selected = globe.unproject(pin.x, pin.y);
	EXPECT_NEAR(40.0f, selected.x, 0.0001f);
	EXPECT_NEAR(-170.0f, selected.y, 0.0001f);
	EXPECT_LT(globe.project(-20.0f, -5.0f).z, 0.0f);
}

TEST_F(OSMTest, testParseRawElement) {
	core::DynamicArray<OSMElement> features;
	ASSERT_TRUE(parseOverpassJson(R"({"elements":[{"type":"node","id":4294967302,"lat":53.5,"lon":10.1,
		"tags":{"name":"Marker","source":"survey"}}]})",
								  features));
	ASSERT_EQ(1u, features.size());
	ASSERT_EQ(1u, features.front().geometry.size());
	EXPECT_EQ(4294967302LL, features.front().id);
	EXPECT_EQ("Marker", features.front().name);
	EXPECT_TRUE(features.front().properties.hasKey("source"));
	const math::Vec2d projected = projectToLocalMeters(53.5, 10.1, 53.5, 10.0);
	EXPECT_NEAR(6615.0, projected.x, 100.0);
	EXPECT_EQ(0.0, projected.y);
}

TEST_F(OSMTest, testNativeAxesAndRegion) {
	const GMLParser parser;
	core::DynamicArray<GMLParser::CityObject> objects;
	ASSERT_TRUE(parser.parseXMLFile(R"(<CityModel><cityObjectMember><GenericCityObject><lod2Geometry><Polygon><exterior>
		<LinearRing><posList>1 2 3  4 5 6  2 5 4  1 2 3</posList></LinearRing>
		</exterior></Polygon></lod2Geometry></GenericCityObject></cityObjectMember></CityModel>)",
									objects, ""));
	ASSERT_EQ(1u, objects.size());
	ASSERT_FALSE(objects.front().polygons.empty());
	ASSERT_FALSE(objects.front().polygons.front().vertices.empty());
	EXPECT_EQ(math::Vec3f(1.0f, 2.0f, 3.0f), objects.front().polygons.front().vertices.front());
	EXPECT_TRUE(GMLParser::intersects(objects.front(), math::Vec3d(2.0), math::Vec3d(4.0)));
	EXPECT_FALSE(GMLParser::intersects(objects.front(), math::Vec3d(10.0), math::Vec3d(20.0)));
}

TEST_F(OSMTest, testDownloadQueryAndCacheKeys) {
	OSMDataLoader::Options options;
	options.lat = 0.125;
	EXPECT_DOUBLE_EQ(0.05, options.radiusKm);
	const core::String query = OSMDataLoader::buildOverpassQuery(options);
	EXPECT_TRUE(query.contains("relation[\"building:part\"]"));
	EXPECT_TRUE(query.contains("way[\"railway\"]"));
	EXPECT_TRUE(query.contains("node[\"highway\"=\"crossing\"]"));
	EXPECT_TRUE(query.contains("node[\"traffic_sign\"]"));
	EXPECT_TRUE(query.contains("relation[\"natural\"=\"water\"]"));
	const core::String key = OSMDataLoader::buildCacheFilename(options, "https://overpass-one.example");
	EXPECT_NE(key, OSMDataLoader::buildCacheFilename(options, "https://overpass-two.example"));
	options.lat = -options.lat;
	EXPECT_NE(key, OSMDataLoader::buildCacheFilename(options, "https://overpass-one.example"));
	options.includeWater = false;
	EXPECT_FALSE(OSMDataLoader::buildOverpassQuery(options).contains("relation[\"natural\"=\"water\"]"));
	options.includeRoads = false;
	EXPECT_FALSE(OSMDataLoader::buildOverpassQuery(options).contains("node[\"traffic_sign\"]"));
}

} // namespace gis
