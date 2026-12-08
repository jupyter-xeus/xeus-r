#!/usr/bin/env bash

source "$(dirname "${BASH_SOURCE[0]}")/common.sh"

format_hera
document_hera "$@"

cmake -B build/ "$@"

step "Building xeus-r" "Built xeus-r" \
    cmake --build build/ --parallel 8

step "Installing xeus-r" "Installed xeus-r" \
    cmake --install build/
