Q              ?= @
UPDATEDIR      := /tmp
BUILDTYPE      ?= Debug
BUILDDIR       ?= ./build
LIBS_LOCAL     ?= 0
INSTALL_DIR    ?= $(BUILDDIR)
ifneq (,$(wildcard $(BUILDDIR)/vengi.xcodeproj))
GENERATOR      ?= Xcode
else
GENERATOR      ?= Ninja
endif
ifeq ($(GENERATOR),Xcode)
ALLTARGET      ?= ALL_BUILD
else
ALLTARGET      ?= all
endif
.DEFAULT_GOAL := $(ALLTARGET)
CMAKE          ?= cmake
EMSDK_DIR      ?= $(BUILDDIR)/emsdk
EMSDK_UPSTREAM ?= $(EMSDK_DIR)/upstream/emscripten/
EMCMAKE        ?= $(EMSDK_UPSTREAM)/emcmake
EMRUN          ?= $(EMSDK_UPSTREAM)/emrun
ifneq ($(filter Release RelWithDebInfo,$(BUILDTYPE)),)
SANITIZERS     ?= OFF
else
SANITIZERS     ?= ON
endif
CMAKE_INTERNAL_OPTIONS ?= -DUSE_GLSLANG_VALIDATOR=ON -DUSE_LINK_TIME_OPTIMIZATION=OFF -DUSE_SANITIZERS=$(SANITIZERS) -DCMAKE_BUILD_TYPE=$(BUILDTYPE) -G"$(GENERATOR)" --graphviz=$(BUILDDIR)/deps.dot -DUSE_LIBS_FORCE_LOCAL=$(LIBS_LOCAL)
CMAKE_OPTIONS          ?=
CLANGBUILDANALYZER     ?= $(shell command -v ClangBuildAnalyzer 2>/dev/null || command -v ClangBuildAnalyzer-linux 2>/dev/null || echo ClangBuildAnalyzer)
ifneq ($(Q),@)
	CTEST_FLAGS ?= -V
else
	CTEST_FLAGS ?=
endif
ifeq ($(OS),)
	OS := $(shell uname -s)
endif

ANDROID_SCRIPT := $(CURDIR)/contrib/scripts/android.sh
DEB_SCRIPT := $(CURDIR)/contrib/scripts/deb.sh

.PHONY: android android-setup android-apk android-emulator android-run android-tests android-install android-start android-stop android-logs android-clean

android android-apk:
	$(Q)BUILDTYPE=$(BUILDTYPE) $(ANDROID_SCRIPT) build

android-setup:
	$(Q)$(ANDROID_SCRIPT) setup

android-emulator:
	$(Q)$(ANDROID_SCRIPT) emulator

android-install:
	$(Q)$(ANDROID_SCRIPT) install

android-start:
	$(Q)$(ANDROID_SCRIPT) start

android-logs:
	$(Q)$(ANDROID_SCRIPT) logs

android-run:
	$(Q)BUILDTYPE=$(BUILDTYPE) $(ANDROID_SCRIPT) run

android-tests:
	$(Q)BUILDTYPE=$(BUILDTYPE) $(ANDROID_SCRIPT) tests

android-stop:
	$(Q)$(ANDROID_SCRIPT) stop

android-clean:
	$(Q)rm -rf build/android build/android-host build/android-tests android-project/app/build android-project/build android-project/.gradle

ifeq ($(OS),Darwin)
define APP_PATH
	$(BUILDDIR)/$1/vengi-$1.app
endef
define EXEC_PATH
	open $(call APP_PATH $1)
endef
else
define EXEC_PATH
	$(BUILDDIR)/$1/vengi-$1
endef
endif


$(ALLTARGET): $(BUILDDIR)/CMakeCache.txt
	$(Q)$(CMAKE) --build $(BUILDDIR) --config $(BUILDTYPE) --target $@
ifneq ($(OS),Windows_NT)
	$(Q)$(CMAKE) -E create_symlink $(BUILDDIR)/compile_commands.json compile_commands.json
endif

$(BUILDDIR)/CMakeCache.txt:
	$(CMAKE) -H$(CURDIR) -B$(BUILDDIR) $(CMAKE_INTERNAL_OPTIONS) $(CMAKE_OPTIONS)

