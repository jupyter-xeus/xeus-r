#!/usr/bin/env bash

source "$(dirname "${BASH_SOURCE[0]}")/common.sh"

format_hera
document_hera "$@"

if [[ -z "${XEUS_R_WASM_HOST_PREFIX:-}" && "${CONDA_DEFAULT_ENV:-}" != "xeus-r-wasm-build" ]]; then
    echo "Activate xeus-r-wasm-build first"
    exit 1
fi

export BUILD_PREFIX="$CONDA_PREFIX"
export PREFIX="${XEUS_R_WASM_HOST_PREFIX:-${MAMBA_ROOT_PREFIX}/envs/xeus-r-wasm-host}"
build_dir="${XEUS_R_WASM_BUILD_DIR:-build-wasm}"

if [[ ! -f "$PREFIX/lib/R/etc/Makeconf" ]]; then
    echo "WASM host environment not found: $PREFIX"
    exit 1
fi

export CFLAGS=""
export CXXFLAGS=""
export LDFLAGS=""

export CMAKE_PREFIX_PATH="$PREFIX"
export CMAKE_SYSTEM_PREFIX_PATH="$PREFIX"

unset R_HOME

# Prepare hera using the target R configuration.
(
    makeconf="$BUILD_PREFIX/lib/R/etc/Makeconf"
    backup=$(mktemp)

    cp "$makeconf" "$backup"
    trap 'cp "$backup" "$makeconf"; rm -f "$backup"' EXIT

    {
        echo "R_HOME=${PREFIX}/lib/R"
        cat "$PREFIX/lib/R/etc/Makeconf"
    } > "$makeconf"

    step "Building hera for WASM" "Built hera for WASM" \
        "$BUILD_PREFIX/bin/R" CMD INSTALL ./hera \
        --no-byte-compile \
        --no-test-load \
        --library="$BUILD_PREFIX/lib/R/library/"

    rm -rf "$PREFIX/lib/R/library/hera"

    cp -r "$BUILD_PREFIX/lib/R/library/hera" \
        "$PREFIX/lib/R/library/hera"
)

emcmake cmake -B "$build_dir" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$PREFIX" \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DCMAKE_FIND_ROOT_PATH="$PREFIX" \
    -DXEUS_R_EMSCRIPTEN_WASM_BUILD=ON \
    -DBUILD_TESTING=ON \
    "$@"

step "Building xeus-r for WASM" "Built xeus-r for WASM" \
    cmake --build "$build_dir" --parallel 8

step "Installing xeus-r for WASM" "Installed xeus-r for WASM" \
    cmake --install "$build_dir"
