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

document_hera() {
    local arg

    for arg in "$@"; do
        if [[ "$arg" == "--fresh" ]]; then
            step "Generating hera documentation" "Hera documentation ready" \
                ./dev/document.sh --fresh
            return $?
        fi
    done

    step "Checking hera documentation" "Hera documentation ready" \
        ./dev/document.sh
}

format_r() {
    step "Formatting R code" "R code formatting ready" \
        ./dev/format.sh
}
