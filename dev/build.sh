#!/usr/bin/env bash

source "$(dirname "${BASH_SOURCE[0]}")/common.sh"

platform=$(select_platform "$@")
if [[ "${1:-}" == "--platform" ]]; then
    shift 2
fi

configure_wasm() {
    if [[ -z "${XEUS_R_WASM_HOST_PREFIX:-}" ]]; then
        echo "Run the WebAssembly build through Pixi: pixi run build-wasm" >&2
        return 1
    fi

    export BUILD_PREFIX="$CONDA_PREFIX"
    export PREFIX="$XEUS_R_WASM_HOST_PREFIX"

    if [[ ! -f "$PREFIX/lib/R/etc/Makeconf" ]]; then
        echo "WASM host environment not found: $PREFIX" >&2
        return 1
    fi

    export CFLAGS=""
    export CXXFLAGS=""
    export LDFLAGS=""

    export CMAKE_PREFIX_PATH="$PREFIX"
    export CMAKE_SYSTEM_PREFIX_PATH="$PREFIX"

    unset R_HOME

    emcmake cmake -B "$build_dir" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_PREFIX_PATH="$PREFIX" \
        -DCMAKE_INSTALL_PREFIX="$PREFIX" \
        -DCMAKE_FIND_ROOT_PATH="$PREFIX" \
        -DXEUS_R_EMSCRIPTEN_WASM_BUILD=ON \
        -DBUILD_TESTING=ON \
        "$@"
}

format_r

if [[ "$platform" == "wasm" ]]; then
    build_dir="${XEUS_R_WASM_BUILD_DIR:-build-wasm}"
    configure_wasm "$@"
else
    build_dir="${XEUS_R_BUILD_DIR:-build}"
    check_build_dir "$build_dir" "$@"
    # Before building: a file changed meanwhile may not be in the build. Empty
    # outside a Git checkout, where nothing is recorded.
    fingerprints=$(build_fingerprints 2>/dev/null) || fingerprints=
    cmake -B "$build_dir" "$@"
fi

step "Building xeus-r" "Built xeus-r" \
    cmake --build "$build_dir" --parallel 8

if [[ "$platform" == "native" ]]; then
    rm -f "$(build_record)"
fi

step "Installing xeus-r" "Installed xeus-r" \
    cmake --install "$build_dir"

if [[ "$platform" == "wasm" ]]; then
    python dev/record-specs.py "$XEUS_R_WASM_HOST_PREFIX"
fi

if [[ "$platform" == "native" && -n "$fingerprints" ]]; then
    mkdir -p "$(dirname "$(build_record)")"
    printf '%s\n' "$fingerprints" >"$(build_record)"
fi