.PHONY: minigolf-assets run-minigolf minigolf-browser-assets server-minigolf-browser
ifeq ($(OS),Darwin)
MINIGOLF_ARGUMENTS := --args
MINIGOLF_CONVERT := open -W $(call APP_PATH,voxconvert)
else
MINIGOLF_CONVERT := $(call EXEC_PATH,voxconvert)
endif
MINIGOLF_SCENE := $(abspath $(BUILDDIR)/minigolf/clover-green.vengi)

minigolf-assets: voxconvert
	$(Q)$(CMAKE) -E make_directory "$(dir $(MINIGOLF_SCENE))"
	$(Q)$(MINIGOLF_CONVERT) $(MINIGOLF_ARGUMENTS) --script "$(CURDIR)/data/minigolf/clover-green.lua $(CURDIR)/data/minigolf/putt.lua" --output "$(MINIGOLF_SCENE)" --force

run-minigolf: minigolf-assets
	$(Q)$(MAKE) scenegame
	$(Q)$(call EXEC_PATH,scenegame) $(MINIGOLF_ARGUMENTS) --scene "$(MINIGOLF_SCENE)"

minigolf-browser-assets: minigolf-assets
	$(Q)$(MAKE) emscripten-scenegame
	$(Q)$(CMAKE) -E copy_if_different "$(MINIGOLF_SCENE)" build/emscripten/scenegame/scene.vengi

server-minigolf-browser: minigolf-browser-assets
	$(Q)python3 contrib/network/websocket_gateway.py --directory build/emscripten/scenegame

DISCORD_BUILD := $(abspath $(BUILDDIR)/discord)
ifeq ($(words $(wildcard contrib/discord/terms.html contrib/discord/privacy.html)),2)
DISCORD_PAGES := terms privacy
else
DISCORD_HIDE_LINKS := -e '/<nav /,/<\/nav>/d'
endif

.PHONY: discord-activity discord-player
discord-player: $(BUILDDIR)/CMakeCache.txt $(EMSDK_DIR)/emsdk_env.sh
	$(Q)$(CMAKE) --build $(BUILDDIR) --target engine_codegen
	$(Q)$(CMAKE) -E copy_directory $(BUILDDIR)/generated $(DISCORD_BUILD)/wasm/generated
	$(Q)$(EMCMAKE) $(CMAKE) -S . -B $(DISCORD_BUILD)/wasm -GNinja -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON -DUSE_LINK_TIME_OPTIMIZATION=OFF -DUSE_SANITIZERS=OFF -DVENGI_PTHREAD_POOL_SIZE=0
	$(Q)$(CMAKE) --build $(DISCORD_BUILD)/wasm --target scenegame

ACTIVITY_TITLE ?= Vengi
ACTIVITY_DIR ?= $(DISCORD_BUILD)/site
discord-activity: discord-player
	$(Q)test -f "$(ACTIVITY_SCENE)" || { echo "Set ACTIVITY_SCENE to a .vengi file" >&2; exit 1; }
	$(Q)npm ci --prefix contrib/discord --ignore-scripts --no-audit --no-fund
	$(Q)npm --prefix contrib/discord test
	$(Q)npm run --prefix contrib/discord build -- --outfile=$(ACTIVITY_DIR)/activity.js
	$(Q)$(CMAKE) -E copy_if_different contrib/discord/legal.css $(ACTIVITY_SCENE) \
		$(DISCORD_BUILD)/wasm/scenegame/vengi-scenegame.js $(DISCORD_BUILD)/wasm/scenegame/vengi-scenegame.wasm $(ACTIVITY_DIR)/
	$(Q)for page in index $(DISCORD_PAGES); do \
		sed $(DISCORD_HIDE_LINKS) -e 's/@TITLE@/$(ACTIVITY_TITLE)/g;s/@SCENE@/$(basename $(notdir $(ACTIVITY_SCENE)))/g' \
			contrib/discord/$$page.html > $(ACTIVITY_DIR)/$$page.html || exit 1; \
	done

release:
	$(Q)$(MAKE) BUILDTYPE=RelWithDebInfo

