#!/bin/bash
#
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#
# Applies the ppa patches on top of a synced tree. Each directory maps to a
# project path (frameworks_opt_telephony -> frameworks/opt/telephony). Patches in
# vendor/langsdorff/patches are applied after these when the directory exists.
#
#   apply.sh          apply, skip patches whose subject is already in the project
#   apply.sh --reset  detach the patched projects (features included) to the
#                     manifest revision first, run features/apply.sh again after it
#

set -e

top=$(cd "$(dirname "$0")/../../../.." && pwd)
dir=$(cd "$(dirname "$0")" && pwd)
extra="$top/vendor/langsdorff/patches"

projects=()
for p in "$dir"/*/ "$extra"/*/ "$dir"/../features/*/*/; do
    [ -d "$p" ] || continue
    proj=$(basename "$p" | tr _ /)
    [[ " ${projects[*]} " == *" $proj "* ]] || projects+=("$proj")
done

if [ "$1" = "--reset" ]; then
    (cd "$top" && repo sync -l -d -q "${projects[@]}")
fi

for proj in "${projects[@]}"; do
    name=$(echo "$proj" | tr / _)
    for f in "$dir/$name"/*.patch "$extra/$name"/*.patch; do
        [ -e "$f" ] || continue
        subject=$(git mailinfo /dev/null /dev/null < "$f" | sed -n 's/^Subject: //p')
        if git -C "$top/$proj" log -100 --format=%s | grep -qxF -- "$subject"; then
            echo "skip $proj $(basename "$f")"
            continue
        fi
        echo "apply $proj $(basename "$f")"
        git -C "$top/$proj" \
            -c user.name=Langsdorff \
            -c user.email=131063968+clangsdorff@users.noreply.github.com \
            am -q --3way "$f" || { git -C "$top/$proj" am --abort; exit 1; }
    done
done
