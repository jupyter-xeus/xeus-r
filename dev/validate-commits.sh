#!/usr/bin/env bash

# Validate a series of commits, for example every boundary of a stack
# of pull requests, by checking out each commit in the current
# worktree and running dev/validate.sh.

set -uo pipefail

usage() {
    cat <<USAGE
Usage: $0 [options] <commit>... [-- <validate.sh options>]

Checks out each commit in turn (detached HEAD), runs
./dev/validate.sh, and prints a summary. The original branch or
commit is restored afterwards, including after a failure or an
interrupt.

Commits may be given individually or as ranges (A..B, in topological
order). The working tree must have no tracked changes. Do not edit
the worktree while the script runs: changes to tracked files are
discarded between commits.

Files that validation modifies or creates are reported, since they
mean the commit is not up to date (for example documentation that was
not regenerated), and are removed before the next commit.

Options:
  --logs <dir>    Write one log per commit to <dir>
                  (default: a temporary directory)
  --fail-fast     Stop at the first failing commit
  -h, --help      Show this help

Arguments after -- are passed to the dev/validate.sh of each commit,
so they must be supported by every commit validated, for example:

  $0 HEAD~3 HEAD -- --native
  $0 origin/main..HEAD -- --native
USAGE
}

logs=""
fail_fast=false
specs=()
validate_args=()

while [[ $# -gt 0 ]]; do
    case "$1" in
        --logs)
            if [[ $# -lt 2 || "$2" == -* ]]; then
                echo "--logs requires a directory" >&2
                exit 1
            fi
            logs="$2"
            shift
            ;;
        --fail-fast) fail_fast=true ;;
        -h|--help)
            usage
            exit 0
            ;;
        --)
            shift
            validate_args=("$@")
            break
            ;;
        -*)
            echo "Unknown option: $1" >&2
            usage >&2
            exit 1
            ;;
        *) specs+=("$1") ;;
    esac
    shift
done

if [[ ${#specs[@]} -eq 0 ]]; then
    usage >&2
    exit 1
fi

# Resolve the log directory relative to the caller's directory.
if [[ -n "$logs" ]]; then
    mkdir -p "$logs" || exit 1
    logs=$(cd "$logs" && pwd)
fi

cd "$(dirname "${BASH_SOURCE[0]}")/.."

if [[ -n "$(git status --porcelain --untracked-files=no)" ]]; then
    echo "The working tree has uncommitted changes. Commit or stash them first." >&2
    exit 1
fi

commits=()

add_commit() {
    local sha="$1" existing

    for existing in ${commits[@]+"${commits[@]}"}; do
        [[ "$existing" == "$sha" ]] && return
    done

    commits+=("$sha")
}

for spec in "${specs[@]}"; do
    if [[ "$spec" == *...* ]]; then
        echo "Symmetric ranges are not supported: $spec" >&2
        exit 1
    elif [[ "$spec" == *..* ]]; then
        range=$(git rev-list --reverse --topo-order "$spec") || {
            echo "Invalid range: $spec" >&2
            exit 1
        }

        if [[ -z "$range" ]]; then
            echo "Warning: empty range: $spec" >&2
        fi

        for sha in $range; do
            add_commit "$sha"
        done
    else
        sha=$(git rev-parse --verify --quiet "$spec^{commit}") || {
            echo "Unknown commit: $spec" >&2
            exit 1
        }
        add_commit "$sha"
    fi
done

if [[ ${#commits[@]} -eq 0 ]]; then
    echo "No commits to validate." >&2
    exit 1
fi

if [[ -z "$logs" ]]; then
    logs=$(mktemp -d)
fi

# Untracked files present before the run are left alone.
untracked_before=$(git ls-files --others --exclude-standard)

new_untracked() {
    comm -13 <(printf '%s\n' "$untracked_before" | sort) \
        <(git ls-files --others --exclude-standard | sort) | sed '/^$/d'
}

# Discards changes to tracked files and removes untracked files created
# since the start of the run.
clean_worktree() {
    local file

    git checkout --quiet -- . || return 1

    while IFS= read -r file; do
        rm -f -- "$file"
    done < <(new_untracked)
}

if ref=$(git symbolic-ref --quiet HEAD); then
    original="${ref#refs/heads/}"
else
    original=$(git rev-parse HEAD)
fi

restore() {
    if ! clean_worktree || ! git checkout --quiet "$original"; then
        echo "Unable to restore $original. The worktree is at $(git rev-parse --short HEAD)." >&2
        exit 1
    fi
}

results=()
failed=0

summary() {
    printf '\nSummary (logs in %s):\n' "$logs"
    printf '%s\n' ${results[@]+"${results[@]}"}
}

trap 'restore; summary' EXIT
trap 'exit 130' INT TERM

for sha in "${commits[@]}"; do
    short=$(git rev-parse --short "$sha")
    subject=$(git log -1 --format=%s "$sha")
    log="$logs/$short.log"

    printf '\n=== %s %s\n' "$short" "$subject"

    if ! git checkout --quiet --detach "$sha"; then
        results+=("❌ $short $subject (checkout failed)")
        exit 1
    fi

    status=0
    # The ${a[@]+...} form keeps empty arrays valid with set -u in bash 3.2.
    ./dev/validate.sh ${validate_args[@]+"${validate_args[@]}"} 2>&1 |
        tee "$log" || status=$?

    # Validation may regenerate documentation or reformat sources.
    # Report such changes, which mean the commit is not up to date,
    # and discard them before checking out the next commit.
    note=""
    modified=$(git status --porcelain --untracked-files=no)
    created=$(new_untracked)

    if [[ -n "$modified" || -n "$created" ]]; then
        note=" (files changed by validation: see $log)"
        {
            echo
            echo "Files changed by validation:"
            [[ -n "$modified" ]] && echo "$modified"
            [[ -n "$created" ]] && echo "$created" | sed 's/^/?? /'
        } >> "$log"
        clean_worktree || exit 1
    fi

    if [[ "$status" -eq 0 ]]; then
        results+=("✅ $short $subject$note")
    else
        results+=("❌ $short $subject$note")
        failed=$((failed + 1))

        if "$fail_fast"; then
            break
        fi
    fi
done

[[ "$failed" -eq 0 ]]