tests-voxedit:
	$(Q)$(CMAKE) -H$(CURDIR) -B$(BUILDDIR)-$@ $(CMAKE_INTERNAL_OPTIONS) $(CMAKE_OPTIONS) -DUSE_IMGUITESTENGINE=On
	$(Q)$(CMAKE) --build $(BUILDDIR)-$@ --target engine_codegen
	$(Q)$(CMAKE) --build $(BUILDDIR)-$@ --target $@
	$(Q)cd $(BUILDDIR)-$@ && ctest -V -R '^$@$$'

clean:
	$(Q)git clean -fdx $(BUILDDIR)

distclean:
	$(Q)git clean -fdx

analysebuild:
	$(Q)ccache -cC
	$(Q)rm -rf $(BUILDDIR)/analyse
	$(Q)mkdir -p $(BUILDDIR)/analyse
	$(Q)CC=clang CXX=clang++ $(CMAKE) -H$(CURDIR) -B$(BUILDDIR)/analyse $(CMAKE_INTERNAL_OPTIONS) $(CMAKE_OPTIONS) -DUSE_SANITIZERS=OFF
	$(Q)$(CLANGBUILDANALYZER) --start $(BUILDDIR)/analyse
	$(Q)$(CMAKE) --build $(BUILDDIR)/analyse --target $(ALLTARGET)
	$(Q)$(CLANGBUILDANALYZER) --stop $(BUILDDIR)/analyse $(BUILDDIR)/analyse/capture_file
	$(Q)$(CLANGBUILDANALYZER) --analyze $(BUILDDIR)/analyse/capture_file

# Preprocessed header/TU line counts - see cmake/LineCount.cmake
# Opt-in: enables -DLINECOUNT=ON then builds the requested target.
#   make linecount
#   make linecount-cpp
#   make linecount-why-voxedit-util-SceneManager
.PHONY: linecount-enable linecount linecount-cpp
linecount-enable: $(BUILDDIR)/CMakeCache.txt
	$(Q)grep -q '^LINECOUNT:BOOL=ON$$' $(BUILDDIR)/CMakeCache.txt 2>/dev/null || \
		$(CMAKE) -DLINECOUNT=ON $(BUILDDIR)

linecount linecount-cpp: linecount-enable
	$(Q)$(CMAKE) --build $(BUILDDIR) --config $(BUILDTYPE) --target $@

linecount-%: linecount-enable
	$(Q)$(CMAKE) --build $(BUILDDIR) --config $(BUILDTYPE) --target $@

# List CMake/Ninja build targets (e.g. linecount-why-* when LINECOUNT=ON).
.PHONY: help
help: $(BUILDDIR)/CMakeCache.txt
	$(Q)$(CMAKE) --build $(BUILDDIR) --config $(BUILDTYPE) --target help

%.png: data/voxedit/%.vengi
	$(Q)$(call EXEC_PATH,thumbnailer) -s 128 --use-scene-camera --input $< --output data/voxedit/$@
	$(Q)pngquant -f --ext .png data/voxedit/$@

