/**
 * @file
 */

#include "OSMDataLoader.h"
#include "core/Hash.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "http/HttpCacheStream.h"

#include "math/Scalar.h"

namespace gis {

core::String OSMDataLoader::buildOverpassQuery(const Options &options) {
	// Convert radius in km to approximate lat/lon offsets
	const double latOffset = options.radiusKm / 111.32;
	const double lonOffset = options.radiusKm / (111.32 * cos(math::radians(options.lat)));

	const core::String bounds = core::String::format("(%f,%f,%f,%f);\n", options.lat - latOffset,
													  options.lon - lonOffset, options.lat + latOffset,
													  options.lon + lonOffset);
	core::String query = "[out:json][timeout:180];\n(\n";
	const auto select = [&](const char *filter) {
		query += "  ";
		query += filter;
		query += bounds;
	};
	if (options.includeBuildings) {
		select("way[\"building\"]");
		select("relation[\"building\"]");
		select("way[\"building:part\"]");
		select("relation[\"building:part\"]");
	}
	if (options.includeRoads) {
		select("way[\"highway\"]");
		select("node[\"highway\"=\"crossing\"]");
		select("node[\"traffic_sign\"]");
		select("way[\"railway\"]");
		select("way[\"aeroway\"]");
		select("way[\"aerialway\"]");
	}
	if (options.includeNatural) {
		select("node[\"natural\"=\"tree\"]");
		select("way[\"natural\"][\"natural\"!=\"water\"]");
		select("relation[\"natural\"][\"natural\"!=\"water\"]");
	}
	if (options.includeWater) {
		select("way[\"water\"]");
		select("way[\"waterway\"]");
		select("relation[\"water\"]");
		select("relation[\"waterway\"]");
		select("way[\"natural\"=\"water\"]");
		select("relation[\"natural\"=\"water\"]");
	}
	if (options.includeLanduse) {
		select("way[\"landuse\"]");
		select("relation[\"landuse\"]");
	}
	query += ");out geom;\n";
	return query;
}

core::String OSMDataLoader::buildCacheFilename(const Options &options, const core::String &endpoint) {
	const uint64_t key = core::hash(buildOverpassQuery(options).c_str(), core::hash(endpoint.c_str()));
	return core::String::format("osm_%016llx.osm.json", (unsigned long long)key);
}

core::String OSMDataLoader::download(const io::ArchivePtr &archive, const Options &options, const core::String &url,
									 core::String *cacheFilePath) {
	if (!options.valid()) {
		Log::error("OSM: Invalid coordinates or radius");
		return {};
	}
	Log::info("Downloading OSM data for lat=%.6f, lon=%.6f, radius=%.2fkm", options.lat, options.lon, options.radiusKm);

	const core::String &query = buildOverpassQuery(options);
	Log::debug("OSM Overpass query:\n%s", query.c_str());

	const core::String cacheFilename = buildCacheFilename(options, url);
	if (cacheFilePath != nullptr) {
		*cacheFilePath = cacheFilename;
	}

	const core::String postBody = "data=" + core::string::urlEncode(query);
	core::String downloadedJson = http::HttpCacheStream::stringPost(archive, cacheFilename, url, postBody);

	if (downloadedJson.empty()) {
		Log::error("Failed to download OSM data");
		return "";
	}

	Log::info("OSM data: %d bytes", (int)downloadedJson.size());
	return downloadedJson;
}

} // namespace gis
