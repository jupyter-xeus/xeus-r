#!/usr/bin/env bash

source "$(dirname "${BASH_SOURCE[0]}")/common.sh"

step "Running WASM C++ tests" "WASM C++ tests passed" \
    ctest --test-dir build-wasm/ --output-on-failure --no-tests=error "$@"

grep -E 'tests passed' "$log"
