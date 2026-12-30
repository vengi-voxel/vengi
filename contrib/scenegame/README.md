# SceneGame web distribution

The distribution packages compress JavaScript, WASM and VENGI files with
`gzip -9n`. Use the original build for local previews.

Configure the web server to serve precompressed assets at their original
URLs. With Nginx, enable `gzip_static always;`, `gunzip on;` and
`gzip_vary on;` in the server block. Let the static handler resolve
requests for the original URLs. A `try_files $uri $uri/ =404` check would
reject them before gzip_static can look for the compressed file.

In game projects using `contrib/scenegame.mk`, `make deploy` and
`make deploy-web` compress before SFTP. For manual publication, use
`make web-dist` or `make discord-dist` and publish the corresponding
`build/web-dist/` or `build/discord-dist/` tree.

By default, `make deploy-web` uploads a standalone player. To share a
player between games on one host, set `DEPLOY_ROOT` to the absolute SFTP
path of the document root in your local `config.mk`. The SFTP account
needs write access to the shared directories and permission to
create symbolic links. The browser HTML references the JS and WASM pair
under `/player/<content hash>/`. The loader finds the WASM next to itself.
The service worker retains its URL in the game directory for its scope.
Keep old player versions until clients using older HTML no longer need them.
Discord uses a separate single-threaded build behind the activity proxy.

In the standard player, Quit and Escape close the player. On vengi-voxel.de, quitting also
returns to the homepage. Games using their own menus can call
`g_ui.leaveGame()` and have a home link in the browser. A custom web shell
can handle a successful exit through `Module.onSceneQuit`.

A web shell may set `Module.onSceneFrame(metricsEnabled, playing, width, height)`
to observe rendered scene frames. The last two arguments are the scaled
scene target dimensions. Custom menus should pass active play to
`g_ui.useGameMenu(playing)` each tick. The shell can check `Module.sceneSource`
to distinguish hosted files from local uploads. The callback itself does
not transmit anything.

Set `Module.sceneMetricsEnabled` to a boolean before starting the player
to manage consent for all games in a web shell. Start with `false` and
set it to `true` only after consent. The player checks on each frame,
ignores saved per-player preferences and hides in-game metrics controls.
Leave the property undefined to use the standalone controls. High scores
are independent of this preference.

Run `node --test contrib/scenegame/test_navigation.cjs` to check the web
shell's navigation callbacks.

## Optional SceneGame builds

The following CMake options default to `OFF`. They affect only the
`scenegame` executable. VoxConvert, including its Lua import bindings,
keeps the general format registry in the same build tree.

| Option | Effect when enabled |
| --- | --- |
| `VENGI_SCENEGAME_VENGI_ONLY` | Load scenes directly with the VENGI reader. Use this for players that only need `.vengi` input. |
| `VENGI_SCENEGAME_EXTERNAL_FONTS` | On Emscripten, fetch Arimo, Lucide and the shared font before startup. |
| `VENGI_SCENEGAME_EXTERNAL_PO` | On Emscripten, fetch the player translation catalogs before startup. |

Use a separate build directory for the infrastructure player. When
external files are enabled, publish the generated `scene-assets/` directory
beside the HTML, even if the player script lives under `/player/`. The
loader resolves these URLs relative to the document. Their content hashes
allow long-lived immutable caching. Keep files referenced by older player
versions. The distribution and SFTP targets gzip these files like WASM.

To test fullscreen rotation in Chromium, install `playwright-core`, set
`CHROMIUM` to the browser executable and run
`node contrib/scenegame/test_fullscreen.cjs URL` against a served landscape
game. The test enters fullscreen during loading and checks the canvas pixel
size across rotations and after returning to windowed mode.

Touch browsers use a focused DOM input for the system keyboard when an
ImGui field is active. The room code requests a numeric keyboard. Run
`node contrib/scenegame/test_keyboard.cjs <drift-dash-player-url>` with
Playwright Core and CHROMIUM set to the Chromium executable to check entry,
deletion and focus release without opening a real room.
