#!/usr/bin/env bash

source "$(dirname "${BASH_SOURCE[0]}")/common.sh"

# Kernel execution modes:
#   --native-repl  native R REPL (default on Linux and macOS)
#   --legacy-repl  transitional legacy execution (XEUS_R_NATIVE_REPL=0,
#                  and the default where the native R REPL is unavailable)
#   --stepping-repl  native R REPL driven one line at a time
#                  (XEUS_R_REPL_STEPPING=1), the driver WebAssembly needs
#   --all-repls    native, stepping and legacy, in that order
# Remaining arguments are passed to pytest.
case "$(uname -s)" in
    Linux|Darwin) repls=(native) ;;
    *)            repls=(legacy) ;;
esac

while [[ $# -gt 0 ]]; do
    case "$1" in
        --legacy-repl) repls=(legacy) ;;
        --native-repl) repls=(native) ;;
        --stepping-repl) repls=(stepping) ;;
        --all-repls)   repls=(native stepping legacy) ;;
        *) break ;;
    esac
    shift
done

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

step "Running C++ tests" "C++ tests passed" \
    ctest --test-dir build/ --output-on-failure --no-tests=error

grep -E 'tests passed' "$log"

legacy_kernel_tests() (
    export XEUS_R_NATIVE_REPL=0
    kernel_tests "$@"
)

native_kernel_tests() (
    unset XEUS_R_NATIVE_REPL XEUS_R_REPL_STEPPING
    kernel_tests "$@"
)

stepping_kernel_tests() (
    unset XEUS_R_NATIVE_REPL
    export XEUS_R_REPL_STEPPING=1
    kernel_tests "$@"
)

for repl in "${repls[@]}"; do
    case "$repl" in
        legacy)
            step_stream "Running legacy kernel tests" \
                "Legacy kernel tests passed" \
                legacy_kernel_tests "$@"
            ;;
        native|stepping)
            # The native R mainloop is only available on Unix-like
            # native builds.
            case "$(uname -s)" in
                Linux|Darwin) ;;
                *)
                    echo "Skipping native REPL kernel tests: not supported on $(uname -s)"
                    continue
                    ;;
            esac

            if [[ "$repl" == stepping ]]; then
                step_stream "Running stepping kernel tests" \
                    "Stepping kernel tests passed" \
                    stepping_kernel_tests "$@"
            else
                step_stream "Running kernel tests" "Kernel tests passed" \
                    native_kernel_tests "$@"
            fi
            ;;
    esac
done
