#!/usr/bin/env bash
# Lays the package out in the repository's private RPCS3, as the PS3 installer
# would: existing data in USRDIR (settings, cache) is kept.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
dst=$root/build/rpcs3${RPCS3_INSTANCE:+-$RPCS3_INSTANCE}/config/rpcs3/dev_hdd0/game/$1
mkdir -p "$dst/USRDIR"
cp -r "$root"/build/pkg/. "$dst/"
cp "$root/build/ps3/JellyPS3.self" "$dst/USRDIR/EBOOT.BIN"
