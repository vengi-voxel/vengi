# Only the GitHub Pages copies have public URLs. Keep the release archives portable.
cmake_minimum_required(VERSION 3.15)
get_filename_component(dir "${HTML}" DIRECTORY)
get_filename_component(app "${dir}" NAME)
set(url "https://vengi-voxel.github.io/vengi/html5/${app}/")
set(voxedit temple)
set(voxconvert station)
set(palconvert arcade)
set(thumbnailer grandprix)
set(scenegame airfield)
if (NOT DEFINED ${app})
	message(FATAL_ERROR "Unknown web tool: ${app}")
endif()
set(image "https://vengi-voxel.de/examples/${${app}}.webp")
file(READ "${HTML}" page)
string(REGEX MATCH "<title>([^<]+)</title>" original "${page}")
set(title "${CMAKE_MATCH_1}")
if (NOT title)
	message(FATAL_ERROR "Missing title in ${HTML}")
endif()
set(extra "")
if (app STREQUAL "scenegame")
	set(name "Vengi Scene Player")
	set(title "${name} - Open .vengi scenes online")
	set(description "Open a local .vengi file or explore an interactive voxel scene from a URL in the WebGL scene player.")
	set(extra "<meta name=\"description\" content=\"${description}\">")
else()
	string(REGEX REPLACE " - .*" "" name "${title}")
	# Emscripten can reorder attributes and unquote the description name.
	string(REGEX MATCH "<meta[^>]*name=\"?description\"?[^>]*>" meta "${page}")
	string(REGEX MATCH "content=\"([^\"]+)\"" content "${meta}")
	set(description "${CMAKE_MATCH_1}")
	if (NOT description)
		message(FATAL_ERROR "Missing description in ${HTML}")
	endif()
endif()
set(observer "")
if (app STREQUAL "voxedit" OR app STREQUAL "scenegame")
	# SDL sets the window title to the executable name at startup.
	set(observer [=[<script>
        new MutationObserver((changes, observer) => {
            observer.disconnect();
            if (document.title === 'vengi-@app@') {
                document.title = document.querySelector('meta[property="og:title"]').content;
            }
        }).observe(document.querySelector('title'), {childList: true});
        </script>]=])
	string(CONFIGURE "${observer}" observer @ONLY)
endif()
file(READ "${CMAKE_CURRENT_LIST_DIR}/wasm_head.html.in" head)
string(CONFIGURE "${head}" head @ONLY)
string(REPLACE "${original}" "${head}${observer}${extra}" page "${page}")
file(WRITE "${HTML}" "${page}")
configure_file("${HTML}" "${dir}/index.html" COPYONLY)