thumbnails: thumbnailer $(patsubst data/voxedit/%.vengi,%.png,$(wildcard data/voxedit/*.vengi))

.PHONY: $(BUILDDIR)/POTFILES
$(BUILDDIR)/POTFILES:
	$(Q)git grep -l -w "[NC]*_(" src/ > $@

data/vengi.pot: $(BUILDDIR)/POTFILES

pot: data/vengi.pot
	$(Q)xgettext --directory=. --output=$< --omit-header --package-name=vengi \
		--no-location --sort-by-file \
		--keyword=_ --keyword=N_ --keyword="C_:1c,2" --keyword="NC_:1c,2" \
		-C --files-from=$(BUILDDIR)/POTFILES

POFILES := $(wildcard data/shared/*.po)

data/shared/%.po: pot
	$(Q)echo -n "$@: "
	$(Q)msgmerge --update $@ data/vengi.pot

po: $(POFILES)

doc-images:
	$(Q)pngquant -f --ext .png docs/img/*.png

deb-changelog:
	$(Q)contrib/installer/linux/changelog.py docs/CHANGELOG.md > debian/changelog

.PHONY: debian/vengi-palconvert.bash-completion
debian/vengi-palconvert.bash-completion: palconvert
	$(Q)$(call EXEC_PATH,palconvert) --completion bash > $@

.PHONY: debian/vengi-voxconvert.bash-completion
debian/vengi-voxconvert.bash-completion: voxconvert
	$(Q)$(call EXEC_PATH,voxconvert) --completion bash > $@

.PHONY: debian/vengi-voxedit.bash-completion
debian/vengi-voxedit.bash-completion: voxedit
	$(Q)$(call EXEC_PATH,voxedit) --completion bash > $@

.PHONY: debian/vengi-thumbnailer.bash-completion
debian/vengi-thumbnailer.bash-completion: thumbnailer
	$(Q)$(call EXEC_PATH,thumbnailer) --completion bash > $@

.PHONY: deb-bash-completion
deb-bash-completion: debian/vengi-palconvert.bash-completion debian/vengi-voxconvert.bash-completion debian/vengi-voxedit.bash-completion debian/vengi-thumbnailer.bash-completion

.PHONY: deb deb-image deb-shell deb-clean
deb:
	$(Q)DEB_OUT_DIR="$${DEB_OUT_DIR:-$(BUILDDIR)/deb}" $(DEB_SCRIPT) build

deb-image:
	$(Q)$(DEB_SCRIPT) image

deb-shell:
	$(Q)DEB_OUT_DIR="$${DEB_OUT_DIR:-$(BUILDDIR)/deb}" $(DEB_SCRIPT) shell

deb-clean:
	$(Q)DEB_OUT_DIR="$${DEB_OUT_DIR:-$(BUILDDIR)/deb}" $(DEB_SCRIPT) clean

tests:
	$(Q)ctest --test-dir $(BUILDDIR) $(CTEST_FLAGS)

package: voxedit thumbnailer voxconvert palconvert $(BUILDDIR)/CMakeCache.txt
ifeq ($(OS),Windows_NT)
	$(Q)cd $(BUILDDIR) & cpack
else
	$(Q)cd $(BUILDDIR); cpack
endif
ifeq ($(OS),Darwin)
	$(MAKE) mac-sign-dmg
endif

ifeq ($(OS),Darwin)
xcode-local:
	$(Q)$(MAKE) LIBS_LOCAL=1 GENERATOR=Xcode

# create an app password for notarization
# https://appleid.apple.com/ - needed for the mac-notarize target
mac-app-password:
	$(Q)xcrun notarytool store-credentials "KC_PROFILE" --apple-id martin.gerhardy@gmail.com --team-id "Apple Distribution"

mac-verify-signatures-app:
	$(Q)codesign --verify --verbose=2 $(call APP_PATH,voxedit)
	$(Q)codesign --verify --verbose=2 $(call APP_PATH,thumbnailer)
	$(Q)codesign --verify --verbose=2 $(call APP_PATH,voxconvert) # doesn't work
	$(Q)codesign --verify --verbose=2 $(call APP_PATH,palconvert) # doesn't work

mac-sign-dmg:
	$(Q)codesign --force --verbose=2 --sign "Apple Distribution" $(BUILDDIR)/*.dmg

mac-verify-signatures-dmg:
	$(Q)codesign --verify --verbose=2 $(BUILDDIR)/*.dmg

mac-verify-signatures: mac-verify-signatures-app mac-verify-signatures-dmg

# https://developer.apple.com/documentation/security/notarizing_macos_software_before_distribution/customizing_the_notarization_workflow
mac-notarize: mac-sign-dmg
	$(Q)xcrun notarytool submit $(BUILDDIR)/*.dmg --keychain-profile "KC_PROFILE" --wait

# If you distribute your software via a custom third-party installer, you need two rounds of notarization.
# First you notarize the installer’s payload (everything the installer will install). You then package the
# notarized (and stapled, as described in Staple the ticket to your distribution) items into the installer
# and notarize it as you would any other executable. If you use a network installer, separately notarize
# both the installer and the items it downloads.
mac-staple: mac-notarize
	$(Q)xcrun stapler staple $(BUILDDIR)/*.dmg

mac-verify-notarize:
	$(Q)xcrun spctl --assess --type open --context context:primary-signature --ignore-cache --verbose=2 $(BUILDDIR)/*.dmg
endif

.PHONY: cmake
cmake:
	$(Q)$(CMAKE) -H$(CURDIR) -B$(BUILDDIR) $(CMAKE_INTERNAL_OPTIONS) $(CMAKE_OPTIONS)

.PHONY: ccmake
ccmake:
	$(Q)ccmake -B$(BUILDDIR) -S.

release-%:
	$(Q)$(MAKE) BUILDTYPE=Release $(subst release-,,$@)

shelltests: all
	$(Q)cd $(BUILDDIR) && ctest -V -C $(BUILDTYPE) -R shelltests-

formatprinter thumbnailer voxedit scenegame voxconvert palconvert update-videobindings engine_codegen: $(BUILDDIR)/CMakeCache.txt
	$(Q)$(CMAKE) --build $(BUILDDIR) --target $@
	$(Q)$(CMAKE) --install $(BUILDDIR) --component $@ --prefix $(INSTALL_DIR)/install-$@/usr
ifneq ($(OS),Windows_NT)
	$(Q)$(CMAKE) -E create_symlink $(BUILDDIR)/compile_commands.json compile_commands.json
endif

%-run %-memcheckxml %-memcheck %-debug %-apitrace %-perf %-heaptrack %-install-desktop tests-%: $(BUILDDIR)/CMakeCache.txt
	$(Q)$(CMAKE) --build $(BUILDDIR) --target $@

docs/Formats.md: formatprinter
	$(Q)$(call EXEC_PATH,formatprinter) --language en_GB --markdown > $@

.PHONY: lua-api lua-linter-config
lua-api: lua-linter-config
	$(Q)mkdir -p docs/lua
	$(Q)$(call EXEC_PATH,formatprinter) --lua-api | awk '/^--- BEGIN FILE: / { gsub(/^--- BEGIN FILE: /, ""); gsub(/ ---$$/, ""); file="docs/" $$0; next } /^--- END FILE ---/ { close(file); file=""; next } file { print > file }'

lua-linter-config: formatprinter
	$(Q)tmp=$$(mktemp -d .lua-linter-config.XXXXXX) && \
		trap 'rm -rf "$$tmp"' EXIT && \
		$(if $(filter Darwin,$(OS)),"$(call APP_PATH,formatprinter)/Contents/MacOS/vengi-formatprinter",$(call EXEC_PATH,formatprinter)) \
			--lua-linter-config luarc > "$$tmp/.luarc.json" && \
		$(if $(filter Darwin,$(OS)),"$(call APP_PATH,formatprinter)/Contents/MacOS/vengi-formatprinter",$(call EXEC_PATH,formatprinter)) \
			--lua-linter-config luacheck > "$$tmp/.luacheckrc" && \
		mv "$$tmp/.luarc.json" .luarc.json && mv "$$tmp/.luacheckrc" src/.luacheckrc

contrib/installer/windows/wixpatch.xml: formatprinter
	$(Q)$(call EXEC_PATH,formatprinter) --language en_GB --wix > $@

tools/html/data.js: formatprinter
	$(Q)printf "const jsonData = " > $@
	$(Q)$(call EXEC_PATH,formatprinter) --language en_GB --palette --image --voxel | jq >> $@

contrib/installer/linux/x-voxel.xml: formatprinter
	$(Q)$(call EXEC_PATH,formatprinter) --language en_GB --mimeinfo > $@
	$(Q)contrib/installer/linux/mimetypes.py

contrib/installer/osx/voxelthumb.plist.in: formatprinter
	$(Q)$(call EXEC_PATH,formatprinter) --language en_GB --qlthumbnail > $@

contrib/installer/osx/entitlements.plist: formatprinter
	$(Q)$(call EXEC_PATH,formatprinter) --language en_GB --entitlements > $@

contrib/installer/osx/%.plist.in: formatprinter
	$(Q)$(call EXEC_PATH,formatprinter) --language en_GB --plist > $@

contrib/installer/linux/%.man.in: formatprinter
	$(Q)$(call EXEC_PATH,formatprinter) --language en_GB --manpage $* > $@

manpages: contrib/installer/linux/voxconvert.man.in contrib/installer/linux/palconvert.man.in contrib/installer/linux/thumbnailer.man.in contrib/installer/linux/application.man.in
plists: contrib/installer/osx/application.plist.in contrib/installer/osx/voxedit.plist.in contrib/installer/osx/voxelthumb.plist.in contrib/installer/osx/entitlements.plist
formats: manpages plists tools/html/data.js contrib/installer/linux/x-voxel.xml docs/Formats.md contrib/installer/windows/wixpatch.xml
metainfo:
	$(Q)contrib/installer/linux/metainfo.py contrib/installer/linux/io.github.vengi_voxel.vengi.voxedit.metainfo.xml docs/CHANGELOG.md
prepare-release: formats metainfo find-undocumented-cvars po lua-api check-header-guards

dependency-%:
	$(Q)$(CMAKE) -H$(CURDIR) -B$(BUILDDIR) $(CMAKE_INTERNAL_OPTIONS) $(CMAKE_OPTIONS)
	$(Q)dot -Tsvg $(BUILDDIR)/deps.dot.$(subst dependency-,,$@) -o $(BUILDDIR)/deps.dot.$(subst dependency-,,$@).svg;
	$(Q)xdg-open $(BUILDDIR)/deps.dot.$(subst dependency-,,$@).svg;

tracy:
	$(Q)git submodule update --init --recursive
	$(Q)cmake -Hsrc/modules/core/tracy/profiler -Bsrc/modules/core/tracy/profiler/build -DLEGACY=ON -G$(GENERATOR) -DCMAKE_BUILD_TYPE=Release
	$(Q)cmake --build src/modules/core/tracy/profiler/build --config Release --parallel
	$(Q)src/modules/core/tracy/profiler/build/tracy-profiler

run-api:
	$(Q)mkdir -p $(BUILDDIR)/api/scripts/script
	$(Q)mkdir -p $(BUILDDIR)/api/scripts/brush
	$(Q)mkdir -p $(BUILDDIR)/api/crashlogs
	$(Q)cp -u $(CURDIR)/src/modules/voxelgenerator/lua/scripts/*.lua $(BUILDDIR)/api/scripts/script/ 2>/dev/null || true
	$(Q)cp -u $(CURDIR)/src/modules/voxelgenerator/lua/scripts/*.json $(BUILDDIR)/api/scripts/script/ 2>/dev/null || true
	$(Q)cp -u $(CURDIR)/src/tools/voxedit/modules/voxedit-util/lua/brushes/*.lua $(BUILDDIR)/api/scripts/brush/ 2>/dev/null || true
	$(Q)cp -u $(CURDIR)/src/tools/voxedit/modules/voxedit-util/lua/brushes/*.json $(BUILDDIR)/api/scripts/brush/ 2>/dev/null || true
	$(Q)cp $(CURDIR)/tools/api/config.ini $(BUILDDIR)/api/config.ini
	$(Q)cd $(BUILDDIR)/api && python3 $(CURDIR)/tools/api/vengi.py

tests-api:
	$(Q)cd $(CURDIR)/tools/api && python3 -m pytest tests/ -v

update-libs:
	$(Q)python3 tools/update-dependencies.py

update-fonts:
	curl -o $(UPDATEDIR)/arimo.zip https://fonts.google.com/download?family=Arimo
	unzip -jo $(UPDATEDIR)/arimo.zip static/Arimo-Regular.ttf -d data/ui

update-icons:
	$(Q)rm -rf $(BUILDDIR)/IconFontCppHeaders
	$(Q)git clone https://github.com/juliettef/IconFontCppHeaders.git $(BUILDDIR)/IconFontCppHeaders
	$(Q)cd $(BUILDDIR)/IconFontCppHeaders && python3 GenerateIconFontCppHeaders.py
	$(Q)cp $(BUILDDIR)/IconFontCppHeaders/IconsLucide.h src/modules/ui/IconsLucide.h
	$(Q)curl -L https://unpkg.com/lucide-static@latest/font/lucide.ttf -o data/ui/lucide.ttf

update-tracy:
	git submodule update --remote --merge src/modules/core/tracy

appimage: voxedit
	$(Q)cd $(BUILDDIR) && cmake --install . --component voxedit --prefix install-voxedit/usr
	$(Q)cd $(BUILDDIR) && curl https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20220822-1/linuxdeploy-x86_64.AppImage --output linuxdeploy-x86_64.AppImage --silent -L -f
	$(Q)chmod +x $(BUILDDIR)/linuxdeploy-x86_64.AppImage
	$(Q)$(BUILDDIR)/linuxdeploy-x86_64.AppImage --output=appimage --appdir $(BUILDDIR)/install-voxedit

build/emsdk/emsdk_env.sh:
	git clone https://github.com/emscripten-core/emsdk.git $(BUILDDIR)/emsdk
	$(BUILDDIR)/emsdk/emsdk install latest
	$(BUILDDIR)/emsdk/emsdk activate latest

emscripten-%: $(BUILDDIR)/CMakeCache.txt build/emsdk/emsdk_env.sh
	$(Q)$(CMAKE) --build $(BUILDDIR) --target engine_codegen
	$(Q)mkdir -p build/emscripten
	$(Q)rm -rf build/emscripten/generated
	$(Q)cp -r $(BUILDDIR)/generated build/emscripten
	$(EMCMAKE) $(CMAKE) -H$(CURDIR) -Bbuild/emscripten $(CMAKE_INTERNAL_OPTIONS) $(CMAKE_OPTIONS) -DCMAKE_BUILD_TYPE=$(BUILDTYPE) -DCMAKE_DISABLE_PRECOMPILE_HEADERS=On -DUSE_LINK_TIME_OPTIMIZATION=Off
	$(Q)$(CMAKE) --build build/emscripten --target $(subst emscripten-,,$@)

run-emscripten-%: emscripten-%
	$(Q)$(EMRUN) build/emscripten/$(subst run-emscripten-,,$@)/vengi-$(subst run-emscripten-,,$@).html

server-emscripten-%: emscripten-%
	$(Q)contrib/installer/emscripten/server.py -d build/emscripten/$(subst server-emscripten-,,$@)

.PHONY: check-header-guards
check-header-guards:
	$(Q)python3 tools/check-header-guards.py

find-undocumented-cvars:
	$(Q)for i in $$(cat ./src/modules/core/ConfigVar.h | grep -i Voxformat | awk -F '"' '{ print $$2 }'); do \
		grep -q $$i docs/Configuration.md; \
		if [ $$? -ne 0 ]; then echo $$i; fi; \
	done
	$(Q)for i in $$(cat ./src/modules/core/ConfigVar.h | grep -i Palformat | awk -F '"' '{ print $$2 }'); do \
		grep -q $$i docs/Configuration.md; \
		if [ $$? -ne 0 ]; then echo $$i; fi; \
	done

COVERAGE_BUILDDIR ?= $(BUILDDIR)/coverage
COVERAGE_TARGETS  ?= $(ALLTARGET)
COVERAGE_GCOV     ?= gcov
GCOVR             ?= gcovr

.PHONY: coverage coverage-reset coverage-report
coverage:
	$(Q)$(CMAKE) -S "$(CURDIR)" -B "$(COVERAGE_BUILDDIR)" $(filter-out --graphviz=%,$(CMAKE_INTERNAL_OPTIONS)) $(CMAKE_OPTIONS) -DUSE_IMGUITESTENGINE=ON -DUSE_COVERAGE=ON -DUSE_SANITIZERS=OFF -DUSE_LINK_TIME_OPTIMIZATION=OFF -DUNITTESTS=ON
	$(Q)$(CMAKE) --build "$(COVERAGE_BUILDDIR)" --config $(BUILDTYPE) --target engine_codegen $(COVERAGE_TARGETS)
	$(Q)$(MAKE) coverage-reset
	$(Q)status=0; \
		ctest --test-dir "$(COVERAGE_BUILDDIR)" -C $(BUILDTYPE) --output-on-failure --no-tests=error $(CTEST_FLAGS) || status=$$?; \
		$(MAKE) coverage-report || exit $$?; \
		exit $$status

coverage-reset:
	$(Q)find "$(COVERAGE_BUILDDIR)" -type f -name '*.gcda' -delete

coverage-report:
	$(Q)$(CMAKE) -E make_directory "$(COVERAGE_BUILDDIR)/out"
	$(Q)$(GCOVR) --root "$(CURDIR)" --gcov-ignore-parse-errors --gcov-executable "$(COVERAGE_GCOV)" --filter 'src/' \
		--exclude 'src/(.*/)?(external|third_party|tests|dearimgui|tracy)/' --exclude '.*Benchmark.cpp' --print-summary \
		--json "$(COVERAGE_BUILDDIR)/coverage.json" --html-details "$(COVERAGE_BUILDDIR)/out/index.html" \
		"$(COVERAGE_BUILDDIR)"
	$(Q)xdg-open "$(COVERAGE_BUILDDIR)/out/index.html"
