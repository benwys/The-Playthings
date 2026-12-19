#!/usr/bin/env bash
# Build the Linux plugin against the matching DFHack binary, SDK and XML definitions.
# Only the SDK and DFHack are needed here. Classic and player saves stay separate.
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(realpath -m "${1:-build-release}")
deps="$build/deps"
mkdir -p "$deps/headers/df" "$deps/classic" "$build/package"

if [[ ! -d "$deps/sdk" ]]; then
    git clone --quiet --depth 1 --branch 53.17-r1 https://github.com/DFHack/dfhack.git "$deps/sdk"
fi
test "$(git -C "$deps/sdk" rev-parse HEAD)" = 3bc63a220af608e1cf20b123dc45bc0a22e296ab
git -C "$deps/sdk" submodule update --init --depth 1 library/xml
(
    cd "$deps"
    perl sdk/library/xml/codegen.pl sdk/library/xml headers/df
    if [[ ! -s dfhack.tar.bz2 ]]; then
        curl -fL --retry 3 -o dfhack.tar.bz2.tmp \
            https://github.com/DFHack/dfhack/releases/download/53.17-r1/dfhack-53.17-r1-Linux-64bit.tar.bz2
        mv dfhack.tar.bz2.tmp dfhack.tar.bz2
    fi
    echo '50e74019fdb121c9faa17d722589cb400e32fc9eb5b62973bedbf947b8ea95a9  dfhack.tar.bz2' | sha256sum -c
    tar -xjf dfhack.tar.bz2 -C classic ./hack/libdfhack.so ./hack/liblua53.so ./hack/libprotobuf-lite.so
)

# Use the same fmt release as DFHack, linked statically for distribution.
if [[ ! -d "$deps/fmt" ]]; then
    git clone --quiet --depth 1 --branch 12.2.0 https://github.com/fmtlib/fmt.git "$deps/fmt"
fi
test "$(git -C "$deps/fmt" rev-parse HEAD)" = 1be298e1bd68957e4cd352e1f676f00e07dcfb57
cmake -S "$deps/fmt" -B "$deps/fmt-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$deps/prefix" -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
    -DBUILD_SHARED_LIBS=OFF -DFMT_TEST=OFF -DFMT_DOC=OFF
cmake --build "$deps/fmt-build" --target install --parallel 2

cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$deps/prefix" -DDFHACK_ROOT="$deps" -DFPP_DFHACK=ON
cmake --build "$build" --parallel 4
ctest --test-dir "$build" --output-on-failure --parallel 4
cmake --install "$build" --prefix "$build/stage" --strip
install -m 755 "$build/stage/hack/plugins/fpp.plug.so" "$build/package/"
cd "$build/package"
if readelf -d fpp.plug.so | grep -q 'Shared library: \[libfmt'; then
    echo "Expected a static fmt build" >&2
    exit 1
fi
sha256sum fpp.plug.so > SHA256SUMS
