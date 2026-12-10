/**
 * @file
 */

#pragma once

#include "core/String.h"
#include "io/Archive.h"
#include "OSMSelection.h"

namespace gis {

class OSMDataLoader {
public:
	struct Options : OSMSelection {
		bool includeBuildings = true;
		bool includeRoads = true;
		bool includeNatural = true;
		bool includeWater = true;
		bool includeLanduse = true;
	};

	/**
	 * @brief Build the Overpass API query string for the given options.
	 */
	static core::String buildOverpassQuery(const Options &options);

	/**
	 * @brief Generate a cache filename for the query and Overpass endpoint.
	 */
	static core::String buildCacheFilename(const Options &options, const core::String &endpoint = "");

	/**
	 * @brief Download OSM data from the Overpass API with caching.
	 * @param archive The archive to use for caching (typically filesystem archive)
	 * @param options The download options (coordinates, radius, feature flags)
	 * @param url Overpass API endpoint
	 * @param[out] cacheFilePath Output parameter for the cache file path (for use with infiles)
	 * @return The downloaded JSON data, or empty string on failure
	 */
	static core::String download(const io::ArchivePtr &archive, const Options &options, const core::String &url,
								 core::String *cacheFilePath = nullptr);
};

} // namespace gis
