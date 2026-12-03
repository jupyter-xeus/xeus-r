#!/usr/bin/env bash

source "$(dirname "${BASH_SOURCE[0]}")/common.sh"

step "Running tests" "Tests completed" \
    pytest test/ -q "$@"

tail -n 1 "$log"
