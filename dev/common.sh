#!/usr/bin/env bash

set -euo pipefail

log=$(mktemp)
trap 'rm -f "$log"' EXIT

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

    printf '⏳ %s\n' "$pending"

    local status=0
    "$@" 2>&1 | tee "$log" || status=$?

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

format_hera() {
    step "Formatting hera" "Hera formatting ready" \
        ./dev/format.sh
}
