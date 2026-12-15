# Dependencies

* cmake
* ninja-build or make
* compiler (see [compilation](Compilation.md) docs)

## Libraries

* development headers/libs for
  * lua >= 5.4
  * sdl3
  * gtest (and gmock)
  * freetype2 (optional)
  * libjpeg (optional but recommended)
  * libpng (optional)
  * libbrotli (optional; decoder and encoder are bundled)

Some of these dependencies might not be available as packages in your toolchain - most
of them are also bundled with the application. But local installed headers always have
the higher priority. Usually you don't have to install anything of these.

## OpenUSD

To enable USD and USDZ mesh import and export, install an OpenUSD C++ SDK and build with
`-DUSE_OPENUSD=ON`. Point `CMAKE_PREFIX_PATH` at the SDK prefix if CMake cannot find its
`pxrConfig.cmake`. With the top-level Makefile, pass both settings in `CMAKE_OPTIONS`.

## Debian

```bash
apt-get install binutils-dev libunwind-dev lua5.4 liblua5.4-dev libfreetype-dev libsdl3-dev wayland-protocols pkg-config libjpeg-dev libpng-dev libbrotli-dev
```

## RockyLinux

```bash
dnf install epel-release
dnf config-manager --set-enabled crb
dnf install SDL3-devel freetype-devel libjpeg-devel binutils-devel make cmake gcc g++ libasan libubsan ninja-build libcurl-devel
```

To also build the rpm files:

```bash
dnf install rpm-devel
mkdir -p ~/rpmbuild/{BUILD,RPMS,SOURCES,SPECS,SRPMS}
rpmbuild -ba build/vengi.spec
```

## Arch

```bash
pacman -Sy git make cmake ninja sdl3 clang
```

## Brew

```bash
brew install sdl3 jpeg-turbo freetype cmake ninja pkg-config
```

## Windows

```bash
vcpkg install pkg-config sdl3 libjpeg-turbo lua glslang gtest freetype
```
