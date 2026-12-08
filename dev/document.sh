#!/usr/bin/env bash

set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."

unset R_HOME

exec Rscript --vanilla dev/document.R "$@"
