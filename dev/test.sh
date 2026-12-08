#!/usr/bin/env bash

source "$(dirname "${BASH_SOURCE[0]}")/common.sh"

step "Running C++ tests" "C++ tests passed" \
    ctest --test-dir build/ --output-on-failure --no-tests=error

grep -E 'tests passed' "$log"

step_stream "Running kernel tests" "Kernel tests passed" \
    python -u -m pytest test/ -v \
        -o faulthandler_timeout=30 "$@"
