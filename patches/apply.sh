#!/bin/bash
#
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#
# Applies the ppa patches on top of a synced tree. Each directory maps to a
# project path (frameworks_opt_telephony -> frameworks/opt/telephony).
#
#   apply.sh          apply, skip patches whose subject is already in the project
#   apply.sh --reset  detach the patched projects to the manifest revision first
#

set -e

top=$(cd "$(dirname "$0")/../../../.." && pwd)
dir=$(cd "$(dirname "$0")" && pwd)

projects=()
for p in "$dir"/*/; do
    projects+=("$(basename "$p" | tr _ /)")
done

if [ "$1" = "--reset" ]; then
    (cd "$top" && repo sync -l -d -q "${projects[@]}")
fi

for proj in "${projects[@]}"; do
    for f in "$dir/$(echo "$proj" | tr / _)"/*.patch; do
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
