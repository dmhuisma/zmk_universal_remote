#!/usr/bin/env bash
# Applies the patches in patches/<project>/, in file name order, to the west
# project checked out at zmk/<project> (patches/zephyr/ to zmk/zephyr) or,
# if there is none, to this repository's submodule at <project>
# (patches/zmk-ir/ to zmk-ir).
#
# Safe to run before every build: a patch that is already applied is skipped.
# One that neither applies nor is applied, usually after `west update` brought
# a new revision of the project, fails the run: update or drop the patch.

set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
status=0

for dir in "$root"/patches/*/; do
    [ -d "$dir" ] || continue
    project=$(basename "$dir")
    target="$root/zmk/$project"
    [ -d "$target" ] || target="$root/$project"

    for patch in "$dir"*.patch; do
        [ -e "$patch" ] || continue
        name="$project/$(basename "$patch")"

        if git -C "$target" apply --reverse --check "$patch" 2>/dev/null; then
            echo "Already applied: $name"
        elif git -C "$target" apply --check "$patch" 2>/dev/null; then
            git -C "$target" apply "$patch"
            echo "Applied: $name"
        else
            echo "Does not apply: $name. Update it for the current $project revision." >&2
            status=1
        fi
    done
done

exit $status
