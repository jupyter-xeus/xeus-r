#!/usr/bin/env bash

source "$(dirname "${BASH_SOURCE[0]}")/common.sh"

platform=$(select_platform "$@")
if [[ "${1:-}" == "--platform" ]]; then
    shift 2
fi

cpp_tests() {
    local build_dir="$1"
    shift
    step "Running C++ tests" "C++ tests passed" \
        ctest --test-dir "$build_dir" --output-on-failure --no-tests=error "$@"
    grep -E 'tests passed' "$log"
}

if [[ "$platform" == "wasm" ]]; then
    cpp_tests "${XEUS_R_WASM_BUILD_DIR:-build-wasm}" "$@"
    exit
fi

# Arguments are passed to pytest.
kernel_tests() {
    python -u -m pytest test/ \
        -q \
        --tb=short \
        -o faulthandler_timeout=30 \
        "$@" 2>&1 |
        perl -e '
            $| = 1;
            $count = 0;

            while (read(STDIN, $c, 1)) {
                print $c;

                if ($c =~ /[.FsExX]/) {
                    print "\n" if ++$count % 20 == 0;
                } else {
                    $count = 0;
                }
            }
        '
}

cpp_tests build

step_stream "Running kernel tests" "Kernel tests passed" kernel_tests "$@"
