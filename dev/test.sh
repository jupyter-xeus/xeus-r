#!/usr/bin/env bash

source "$(dirname "${BASH_SOURCE[0]}")/common.sh"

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

step "Running C++ tests" "C++ tests passed" \
    ctest --test-dir build/ --output-on-failure --no-tests=error

grep -E 'tests passed' "$log"

step_stream "Running kernel tests" "Kernel tests passed" kernel_tests "$@"
