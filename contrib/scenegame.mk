# Include from a game Makefile after setting GAME and any project overrides.
ifndef GAME
$(error Set GAME to the scene name without .vengi)
endif

VENGI_DIR ?= vengi
BUILDTYPE ?= Release
SCENE ?= $(CURDIR)/build/$(GAME).vengi
SCENE_SCRIPT ?= $(CURDIR)/$(GAME).lua
ACTIVITY_TITLE ?= $(GAME)
VOXCONVERT ?= $(shell command -v vengi-voxconvert)
LUA ?= $(shell command -v lua5.4)

.PHONY: scene run web web-build discord deploy deploy-web
scene: scenegame-build
run: scenegame-run
web-build: scenegame-web-build
web: scenegame-web
discord: scenegame-discord
deploy: scenegame-deploy
deploy-web: scenegame-deploy-web

.PHONY: scenegame-build scenegame-run scenegame-web-build scenegame-web scenegame-discord
ifeq ($(VOXCONVERT),)
override VOXCONVERT := $(VENGI_DIR)/build/voxconvert/vengi-voxconvert
.PHONY: scenegame-converter
scenegame-build test-assets: scenegame-converter
scenegame-converter:
	$(MAKE) -C "$(VENGI_DIR)" voxconvert BUILDTYPE=$(BUILDTYPE)
endif

scenegame-build:
	mkdir -p build
	@test -z "$(MAP)" || ! test "$(MAP)" -ef "$(SCENE)" || { echo "Use a separate input map" >&2; exit 1; }
	"$(VOXCONVERT)" $(if $(MAP),--input "$(MAP)") $(if $(SCENE_ID),--scene-id "$(SCENE_ID)") --script "$(strip $(SCENE_SCRIPT) $(SCENE_ARGS))" --output "$(SCENE)" --force

ifneq ($(origin SCENE),command line)
scenegame-run scenegame-web-build scenegame-discord scenegame-deploy: scenegame-build
endif

scenegame-run scenegame-test-scene:
ifeq ($(SCENEGAME),)
	$(MAKE) -C "$(VENGI_DIR)" scenegame BUILDTYPE=$(BUILDTYPE)
endif
	"$(or $(SCENEGAME),$(VENGI_DIR)/build/scenegame/vengi-scenegame)" -set ui_showmetrics false --scene "$(SCENE)" $(ARGS)

ifeq ($(SCENEGAME_WEB),)
override SCENEGAME_WEB := $(VENGI_DIR)/build/emscripten/scenegame
.PHONY: scenegame-web-player
scenegame-web-build: scenegame-web-player
scenegame-web-player:
	$(MAKE) -C "$(VENGI_DIR)" emscripten-scenegame BUILDTYPE=$(BUILDTYPE)
endif

scenegame-web-build:
	mkdir -p build/web
	cp -R "$(SCENEGAME_WEB)/." build/web/
	cp "$(SCENE)" "build/web/$(GAME).vengi"
	@if test "$(GAME)" != scene; then ln -f "build/web/$(GAME).vengi" build/web/scene.vengi; fi
	sed 's|<body>|<body data-scene="$(GAME).vengi"$(if $(filter 1,$(SCENE_LANDSCAPE)), data-landscape)>|;s|<title>Vengi Scene Player</title>|<title>$(ACTIVITY_TITLE)</title>|' \
		build/web/vengi-scenegame.html > build/web/index.html
	cp build/web/index.html build/web/vengi-scenegame.html

scenegame-web: scenegame-web-build
	python3 "$(VENGI_DIR)/contrib/network/websocket_gateway.py" --directory build/web $(ARGS)

scenegame-discord:
	$(MAKE) -C "$(VENGI_DIR)" discord-activity BUILDTYPE=$(BUILDTYPE) ACTIVITY_TITLE="$(ACTIVITY_TITLE)" \
		ACTIVITY_SCENE="$(abspath $(SCENE))" ACTIVITY_DIR="$(CURDIR)/build/discord"

.PHONY: scenegame-deploy scenegame-deploy-web
scenegame-deploy-web: scenegame-web-build
scenegame-deploy-web: private web_upload := 1
scenegame-deploy scenegame-deploy-web:
	@test -n "$(DEPLOY_HOST)" && test -n "$(DEPLOY_DIR)" || { echo "Set DEPLOY_HOST and DEPLOY_DIR in config.mk" >&2; exit 1; }
	@{ echo 'cd "$(DEPLOY_DIR)"'; \
		upload() { tmp=".upload-$$$$-$${2##*/}"; printf '%s\n' "put \"$$1\" $$tmp" "chmod 644 $$tmp" "rename $$tmp \"$$2\""; }; \
		if test "$(web_upload)" = 1; then \
			echo '-mkdir po'; \
			for file in vengi-scenegame.js vengi-scenegame.wasm coi-serviceworker.js font.ttf $(wildcard build/web/po/*.po); do \
				file=$${file#build/web/}; upload "build/web/$$file" "$$file"; \
			done; \
		fi; \
		upload "$(SCENE)" "$(GAME).vengi"; \
		if test "$(web_upload)" = 1; then upload build/web/index.html index.html; fi; \
	} | sftp -b - "$(DEPLOY_HOST)"

ifneq ($(wildcard tests/run.lua),)
.PHONY: test scenegame-test
test: scenegame-test
ifeq ($(LUA),)
override LUA := build/lua
LUA_DIR := $(VENGI_DIR)/contrib/libs/lua54
scenegame-test: $(LUA)
$(LUA): $(filter-out $(LUA_DIR)/luac.c,$(wildcard $(LUA_DIR)/*.c))
	mkdir -p build
	$(CC) -o "$@" $^ -lm
endif
scenegame-test:
	"$(LUA)" tests/run.lua
endif

ifneq ($(wildcard tests/scene.lua),)
.PHONY: test-scene test-assets scenegame-test-scene
test-scene: scenegame-test-scene
scenegame-test-scene test-assets: override SCENE := $(CURDIR)/build/test/$(GAME).vengi
scenegame-test-scene: test-assets
endif
