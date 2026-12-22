#!/usr/bin/env bash
# Downloads the pinned PS3 toolchain and unpacks it.
#   scripts/fetch-toolchain.sh DIR     (then: export PS3DEV=DIR PSL1GHT=DIR)
set -euo pipefail
dest=${1:?usage: fetch-toolchain.sh DIR}
. "$(dirname "$0")/versions.env"
[ ! -e "$dest/bin/make_self" ] || { echo "$dest already holds a toolchain"; exit 0; }
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
curl -fL --retry 3 -o "$tmp/t.tar.gz" "$TOOLCHAIN_URL"
echo "$TOOLCHAIN_SHA256  $tmp/t.tar.gz" | sha256sum -c -
mkdir "$tmp/x"
tar xf "$tmp/t.tar.gz" -C "$tmp/x"
src=$tmp/x/ps3dev
for f in bin/make_self bin/rsx-cgc ppu/bin/ppu-g++ ppu/include/rsx/rsx.h; do
  [ -e "$src/$f" ] || { echo "unexpected archive: no ps3dev/$f" >&2; exit 1; }
done
mkdir -p "$dest"
cp -a "$src/." "$dest/"
echo "toolchain $TOOLCHAIN_TAG in $dest"
