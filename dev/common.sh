#!/usr/bin/env bash

set -euo pipefail

log=$(mktemp)
trap 'rm -f "$log"' EXIT

section() {
    if [[ -t 1 && -z "${NO_COLOR:-}" ]]; then
        printf '\n\033[1;36m── %s ────────────────────\033[0m\n' "$1"
    else
        printf '\n── %s ────────────────────\n' "$1"
    fi
}

select_platform() {
    if [[ "${1:-}" != "--platform" ]]; then
        printf '%s\n' native
        return
    fi

    case "${2:-}" in
        native|wasm) printf '%s\n' "$2" ;;
        *) echo "Expected --platform native or --platform wasm" >&2; return 2 ;;
    esac
}

step() {
    local pending="$1"
    local completed="$2"
    shift 2

    if [[ -t 1 ]]; then
        printf '⏳ %s...' "$pending"
    fi

    local status=0
    "$@" >"$log" 2>&1 || status=$?

    if [[ -t 1 ]]; then
        printf '\r\033[K'
    fi

    if [[ "$status" -eq 0 ]]; then
        printf '✅ %s\n' "$completed"

        if grep -qiE 'warning:|error:|CMake Warning|warnings summary' "$log"; then
            cat "$log"
        fi
    else
        printf '❌ %s failed\n' "$pending"
        cat "$log"
        return "$status"
    fi
}

step_stream() {
    local pending="$1"
    local completed="$2"
    shift 2

    section "⏳ $pending"

    local status=0
    "$@" 2>&1 | tee "$log" |
        python -u -c '
import sys

# The formatter emits a Unicode prefix regardless of the caller encoding.
sys.stdout.reconfigure(encoding="utf-8")

start = True

while char := sys.stdin.read(1):
    if start:
        sys.stdout.write("│ ")
        start = False

    sys.stdout.write(char)

    if char == "\n":
        start = True
' || status=$?

    if [[ "$status" -eq 0 ]]; then
        printf '✅ %s\n' "$completed"
    else
        printf '❌ %s failed\n' "$pending"
        return "$status"
    fi
}

format_r() {
    step "Formatting R code" "R code formatting ready" \
        ./dev/format.sh
}

# What `pixi run build` installed, in the environment it installed to: the
# fingerprint of the kernel, then that of the kernel and its C++ tests.
build_record() {
    printf '%s\n' "$CONDA_PREFIX/share/xeus-r/dev-build"
}

# Hashes the content of the files that the native kernel is built from, those
# not committed included, and the versions of the packages it is built with.
# Paths given as arguments are added. Fails outside a Git checkout.
build_fingerprint() {
    local files hashes packages

    files=$(
        git ls-files --cached --others --exclude-standard -- \
            CMakeLists.txt xeus-rConfig.cmake.in cmake include share src "$@" |
            LC_ALL=C sort -u |
            while IFS= read -r file; do
                # Deleted files are still in the index.
                if [[ -f "$file" ]]; then printf '%s\n' "$file"; fi
            done
    ) || return
    hashes=$(git hash-object --stdin-paths <<<"$files") || return
    packages=$(
        ls "$CONDA_PREFIX/conda-meta" |
            grep -E '^(r-base|r-cpp11|xeus|xeus-zmq|nlohmann_json)-[0-9]'
    ) || return

    printf '%s\n' "$files" "$hashes" "$packages" | git hash-object --stdin
}

# The command that builds the kernel in the current environment.
build_command() {
    local environment="${PIXI_ENVIRONMENT_NAME:-default}"
    if [[ "$environment" == default ]]; then
        printf 'pixi run build\n'
    else
        printf 'pixi run -e %s build\n' "$environment"
    fi
}

build_fingerprints() {
    build_fingerprint && build_fingerprint test/cpp
}

# Stops when the installed kernel, or with --cpp the C++ tests, were built
# from other sources, as after switching branches. It says what to do rather
# than building: XEUS_R_SKIP_BUILD_CHECK=1 uses what is there.
check_build() {
    local what="installed kernel was" line=1 current recorded
    if [[ "${1:-}" == "--cpp" ]]; then
        what="C++ tests were"
        line=2
    fi

    if [[ -n "${XEUS_R_SKIP_BUILD_CHECK:-}" ]]; then
        return
    fi

    if [[ ! -f "$(build_record)" ]]; then
        echo "⚠️  Can't tell what the $what built from: $(build_command) records it." >&2
        return
    fi

    recorded=$(sed -n "${line}p" "$(build_record)")
    current=$(build_fingerprints | sed -n "${line}p")

    if [[ "$current" != "$recorded" ]]; then
        cat >&2 <<EOF
❌ The $what not built from the current sources, or with the current packages.
   Build again:         $(build_command)
   Or use it as it is:  XEUS_R_SKIP_BUILD_CHECK=1
EOF
        return 1
    fi
}

# Stops when a build directory was configured with a compiler from outside the
# environment, as before the project used Pixi. Not on Windows, whose
# compiler is Visual Studio's.
check_build_dir() {
    local cache="$1/CMakeCache.txt" compiler directory prefix
    shift

    if [[ -n "${XEUS_R_SKIP_BUILD_CHECK:-}" || ! -f "$cache" || "${OS:-}" == "Windows_NT" ]]; then
        return
    fi

    local arg
    for arg in "$@"; do
        if [[ "$arg" == "--fresh" ]]; then return; fi
    done

    compiler=$(sed -n 's/^CMAKE_CXX_COMPILER:[A-Z]*=//p' "$cache")
    if [[ "$compiler" != /* ]]; then
        return
    fi

    directory=$(cd "$(dirname "$compiler")" 2>/dev/null && pwd -P) || directory=
    prefix=$(cd "$CONDA_PREFIX" && pwd -P)

    if [[ "$directory" != "$prefix"/* ]]; then
        cat >&2 <<EOF
❌ $(dirname "$cache")/ was configured with a compiler from outside this environment:
   $compiler
   Configure it again:  $(build_command) --fresh
   Or use it as it is:  XEUS_R_SKIP_BUILD_CHECK=1
EOF
        return 1
    fi
}
