# Building

The project should work on Linux, Windows and OSX. It should work with any ide that is either supported by cmake or has direct cmake support. Personally I'm using vscode with clangd at the moment. But also the command line with plain old `make`.

## Linux

There is a `Makefile` wrapper around the build system. You can just run `make` in the project root folder.

Every project has some extra CMake targets. There are e.g. `voxedit-run`, `voxedit-debug` and `voxedit-perf` if the needed tools were found during cmake's configure phase.

That means that you can compile a single target by typing `make voxedit`, run it by typing `make voxedit-run`, debug it by typing `make voxedit-debug` and profile it by
typing `make voxedit-perf`. There are also other targets for valgrind - just use the tab completion in the build folder to get a list.

## Windows

The project can be built with every ide that supports cmake. QTCreator, Eclipse CDT, vscode or Visual Studio. Just install cmake, generate the project files, and open them in your ide.

> Set up ninja to speed up the whole build-link-run cycle a lot!

### Visual Studio Code

* Download ninja [ninja-build.org](https://ninja-build.org/)
* Download cmake [cmake.org/download](https://cmake.org/download/)
* Download vscode [code.visualstudio.com](https://code.visualstudio.com/)
* Download Visual Studio (for the compiler) [visualstudio.microsoft.com](https://visualstudio.microsoft.com/vs/community/)

Inside vscode you have to install the c++ plugins. The easiest might be to install the c++ plugins from microsoft. Just make sure the cmake plugin is part of the collection.

If you have problems with the intellisense plugin from microsoft, you can also use the clangd plugin.

Open your git clone directory in vscode and let it configure via cmake. It will pick ninja and the visual studio compiler automatically.

### Make

In order to use the `Makefile`, you should install ninja (see above), gnu make, start **Native Tools Command Prompt** from your start menu, and just run `make` in that shell in your git clone directory. Keep in mind that ninja, make and cmake must be available via PATH environment variable.

Check out the Linux section about more details regarding the `Makefile` targets.

---

> Here is a step-by-step guide from a user to compile vengi on a windows machine via command line make. After you've downloaded the above mentioned software, run the following steps:
>
> * Install CMake
> * Win+R > type `sysdm.cpl` > Advanced > Environment Variables...
> * Click "New" and add this to your `PATH`: `C:/Program Files (x86)/GnuWin32/bin`
> * Add `ninja.exe` to `PATH` or if you're lazy paste it into `C:/Program Files (x86)/GnuWin32/bin`
> * Install Visual Studio Community
>   * You need to add at least 2 Workloads before installation: "MSVC" & "C++ Address Sanitizer"
>   * Navigate find the C/C++ compiler `cl.exe` somewhere in `C:/Program Files/Microsoft Visual Studio/<year>/Community/VC/Tools/MSVC/<version>/bin/Hostx64/x64/cl.exe` and copy this path. Example: `C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Tools/MSVC/14.38.33130/bin/Hostx64/x64/cl.exe`
>   * Copy the path in the folder address bar and add 3 more environment variables `CC` and `CMAKE_C_COMPILER` and `CMAKE_CXX_COMPILER `with this path value.
>   * Then add just the directory (without `cl.exe`) into the `PATH` environment variable
>   * Open Visual Studio Community > Skip Sign-In > Skip this for Now
>   * Restart computer
> * Windows > Search > `x64` > open: `x64 Native Tools Command Prompt for VS 2022`
> * `cd` to the vengi folder
> * Type `make` to configure and build or build specific targets like `make voxedit` or `make voxconvert`
>
> ![Environment vars](img/win-envvars.png)
> ![Add workloads](img/win-visualstudio-workloads.png)
> ![Select workloads](img/win-visualstudio-configure.png)
> ![Installation](img/win-visualstudio-install.png)
>
> If you want to go further, install vcpkg - see [dependencies](Dependencies.md) for the command line - but you can skip here if you don't want vcpkg.

### Windows test signing

Run the Build workflow on master with "Request SignPath test signatures for the Windows tools" enabled.
The Windows Release job submits the win-tools-unsigned artifact to the vengi project's test-signing policy.
If SignPath requests approval, approve it within 10 minutes. Download win-tools-test-signed from that workflow run.
The test certificate is self-signed. Update its thumbprint in the workflow when renewing it.
Release tags use the policy in SIGNPATH_RELEASE_POLICY when configured. Test signatures are never published to itch.io.

## Mac

You can generate your xcode project via cmake or build like this:

```bash
mkdir build
cd build
cmake ..
cmake --build .
```

If you are using the cmake Makefile generator, you get the same targets as for Linux above. You can also just type `make voxedit-run` to compile and run only VoxEdit.

## Android

`contrib/scripts/android.sh` installs the current SDK, NDK r30, and an emulator image, then builds a VoxEdit APK. The GitHub Actions job runs the same script. JDK 17 or newer is required (21 is what CI uses).

```bash
make android-setup   # SDK, NDK, emulator, AVD (skips packages that already exist)
make android         # arm64-v8a debug APK (native libs follow BUILDTYPE, default Debug)
make android-run     # host-ABI APK, boot the emulator, install, launch VoxEdit
make android-tests   # host-ABI gtest binaries, boot the emulator, run them
make android-logs    # logcat for SDL / VoxEdit
make android-stop
```

`make android BUILDTYPE=Release` matches the CI build. The APK is `android-project/app/build/outputs/apk/debug/app-debug.apk`. A connected device is used when one is already listed by adb; otherwise the script starts the `vengi-tablet-<abi>` AVD with the Pixel Tablet hardware profile. Set `ANDROID_AVD` to select an existing AVD or set `ANDROID_AVD_DEVICE` together with a new AVD name to create one with a different hardware profile.

For a touch smoke test, tap or drag with the mouse in the emulator window. Hold Ctrl (Command on macOS) for the emulator's two-finger pinch controls. You can also use `adb shell input touchscreen tap X Y` and `adb shell input touchscreen swipe X1 Y1 X2 Y2`. ADB accepts the `stylus` input source for basic pen contact. For pressure and eraser tests, inject stylus and eraser MotionEvents in the emulator or use a tablet with an active pen.

`make android-tests` builds the gtest suites for the host CPU (`x86_64` or `arm64-v8a`), pushes each binary and its data files to `/data/local/tmp/vengi-tests` on the emulator, and runs them there. `GTEST_FILTER` is passed through to gtest. `ANDROID_TEST_TIMEOUT` is the per-suite limit in seconds (default 900). Results are written to `build/android-tests/android-test-results.txt`.

## Scene game projects

In a game repository with Vengi checked out under `vengi/`, use a Makefile like this.

```make
GAME := clover-green
ACTIVITY_TITLE := Clover Green
VENGI_DIR ?= vengi
-include config.mk
include $(VENGI_DIR)/contrib/scenegame.mk
```

The default target builds `build/clover-green.vengi` from `clover-green.lua`.
Set `SCENE_SCRIPT` for another generator, `SCENE_ARGS` for its arguments or
`MAP` for a source volume. Set `SCENE` on the command line to run or package
an existing scene. `VOXCONVERT`, `SCENEGAME` and `SCENEGAME_WEB` can point to
a converter, a native player and a prebuilt browser player directory.
Set `SCENE_LANDSCAPE := 1` for games that need a wide screen. The browser
player prompts touch users in portrait mode to rotate their device and
offers fullscreen with landscape orientation where supported.

| Target | Alias | Result |
| --- | --- | --- |
| scenegame-build | scene | Generate the scene |
| scenegame-run | run | Launch the native player with optional `ARGS` |
| scenegame-web-build | web-build | Package the browser player, loader and scene in `build/web/` |
| scenegame-web | web | Start the local HTTP and WebSocket gateway |
| scenegame-discord | discord | Package a Discord Activity in `build/discord/` |
| scenegame-test | test | Run `tests/run.lua` when present |
| scenegame-test-scene | test-scene | Run the scene built by the game's `test-assets` recipe when `tests/scene.lua` is present |
| scenegame-deploy | deploy | Upload the scene via SFTP |
| scenegame-deploy-web | deploy-web | Upload the complete browser site via SFTP |

Set `DEPLOY_HOST` and `DEPLOY_DIR` in an untracked `config.mk`. Use a separate,
existing directory for each browser game. The web upload replaces `index.html`
and player files there. Host the multiplayer gateway separately.

The WebAssembly and Discord players show scene download progress when the
uncompressed size is known. The loader animates during setup and when the
server omits the size. It also respects reduced motion preferences.

## Browser Scene Player

Build the Emscripten Scene Player and serve it locally with the required cross-origin isolation headers.

```sh
make emscripten-scenegame BUILDTYPE=Release
python3 contrib/installer/emscripten/server.py -d build/emscripten/scenegame --scene /absolute/path/to/scene.vengi
```

Open `http://localhost:8000/vengi-scenegame.html?scene=http://localhost:8000/scene.vengi` in your browser. The server makes the specified file available to the player. Alternatively, select a `.vengi` file in the browser or provide a relative or HTTP(S) scene URL with `?scene=...`. Cross-origin scene servers must permit CORS. A scene hosted remotely for an HTTPS player should also use HTTPS.

Without a `?scene=` URL or a packaged `data-scene` value, the player shows the local file picker immediately.
The local server also accepts `?scene=file:///absolute/path/to/scene.vengi` for the file specified via `--scene`.

For static HTTPS hosting, deploy `vengi-scenegame.html`, `vengi-scenegame.js`, `vengi-scenegame.wasm` and `coi-serviceworker.js` together from the same build. If the server does not supply cross-origin isolation headers, the player waits for the service worker to activate and reloads once. Open a scene in the same directory with `vengi-scenegame.html?scene=harbor.vengi`.

For multiplayer scenes, **Copy room link** in the host controls creates a guest
link such as `vengi-scenegame.html?scene=game.vengi&room=14000`.
The browser joins that room on load. The link keeps the scene and optional
`relay` parameter. Room codes range from 1 to 65535. Scenes opened with the
local file picker have no shareable URL.

## Test coverage

On Linux, use GCC with its matching `gcov` and install `gcovr`.
`make coverage` builds an instrumented copy, resets counters, runs CTest, and
writes line and branch coverage to `build/coverage/coverage.json` and
`build/coverage/out/index.html`. Set `COVERAGE_GCOV` if the matching tool has a
versioned name such as `gcov-14`.

To measure a single suite, select its build target and CTest name.

```bash
make coverage COVERAGE_TARGETS=tests-voxelformat CTEST_FLAGS="-R tests-voxelformat"
```

Use `GTEST_FILTER` to select or omit specific GoogleTest cases. For another
measurement with the same build, use `make coverage-reset`, run the chosen
tests from the coverage build, then use `make coverage-report`.

## Hints

If you encounter any problems, it's also a good start to check out the build pipelines of the project.
This is always the most up-to-date information about how-to-build-the-project that you will find. But
also please don't hesitate to ask for help on our [discord server](https://vengi-voxel.de/discord).

## Enforce bundled libs

You can enforce the use of the bundled libs by putting a `<LIB>_LOCAL=1` in your cmake cache.
Example: By putting `LUA54_LOCAL=1` into your cmake cache, you enforce the use of the bundled lua sources from `contrib/libs/lua54`.

## Build doxygen

Run `make doc` from the project root to execute doxygen. After that install the mcss theme as described here: [mcss.mosra.cz/documentation/](https://mcss.mosra.cz/documentation/doxygen).
