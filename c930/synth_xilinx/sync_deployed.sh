#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Gridworkz
# -----------------------------------------------------------------------------
# sync_deployed.sh -- bring the MAC/automation scripts of c930/synth_xilinx in
# the grx930-build worktree up to this checkout's committed state, or report how
# they differ. The rest of that directory is deliberately out of scope.
#
# grx930-build is a *linked worktree* of this repository (its .git is a file
# pointing at .git/worktrees/grx930-build), not a copy, so the honest mechanism
# is git rather than cp: a path-scoped checkout cannot deliver a file that is
# not committed, and git's own diff answers "what differs here" with no
# hand-maintained file list to go stale.
#
# The worktree normally sits on another branch (l2-bram) that trails this one.
# Syncing stages the checkout'd files inside that worktree, so they show up in
# its `git status`; nothing is committed there. To make it durable, cherry-pick
# the relevant commits onto that branch or fast-forward it.
#
# Usage: sync_deployed.sh [--check] [worktree]
#   --check   report drift and exit 1 if any, changing nothing
#   default   checkout the path from this checkout's HEAD into the worktree
# Env: SYNC_REF overrides the source ref (default: this checkout's HEAD).
# Exits 0 when the two agree, 1 otherwise.
# -----------------------------------------------------------------------------
set -u

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo=$(git -C "$here" rev-parse --show-toplevel 2>/dev/null) || {
    echo "ERROR: $here is not inside a git checkout" >&2; exit 1; }
ref=${SYNC_REF:-$(git -C "$here" rev-parse HEAD)}

# Pathspecs, never filenames: a new *mac*.sh or *retry* script is picked up on
# its own, whereas an enumerated list is the stale-list problem in miniature.
# The whole directory is deliberately out of scope -- the worktree trails this
# branch, so syncing all of c930/synth_xilinx would move the Makefile, the Tcl
# flows and the README as well, which is not what keeping the MAC scripts
# current means. Extend these patterns rather than naming files.
pathspecs=(
    ':(glob)c930/synth_xilinx/*mac*.sh'
    ':(glob)c930/synth_xilinx/*retry*'
    ':(glob)c930/synth_xilinx/*.cmd'
)

check_only=0
deployed=$(cd "$repo/.." && pwd)/grx930-build
for arg in "$@"; do
    case $arg in
        --check|-n) check_only=1 ;;
        -h|--help)
            cat <<'USAGE'
Usage: sync_deployed.sh [--check] [worktree]
  --check   report drift and exit 1 if any, changing nothing
  default   checkout the MAC/automation scripts from this checkout's HEAD
            into the worktree: c930/synth_xilinx/*mac*.sh, *retry*, *.cmd
USAGE
            exit 0 ;;
        -*) echo "unknown option: $arg" >&2; exit 2 ;;
        *) deployed=$arg ;;
    esac
done

if [ ! -d "$deployed" ]; then
    echo "ERROR: worktree not found: $deployed" >&2
    exit 1
fi

# A linked worktree records its git dir as a path, and the recorded form is
# whichever the machine that created it used. WSL's git cannot read "C:/..."
# (it resolves it under the work tree and fails), so take the git dir from the
# .git file and translate a drive letter to /mnt/<drive> when the literal path
# is not reachable here. Plain clones keep a .git directory and need none of it.
wt_git_dir=
if [ -f "$deployed/.git" ]; then
    wt_git_dir=$(sed -n 's/^gitdir: //p' "$deployed/.git" | head -1)
    if [ -n "$wt_git_dir" ] && [ ! -d "$wt_git_dir" ]; then
        case $wt_git_dir in
            [A-Za-z]:/*)
                drive=$(printf '%s' "${wt_git_dir%%:*}" | tr 'A-Z' 'a-z')
                alt="/mnt/$drive/${wt_git_dir#*:/}"
                if [ -d "$alt" ]; then wt_git_dir=$alt; else wt_git_dir=; fi
                ;;
            *) wt_git_dir= ;;
        esac
    fi
fi

git_wt() {
    if [ -n "$wt_git_dir" ]; then
        GIT_DIR="$wt_git_dir" GIT_WORK_TREE="$deployed" git "$@"
    else
        git -C "$deployed" "$@"
    fi
}

top=$(git_wt rev-parse --show-toplevel 2>/dev/null) || {
    echo "ERROR: $deployed is not a git worktree" >&2; exit 1; }
if [ "$top" = "$repo" ]; then
    echo "ERROR: refusing to sync a worktree onto itself" >&2
    exit 1
fi

drift_report() {
    # Committed content: what the selected files lack or alter. Untracked files
    # are invisible to diff, so one that exists in the ref but was never added
    # there surfaces here too, as a deletion.
    git_wt diff --stat "$ref" -- "${pathspecs[@]}"
    # Selected files the ref does not have: left behind by an older layout.
    # Reported, not removed -- deleting files from someone's worktree is not a
    # sync.
    local f extra shown=0
    extra=$(git_wt ls-files --others --exclude-standard -- "${pathspecs[@]}")
    while IFS= read -r f; do
        [ -n "$f" ] || continue
        # Untracked but present in the ref: the diff above already reports it.
        git -C "$here" cat-file -e "$ref:$f" 2>/dev/null && continue
        if [ "$shown" -eq 0 ]; then
            echo "EXTRA in the worktree (not in $(git -C "$here" rev-parse --short "$ref")):"
            shown=1
        fi
        printf '  %s\n' "$f"
    done <<< "$extra"
}

if git_wt diff --quiet "$ref" -- "${pathspecs[@]}"; then
    echo "in sync: selected scripts match $(git -C "$here" rev-parse --short "$ref")"
    exit 0
fi

if [ "$check_only" -eq 1 ]; then
    echo "drift in $deployed against $(git -C "$here" rev-parse --short "$ref"):"
    drift_report
    echo "run $0 to checkout those files into the worktree"
    exit 1
fi

# Path-scoped checkout: the MAC/automation scripts only, from the committed ref.
changed=$(git_wt diff --name-only "$ref" -- "${pathspecs[@]}")
if ! git_wt checkout "$ref" -- "${pathspecs[@]}"; then
    echo "ERROR: git checkout failed in $deployed" >&2
    exit 1
fi
if ! git_wt diff --quiet "$ref" -- "${pathspecs[@]}"; then
    echo "ERROR: still differs after checkout" >&2
    drift_report
    exit 1
fi

branch=$(git_wt branch --show-current)
[ -n "$branch" ] || branch="detached HEAD"
echo "synced $(printf '%s\n' "$changed" | grep -c .) file(s) into $deployed"
echo "these are staged, not committed, on $branch:"
git_wt status --short -- "${pathspecs[@]}"
exit 0
