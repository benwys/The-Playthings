# Building The Playthings

## Linux plugin

On Ubuntu 24.04, run these commands from the repository root.

```sh
sudo apt-get update
sudo apt-get install build-essential cmake ninja-build git curl bzip2 libxml-libxml-perl libxml-libxslt-perl
tools/build-release.sh
```

The script downloads DFHack 53.17-r1, its matching SDK and XML definitions, and fmt 12.2.0. It builds the plugin, runs the test suite, and writes `fpp.plug.so` and `SHA256SUMS` to `build-release/package/`. Follow the [installation instructions](../README.md#installation) with your local plugin.

The distributed binary targets Linux x86-64 with glibc 2.38 or newer and a C++ runtime providing `GLIBCXX_3.4.32`. If your distribution has an older runtime, try building locally.

## Offline tests

The renderer and its tests only need a C++20 compiler and CMake 3.21 or newer. The test data includes filtered scenes, rendered frames and expected depth maps.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
```

To run the optional font test, set `CLASSIC_SOURCE` to the Classic game directory before configuring a new build, or pass `-DFPP_FONT=/path/to/data/art/curses_640x300.bmp` to CMake. The game and its font are not included.
