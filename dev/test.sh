#!/usr/bin/env bash

# Usage: dev/test.sh [--platform native|wasm] [--cpp|--kernel|--hera] [args]
#
# Native runs the C++, kernel and hera tests, or one of them. Arguments
# after --cpp go to CTest, after --kernel to pytest. WebAssembly has only
# C++ tests, and its arguments go to CTest.

source "$(dirname "${BASH_SOURCE[0]}")/common.sh"

platform=$(select_platform "$@")
if [[ "${1:-}" == "--platform" ]]; then
    shift 2
fi

suite=all
case "${1:-}" in
    --cpp) suite=cpp; shift ;;
    --kernel) suite=kernel; shift ;;
    --hera) suite=hera; shift ;;
esac

cpp_tests() {
    local build_dir="$1"
    shift
    step "Running C++ tests" "C++ tests passed" \
        ctest --test-dir "$build_dir" --output-on-failure --no-tests=error "$@"
    grep -E 'tests passed' "$log"
}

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

hera_tests() {
    (
        unset R_HOME
        Rscript --vanilla -e 'testthat::test_local("hera", stop_on_failure = TRUE)'
    )
}

if [[ "$platform" == "wasm" ]]; then
    if [[ "$suite" != all && "$suite" != cpp ]]; then
        echo "WebAssembly has only C++ tests" >&2
        exit 2
    fi
    cpp_tests "${XEUS_R_WASM_BUILD_DIR:-build-wasm}" "$@"
    exit
fi

case "$suite" in
    cpp)
        cpp_tests build "$@"
        ;;
    kernel)
        step_stream "Running kernel tests" "Kernel tests passed" kernel_tests "$@"
        ;;
    hera)
        if [[ $# -gt 0 ]]; then
            echo "The hera tests take no arguments" >&2
            exit 2
        fi
        step_stream "Running hera tests" "Hera tests passed" hera_tests
        ;;
    all)
        if [[ $# -gt 0 ]]; then
            echo "To pass arguments, run one kind of test: pixi run test-cpp, test-kernel or test-hera" >&2
            exit 2
        fi
        cpp_tests build
        step_stream "Running kernel tests" "Kernel tests passed" kernel_tests
        step_stream "Running hera tests" "Hera tests passed" hera_tests
        ;;
esac
