#!/bin/sh
#
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#
# Host check of the hi1102a vendor command layouts against the kernel headers.
# Usage: KERNEL=/path/to/kernel CLANG=/path/to/clang ./layout_check.sh
set -e
here=$(cd "$(dirname "$0")" && pwd)
: "${KERNEL:?set KERNEL}"
: "${CLANG:=clang}"
wifi="$KERNEL/drivers/connectivity/hi11xx/hi1102a/wifi"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

iconv -f GB18030 -t UTF-8 "$wifi/wal/wal_linux_cfgvendor.h" |
    LC_ALL=C \
    sed -e 's/#include "oal_[a-z_]*\.h"//' -e 's/^#ifdef _PRE_WLAN_FEATURE_APF/#if 1/' > "$tmp/cfgvendor.h"
LC_ALL=C sed -n '/^typedef enum mac_vowifi_mkeep_alive_type/,/} mac_vowifi_nat_keep_alive_start_info_stru;/p' \
    "$wifi/inc/dmac/mac_vap.h" > "$tmp/mkeep.h"
cp "$here/shim_oal_ext_if.h" "$here/kernel_layout_check.c" "$tmp/"

"$CLANG" -target aarch64-linux-android30 -std=gnu11 -fsyntax-only -I"$tmp" "$tmp/kernel_layout_check.c"
echo layout ok
