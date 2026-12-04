#!/usr/bin/env bash

source "$(dirname "${BASH_SOURCE[0]}")/common.sh"

step "Running C++ tests" "C++ tests passed" \
    ctest --test-dir build/ --output-on-failure --no-tests=error
grep -E 'tests passed' "$log"

step "Running kernel tests" "Kernel tests passed" \
    pytest test/ -q "$@"

tail -n 1 "$log"
