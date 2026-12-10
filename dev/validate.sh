#!/usr/bin/env bash

set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."

usage() {
    cat <<USAGE
Usage: $0 [options]

Build modes:
  --incremental   Reuse existing build configuration (default)
  --fresh         Reconfigure from scratch

Targets:
  --hera          Validate Hera R package only
  --native        Validate native build only (kernel tests run with
                  the native R REPL and the transitional legacy path)
  --wasm          Validate WebAssembly build only
  --all           Validate all targets (default)

Output:
  --clipboard     Copy validation output to the clipboard (macOS)
  -h, --help      Show this help
USAGE
}

fresh=false
target=all
clipboard=false

while [[ $# -gt 0 ]]; do
    case "$1" in
        --fresh)       fresh=true ;;
        --incremental) fresh=false ;;
        --hera)        target=hera ;;
        --native)      target=native ;;
        --wasm)        target=wasm ;;
        --all)         target=all ;;
        --clipboard)   clipboard=true ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            usage >&2
            exit 1
            ;;
    esac
    shift
done

validate_hera() {
    Rscript --vanilla -e 'testthat::test_local("hera")'
}

validate_native() {
    if "$fresh"; then
        : "${CONDA_PREFIX:?Activate the native development environment first}"

        ./dev/build.sh --fresh -G Ninja \
            -DCMAKE_BUILD_TYPE=Release \
            -DCMAKE_PREFIX_PATH="$CONDA_PREFIX" \
            -DCMAKE_INSTALL_PREFIX="$CONDA_PREFIX" \
            -DCMAKE_INSTALL_LIBDIR=lib \
            -DBUILD_TESTING=ON || return $?
    else
        ./dev/build.sh || return $?
    fi

    ./dev/test.sh --all-repls
}

validate_wasm() {
    if "$fresh"; then
        micromamba run -n xeus-r-wasm-build \
            bash dev/build.sh --platform wasm --fresh || return $?
    else
        micromamba run -n xeus-r-wasm-build \
            bash dev/build.sh --platform wasm || return $?
    fi

    micromamba run -n xeus-r-wasm-build \
        bash dev/test.sh --platform wasm
}

section() {
    local title="$1"
    shift

    local start=$SECONDS

    printf '\n┌─ %s\n' "$title"

    (
        set -e
        "$@"
    ) 2>&1 | while IFS= read -r line || [[ -n "$line" ]]; do
        printf '│  %s\n' "$line"
    done || return $?

    printf '└─ ✅ %s passed (%ss)\n' \
        "$title" "$((SECONDS - start))"
}

validate() {
    local start=$SECONDS
    local mode=incremental

    if "$fresh"; then
        mode=fresh
    fi

    printf 'xeus-r validation (%s)\n' "$mode"

    if [[ "$target" == all || "$target" == hera ]]; then
        section "Hera validation" validate_hera || return $?
    fi

    if [[ "$target" == all || "$target" == native ]]; then
        section "Native validation" validate_native || return $?
    fi

    if [[ "$target" == all || "$target" == wasm ]]; then
        section "WebAssembly validation" validate_wasm || return $?
    fi

    printf '\n✅ All selected validations passed (%ss)\n' \
        "$((SECONDS - start))"
}

if "$clipboard"; then
    if ! command -v pbcopy >/dev/null 2>&1; then
        echo "Clipboard capture requires pbcopy" >&2
        exit 1
    fi

    log=$(mktemp)
    trap 'rm -f "$log"' EXIT

    set +e
    (
        set -e
        validate
    ) 2>&1 | tee "$log"
    rc=$?
    set -e

    pbcopy < "$log"
    exit "$rc"
else
    validate
fi
